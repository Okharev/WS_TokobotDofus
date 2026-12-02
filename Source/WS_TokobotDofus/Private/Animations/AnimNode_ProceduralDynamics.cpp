// Source/WS_TokobotDofus/Private/Animation/AnimNode_ProceduralDynamics.cpp
#include "Animations/AnimNode_ProceduralDynamics.h"

#include "Animation/AnimInstanceProxy.h"
#include "Animations/PlayerLocomotionAnimInstance.h"

void FAnimNode_ProceduralDynamics::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_SkeletalControlBase::Initialize_AnyThread(Context);

	PreviousWorldVelocity = FVector::ZeroVector;
	bHasPreviousVelocity = false;
	bWasFalling = false;
	LastAirVelZ = 0.0f;

	LeanPitchSpring.Reset();
	LeanRollSpring.Reset();
	LandingDipSpring.Reset();
	LookAtYawSpring.Reset();
	LookAtPitchSpring.Reset();
}

void FAnimNode_ProceduralDynamics::PreUpdate(const UAnimInstance* InAnimInstance)
{
	const ULocomotionAnimSet* ActiveSet = AnimSetOverride.Get();

	if (const UPlayerLocomotionAnimInstance* PlayerAnim = Cast<UPlayerLocomotionAnimInstance>(InAnimInstance))
	{
		const ULocomotionAnimSet* InstanceSet = nullptr;
		PlayerAnim->CaptureSnapshotForNode(RuntimeSnapshot, InstanceSet);
		if (!ActiveSet)
		{
			ActiveSet = InstanceSet;
		}
	}
	else
	{
		RuntimeSnapshot = FLocomotionRuntimeSnapshot();
	}

	Settings = IsValid(ActiveSet) ? ActiveSet->ProceduralDynamics : FProceduralDynamicsSettings();
}

void FAnimNode_ProceduralDynamics::UpdateInternal(const FAnimationUpdateContext& Context)
{
	FAnimNode_SkeletalControlBase::UpdateInternal(Context);

	const float DeltaTime = Context.GetDeltaTime();
	if (DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	// --- 1. Acceleration & Centripetal Turn Lean ---
	float TargetLeanPitch = 0.0f;
	float TargetLeanRoll = 0.0f;

	if (Settings.bEnableSpineLean && bHasPreviousVelocity && !RuntimeSnapshot.bIsFalling)
	{
		const FVector VelDelta2D(
			RuntimeSnapshot.WorldVelocity.X - PreviousWorldVelocity.X,
			RuntimeSnapshot.WorldVelocity.Y - PreviousWorldVelocity.Y,
			0.0f);

		// Actual velocity derivative gives organic inertia on starts, stops, and strafe reversals
		const FVector WorldAccel2D = (VelDelta2D / FMath::Max(DeltaTime, 0.004f)).GetClampedToMaxSize(3500.0f);
		const FVector LocalAccel = RuntimeSnapshot.ActorRotation.UnrotateVector(WorldAccel2D);

		TargetLeanPitch = FMath::Clamp(
			(LocalAccel.X / 1000.0f) * Settings.AccelPitchGain,
			-Settings.MaxLeanPitchDegrees,
			Settings.MaxLeanPitchDegrees);

		const float StrafeRoll = (LocalAccel.Y / 1000.0f) * Settings.StrafeRollGain;

		// Centripetal banking during unlocked curved runs
		float TurnBank = 0.0f;
		if (!RuntimeSnapshot.bIsLockedOn && RuntimeSnapshot.GroundSpeed > 60.0f)
		{
			const float SpeedNorm = FMath::Clamp(RuntimeSnapshot.GroundSpeed / 600.0f, 0.0f, 1.25f);
			const float YawNorm = FMath::Clamp(RuntimeSnapshot.YawVelocity / 240.0f, -1.0f, 1.0f);
			TurnBank = SpeedNorm * YawNorm * Settings.TurnBankGain;
		}

		TargetLeanRoll = FMath::Clamp(
			StrafeRoll + TurnBank,
			-Settings.MaxLeanRollDegrees,
			Settings.MaxLeanRollDegrees);
	}
	else if (Settings.bEnableSpineLean && RuntimeSnapshot.bIsFalling)
	{
		const float VelZNorm = FMath::Clamp(RuntimeSnapshot.WorldVelocity.Z / 1000.0f, -1.0f, 1.0f);
		TargetLeanPitch = -VelZNorm * Settings.AirSpinePitchDegrees;
	}

	LeanPitchSpring.Step(TargetLeanPitch, DeltaTime, Settings.LeanSpringFreqHz, Settings.LeanSpringDamping);
	LeanRollSpring.Step(TargetLeanRoll, DeltaTime, Settings.LeanSpringFreqHz, Settings.LeanSpringDamping);

	PreviousWorldVelocity = RuntimeSnapshot.WorldVelocity;
	bHasPreviousVelocity = true;

	// --- 2. Impulse-Driven Takeoff Launch & Landing Compression ---
	if (RuntimeSnapshot.bIsFalling)
	{
		if (!bWasFalling && Settings.bEnableLandingCompression && RuntimeSnapshot.WorldVelocity.Z > 100.0f)
		{
			// Brief downward pelvis lag as the capsule launches upward -> natural push-off anticipation & rebound
			LandingDipSpring.AddImpulse(-Settings.TakeoffPelvisImpulse);
		}
		LastAirVelZ = FMath::Min(LastAirVelZ, RuntimeSnapshot.WorldVelocity.Z);
	}
	else if (bWasFalling)
	{
		if (Settings.bEnableLandingCompression && LastAirVelZ < -120.0f)
		{
			const float ImpactAlpha = FMath::Clamp(
				-LastAirVelZ / FMath::Max(Settings.LandingFullImpactSpeed, 100.0f),
				0.25f,
				1.0f);
			LandingDipSpring.AddImpulse(-ImpactAlpha * Settings.LandingPelvisImpulse);
		}
		LastAirVelZ = 0.0f;
	}
	bWasFalling = RuntimeSnapshot.bIsFalling;

	LandingDipSpring.Step(0.0f, DeltaTime, Settings.LandingSpringFreqHz, Settings.LandingSpringDamping);
	LandingDipSpring.Value = FMath::Clamp(LandingDipSpring.Value, -Settings.MaxLandingDipCm, Settings.MaxTakeoffStretchCm);
	// --- 3. Lock-On Target LookAt ---
	float TargetLookYaw = 0.0f;
	float TargetLookPitch = 0.0f;

	if (Settings.bEnableLockOnLookAt && RuntimeSnapshot.bHasLockedTarget)
	{
		const FVector HeadWorldLoc = RuntimeSnapshot.ActorLocation + FVector(0.0f, 0.0f, Settings.HeadHeightOffset);
		const FVector WorldToTarget = RuntimeSnapshot.LockedTargetLocation - HeadWorldLoc;

		if (!WorldToTarget.IsNearlyZero())
		{
			const FVector LocalDir = RuntimeSnapshot.ActorRotation.UnrotateVector(WorldToTarget).GetSafeNormal();
			const float RawYaw = FMath::RadiansToDegrees(FMath::Atan2(LocalDir.Y, LocalDir.X));
			const float RawPitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(LocalDir.Z, -1.0f, 1.0f)));

			// Fade LookAt gently to 0 if target is somehow directly behind the character (>115 deg)
			const float BehindFade = FMath::GetMappedRangeValueClamped(
				FVector2D(90.0f, 125.0f),
				FVector2D(1.0f, 0.0f),
				FMath::Abs(RawYaw));

			TargetLookYaw = FMath::Clamp(RawYaw, -Settings.MaxLookAtYawDegrees, Settings.MaxLookAtYawDegrees) * BehindFade;
			TargetLookPitch = FMath::Clamp(RawPitch, -Settings.MaxLookAtPitchDegrees, Settings.MaxLookAtPitchDegrees) * BehindFade;
		}
	}

	LookAtYawSpring.Step(TargetLookYaw, DeltaTime, Settings.LookAtSpringFreqHz, Settings.LookAtSpringDamping);
	LookAtPitchSpring.Step(TargetLookPitch, DeltaTime, Settings.LookAtSpringFreqHz, Settings.LookAtSpringDamping);
}

void FAnimNode_ProceduralDynamics::EvaluateSkeletalControl_AnyThread(
	FComponentSpacePoseContext& Output,
	TArray<FBoneTransform>& OutBoneTransforms)
{
	check(OutBoneTransforms.Num() == 0);

	const FBoneContainer& BoneContainer = Output.Pose.GetPose().GetBoneContainer();

	// Derive Actor Forward / Right / Up inside Mesh Component Space (handles Mixamo -90 yaw automatically)
	const FVector CSForward = RuntimeSnapshot.MeshRelativeRotation.UnrotateVector(FVector::ForwardVector).GetSafeNormal();
	const FVector CSRight   = RuntimeSnapshot.MeshRelativeRotation.UnrotateVector(FVector::RightVector).GetSafeNormal();
	const FVector CSUp      = RuntimeSnapshot.MeshRelativeRotation.UnrotateVector(FVector::UpVector).GetSafeNormal();

	// Combine forward acceleration lean with forward chest dip during landing compression
	const float LandingDipDownCm = FMath::Max(-LandingDipSpring.Value, 0.0f);
	const float TotalPitchDeg = LeanPitchSpring.Value + (LandingDipDownCm * Settings.LandingPitchPerCm);
	const float TotalRollDeg = LeanRollSpring.Value;
	const float LookYawDeg = LookAtYawSpring.Value;
	const float LookPitchDeg = LookAtPitchSpring.Value;

	// Work on a local CS pose copy so child bones inherit parent transforms automatically
	FCSPose<FCompactPose> WorkingPose;
	WorkingPose.CopyPose(Output.Pose);

	TArray<FCompactPoseBoneIndex, TInlineAllocator<8>> ModifiedIndices;

	auto ApplyCSDelta = [&](
		const FBoneReference& BoneRef,
		const FVector& CSTranslationDelta,
		float PitchDeg,
		float RollDeg,
		float YawDeg)
	{
		if (!BoneRef.IsValidToEvaluate(BoneContainer))
		{
			return;
		}

		const FCompactPoseBoneIndex BoneIdx = BoneRef.GetCompactPoseIndex(BoneContainer);
		if (ModifiedIndices.Contains(BoneIdx))
		{
			return;
		}

		const bool bHasTrans = !CSTranslationDelta.IsNearlyZero(0.01f);
		const bool bHasRot = !FMath::IsNearlyZero(PitchDeg, 0.01f) ||
		                     !FMath::IsNearlyZero(RollDeg, 0.01f) ||
		                     !FMath::IsNearlyZero(YawDeg, 0.01f);

		if (!bHasTrans && !bHasRot)
		{
			return;
		}

		FTransform BoneTM = WorkingPose.GetComponentSpaceTransform(BoneIdx);

		if (bHasTrans)
		{
			BoneTM.AddToTranslation(CSTranslationDelta);
		}

		if (bHasRot)
		{
			// UE left-handed CS conventions:
			//  +Yaw around CSUp      -> turns Right
			//  +Pitch around CSRight -> leans Forward (so LookAt Up uses negative angle)
			//  -Roll around CSForward-> banks Right
			const FQuat QYaw   = FQuat(CSUp, FMath::DegreesToRadians(YawDeg));
			const FQuat QPitch = FQuat(CSRight, FMath::DegreesToRadians(PitchDeg));
			const FQuat QRoll  = FQuat(CSForward, FMath::DegreesToRadians(-RollDeg));

			const FQuat DeltaCS = QYaw * QRoll * QPitch;
			BoneTM.SetRotation((DeltaCS * BoneTM.GetRotation()).GetNormalized());
		}

		const FBoneTransform SingleTransform(BoneIdx, BoneTM);
		WorkingPose.LocalBlendCSBoneTransforms(MakeArrayView(&SingleTransform, 1), 1.0f);
		ModifiedIndices.Add(BoneIdx);
	};

	// Apply strictly parent -> child so each bone propagates cleanly down the chain
	// 1. Pelvis: landing vertical compression + subtle counter-tilt
	ApplyCSDelta(PelvisBone, CSUp * LandingDipSpring.Value, 0.0f, TotalRollDeg * 0.15f, 0.0f);

	// 2. Spine Chain: 30% / 40% / 30% lean distribution + 15% upper-chest LookAt lead
	ApplyCSDelta(SpineLowerBone, FVector::ZeroVector, TotalPitchDeg * 0.30f, TotalRollDeg * 0.30f, 0.0f);
	ApplyCSDelta(SpineMidBone,   FVector::ZeroVector, TotalPitchDeg * 0.40f, TotalRollDeg * 0.35f, 0.0f);
	ApplyCSDelta(SpineUpperBone, FVector::ZeroVector, TotalPitchDeg * 0.30f, TotalRollDeg * 0.20f, LookYawDeg * 0.15f);

	// 3. Neck & Head: LookAt yaw/pitch (negated LookPitch pitches forward vector UP)
	ApplyCSDelta(NeckBone, FVector::ZeroVector, -LookPitchDeg * 0.30f, 0.0f, LookYawDeg * 0.30f);
	ApplyCSDelta(HeadBone, FVector::ZeroVector, -LookPitchDeg * 0.70f, 0.0f, LookYawDeg * 0.55f);

	if (ModifiedIndices.Num() == 0)
	{
		return;
	}

	// Sort strictly ascending by CompactPoseBoneIndex (required by LocalBlendCSBoneTransforms)
	ModifiedIndices.Sort();

	OutBoneTransforms.Reserve(ModifiedIndices.Num());
	for (const FCompactPoseBoneIndex BoneIdx : ModifiedIndices)
	{
		OutBoneTransforms.Emplace(BoneIdx, WorkingPose.GetComponentSpaceTransform(BoneIdx));
	}
}

void FAnimNode_ProceduralDynamics::InitializeBoneReferences(const FBoneContainer& RequiredBones)
{
	PelvisBone.Initialize(RequiredBones);
	SpineLowerBone.Initialize(RequiredBones);
	SpineMidBone.Initialize(RequiredBones);
	SpineUpperBone.Initialize(RequiredBones);
	NeckBone.Initialize(RequiredBones);
	HeadBone.Initialize(RequiredBones);
}

bool FAnimNode_ProceduralDynamics::IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones)
{
	return PelvisBone.IsValidToEvaluate(RequiredBones) ||
	       SpineLowerBone.IsValidToEvaluate(RequiredBones) ||
	       SpineMidBone.IsValidToEvaluate(RequiredBones) ||
	       SpineUpperBone.IsValidToEvaluate(RequiredBones) ||
	       NeckBone.IsValidToEvaluate(RequiredBones) ||
	       HeadBone.IsValidToEvaluate(RequiredBones);
}

void FAnimNode_ProceduralDynamics::GatherDebugData(FNodeDebugData& DebugData)
{
	const FString DebugLine = FString::Printf(
		TEXT("%s - Lean(P:%.1f R:%.1f) Dip:%.1fcm Look(Y:%.1f P:%.1f)"),
		*DebugData.GetNodeName(this),
		LeanPitchSpring.Value,
		LeanRollSpring.Value,
		LandingDipSpring.Value,
		LookAtYawSpring.Value,
		LookAtPitchSpring.Value);

	DebugData.AddDebugItem(DebugLine);
	ComponentPose.GatherDebugData(DebugData);
}