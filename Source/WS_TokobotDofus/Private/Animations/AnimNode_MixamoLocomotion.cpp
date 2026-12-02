// Source/WS_TokobotDofus/Private/Animation/AnimNode_MixamoLocomotion.cpp

#include "Animations/AnimNode_MixamoLocomotion.h"

#include "Animation/AnimSequence.h"
#include "Animation/AnimInstanceProxy.h"
#include "AnimationRuntime.h"
#include "Animations/LocomotionAnimSet.h"

namespace
{
	struct FEvalPoseBuffer
	{
		FCompactPose Pose;
		FBlendedCurve Curve;
		UE::Anim::FStackAttributeContainer Attributes;

		void InitFrom(const FPoseContext& Template)
		{
			Pose.SetBoneContainer(&Template.Pose.GetBoneContainer());
			Curve.InitFrom(Template.Curve);
		}

		FAnimationPoseData AsPoseData()
		{
			return FAnimationPoseData(Pose, Curve, Attributes);
		}
	};

	const UAnimSequence* ValidateClip(const TObjectPtr<UAnimSequence>& ClipPtr)
	{
		const UAnimSequence* Seq = ClipPtr.Get();
		return (IsValid(Seq) && Seq->GetPlayLength() > KINDA_SMALL_NUMBER) ? Seq : nullptr;
	}
}

void FAnimNode_MixamoLocomotion::Initialize_AnyThread(const FAnimationInitializeContext& Context)
{
	FAnimNode_Base::Initialize_AnyThread(Context);

	TargetState = ELocomotionState::Idle;
	for (int32 i = 0; i < static_cast<int32>(ELocomotionState::Count); ++i)
	{
		StateWeights[i] = (i == static_cast<int32>(ELocomotionState::Idle)) ? 1.0f : 0.0f;
	}

	for (int32 i = 0; i < static_cast<int32>(ECardinalDir::Count); ++i)
	{
		CardinalWeights[i] = (i == static_cast<int32>(ECardinalDir::Forward)) ? 1.0f : 0.0f;
	}

	SmoothedRunAlpha = 0.0f;
	StridePhase = 0.0f;
	IdleTime = 0.0f;
	TurnTime = 0.0f;
	JumpTime = 0.0f;
	LatchedGroundSpeed = 0.0f;
	bActiveTurnIsLeft = false;
	bActiveTurnIs90 = false;
	bWasFalling = false;
	bJumpTakeoffFinished = false;
}

void FAnimNode_MixamoLocomotion::PreUpdate(const UAnimInstance* InAnimInstance)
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

	CachedData = FCachedAnimData();
	if (IsValid(ActiveSet))
	{
		CachedData.Idle = ValidateClip(ActiveSet->Idle);
		CachedData.Jump = ValidateClip(ActiveSet->Jump);
		CachedData.WalkForward = ValidateClip(ActiveSet->WalkForward);
		CachedData.RunForward = ValidateClip(ActiveSet->RunForward);
		CachedData.StrafeLeftWalk = ValidateClip(ActiveSet->StrafeLeftWalk);
		CachedData.StrafeLeftRun = ValidateClip(ActiveSet->StrafeLeftRun);
		CachedData.StrafeRightWalk = ValidateClip(ActiveSet->StrafeRightWalk);
		CachedData.StrafeRightRun = ValidateClip(ActiveSet->StrafeRightRun);
		CachedData.TurnLeft = ValidateClip(ActiveSet->TurnLeft);
		CachedData.TurnLeft90 = ValidateClip(ActiveSet->TurnLeft90);
		CachedData.TurnRight = ValidateClip(ActiveSet->TurnRight);
		CachedData.TurnRight90 = ValidateClip(ActiveSet->TurnRight90);

		CachedData.WalkRefSpeed = FMath::Max(ActiveSet->WalkRefSpeed, 50.0f);
		CachedData.RunRefSpeed = FMath::Max(ActiveSet->RunRefSpeed, CachedData.WalkRefSpeed + 10.0f);
		CachedData.MinStridePlayRate = ActiveSet->MinStridePlayRate;
		CachedData.MaxStridePlayRate = ActiveSet->MaxStridePlayRate;
		CachedData.StateBlendTime = FMath::Max(ActiveSet->StateBlendTime, 0.02f);
		CachedData.FastBlendTime = FMath::Max(ActiveSet->FastBlendTime, 0.02f);
		CachedData.StrafeDirectionBlendTime = FMath::Max(ActiveSet->StrafeDirectionBlendTime, 0.02f);
		CachedData.TurnEnterYawSpeed = ActiveSet->TurnEnterYawSpeed;
		CachedData.TurnExitYawSpeed = ActiveSet->TurnExitYawSpeed;
		CachedData.Turn90YawSpeed = ActiveSet->Turn90YawSpeed;
		CachedData.TurnRefYawSpeed = FMath::Max(ActiveSet->TurnRefYawSpeed, 30.0f);
		CachedData.StrafeLeftPhaseOffset = ActiveSet->StrafeLeftPhaseOffset;
		CachedData.StrafeRightPhaseOffset = ActiveSet->StrafeRightPhaseOffset;
		CachedData.BackwardPhaseOffset = ActiveSet->BackwardPhaseOffset;
		CachedData.bLockRootHorizontalTranslation = ActiveSet->bLockRootHorizontalTranslation;
	
		CachedData.JumpBlendInTime = FMath::Max(ActiveSet->JumpBlendInTime, 0.02f);
		CachedData.JumpTakeoffStartFraction = FMath::Clamp(ActiveSet->JumpTakeoffStartFraction, 0.0f, 1.0f);
		CachedData.JumpApexFraction = FMath::Clamp(ActiveSet->JumpApexFraction, CachedData.JumpTakeoffStartFraction, 1.0f);
		CachedData.JumpFallEndFraction = FMath::Clamp(ActiveSet->JumpFallEndFraction, CachedData.JumpApexFraction, 1.0f);
		CachedData.JumpTakeoffPlayRate = FMath::Max(ActiveSet->JumpTakeoffPlayRate, 0.25f);
		CachedData.JumpFallRefVelocityZ = FMath::Min(ActiveSet->JumpFallRefVelocityZ, -100.0f);
		CachedData.JumpTimeInterpSpeed = FMath::Max(ActiveSet->JumpTimeInterpSpeed, 2.0f);
	}
}

void FAnimNode_MixamoLocomotion::Update_AnyThread(const FAnimationUpdateContext& Context)
{
	GetEvaluateGraphExposedInputs().Execute(Context);

	const float DeltaTime = Context.GetDeltaTime();
	if (DeltaTime <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	const bool bMovingOrAccel = RuntimeSnapshot.bIsMoving || RuntimeSnapshot.bHasAcceleration;
	const float AbsYawVel = FMath::Abs(RuntimeSnapshot.YawVelocity);

	// 1. Determine Target Locomotion State
	const ELocomotionState PrevTargetState = TargetState;
	const bool bWasStrafeInactive = (StateWeights[static_cast<int32>(ELocomotionState::LockOnStrafe)] <= KINDA_SMALL_NUMBER);

	if (RuntimeSnapshot.bIsFalling)
	{
		TargetState = ELocomotionState::Jump;
	}
	else if (bMovingOrAccel)
	{
		TargetState = RuntimeSnapshot.bIsLockedOn
			              ? ELocomotionState::LockOnStrafe
			              : ELocomotionState::FreeMove;
	}
	else if (RuntimeSnapshot.bIsLockedOn)
	{
		const bool bAlreadyTurning = (PrevTargetState == ELocomotionState::TurnInPlace);
		const float RequiredYawSpeed = bAlreadyTurning ? CachedData.TurnExitYawSpeed : CachedData.TurnEnterYawSpeed;

		if (AbsYawVel >= RequiredYawSpeed)
		{
			TargetState = ELocomotionState::TurnInPlace;
			bActiveTurnIsLeft = (RuntimeSnapshot.YawVelocity < 0.0f);
			bActiveTurnIs90 = (AbsYawVel >= CachedData.Turn90YawSpeed);
		}
		else
		{
			TargetState = ELocomotionState::Idle;
		}
	}
	else
	{
		TargetState = ELocomotionState::Idle;
	}

	// Seed JumpTime on airborne entry:
	// - Real jump (Vel.Z > 100): start immediately at toes-off (skips Mixamo's ground crouch)
	// - Ledge drop (Vel.Z <= 100): start straight at apex/fall without replaying a takeoff
	if (RuntimeSnapshot.bIsFalling && !bWasFalling)
	{
		const float PlayLen = CachedData.Jump ? CachedData.Jump->GetPlayLength() : 0.0f;
		if (RuntimeSnapshot.WorldVelocity.Z > 100.0f)
		{
			JumpTime = CachedData.JumpTakeoffStartFraction * PlayLen;
			bJumpTakeoffFinished = false;
		}
		else
		{
			JumpTime = CachedData.JumpApexFraction * PlayLen;
			bJumpTakeoffFinished = true;
		}
	}
	
	if (TargetState == ELocomotionState::TurnInPlace && PrevTargetState != ELocomotionState::TurnInPlace)
	{
		TurnTime = 0.0f;
	}
	bWasFalling = RuntimeSnapshot.bIsFalling;

	if (RuntimeSnapshot.bIsMoving)
	{
		LatchedGroundSpeed = RuntimeSnapshot.GroundSpeed;
	}

	// 2. Smoothly Crossfade State Weights
	const bool bUseFastBlend = (TargetState == ELocomotionState::Jump) ||
	                           (PrevTargetState == ELocomotionState::TurnInPlace && bMovingOrAccel);
	float BlendDuration = CachedData.StateBlendTime;
	if (TargetState == ELocomotionState::Jump)
	{
		BlendDuration = CachedData.JumpBlendInTime;
	}
	else if (PrevTargetState == ELocomotionState::TurnInPlace && bMovingOrAccel)
	{
		BlendDuration = CachedData.FastBlendTime;
	}
	const float WeightStep = DeltaTime / BlendDuration;

	float WeightSum = 0.0f;
	for (int32 i = 0; i < static_cast<int32>(ELocomotionState::Count); ++i)
	{
		const bool bIsTarget = (i == static_cast<int32>(TargetState));
		StateWeights[i] = FMath::Clamp(StateWeights[i] + (bIsTarget ? WeightStep : -WeightStep), 0.0f, 1.0f);
		WeightSum += StateWeights[i];
	}

	if (WeightSum > KINDA_SMALL_NUMBER)
	{
		const float InvSum = 1.0f / WeightSum;
		for (int32 i = 0; i < static_cast<int32>(ELocomotionState::Count); ++i)
		{
			StateWeights[i] *= InvSum;
		}
	}
	else
	{
		StateWeights[static_cast<int32>(ELocomotionState::Idle)] = 1.0f;
	}

	// 3. Smooth 4-Way Strafe Cardinal Weights (Eliminates Left <-> Right and Fwd <-> Back Snaps)
	// Prefer active input acceleration direction when present so direction reversals start blending immediately;
	// fall back to velocity during deceleration so stopping keeps the outgoing foot direction.
	FVector2D DesiredLocalDir = FVector2D::ZeroVector;
	if (RuntimeSnapshot.bHasAcceleration)
	{
		const FVector Accel2D(RuntimeSnapshot.WorldAcceleration.X, RuntimeSnapshot.WorldAcceleration.Y, 0.0f);
		const FVector LocalAccel = RuntimeSnapshot.ActorRotation.UnrotateVector(Accel2D);
		DesiredLocalDir = FVector2D(LocalAccel.X, LocalAccel.Y).GetSafeNormal();
	}
	else if (RuntimeSnapshot.bIsMoving)
	{
		DesiredLocalDir = RuntimeSnapshot.LocalVelocity2D.GetSafeNormal();
	}

	if (!DesiredLocalDir.IsNearlyZero())
	{
		const float AbsX = FMath::Abs(DesiredLocalDir.X);
		const float AbsY = FMath::Abs(DesiredLocalDir.Y);
		const float SumXY = AbsX + AbsY;

		float TargetCardinal[static_cast<int32>(ECardinalDir::Count)] = {0.0f, 0.0f, 0.0f, 0.0f};
		if (SumXY > KINDA_SMALL_NUMBER)
		{
			const float InvSumXY = 1.0f / SumXY;
			TargetCardinal[static_cast<int32>(ECardinalDir::Forward)] = (DesiredLocalDir.X > 0.0f) ? (AbsX * InvSumXY) : 0.0f;
			TargetCardinal[static_cast<int32>(ECardinalDir::Backward)] = (DesiredLocalDir.X < 0.0f) ? (AbsX * InvSumXY) : 0.0f;
			TargetCardinal[static_cast<int32>(ECardinalDir::Left)] = (DesiredLocalDir.Y < 0.0f) ? (AbsY * InvSumXY) : 0.0f;
			TargetCardinal[static_cast<int32>(ECardinalDir::Right)] = (DesiredLocalDir.Y > 0.0f) ? (AbsY * InvSumXY) : 0.0f;
		}

		// Snap immediately when entering LockOnStrafe fresh (avoids blending from a stale past direction)
		if (bWasStrafeInactive && TargetState == ELocomotionState::LockOnStrafe)
		{
			for (int32 i = 0; i < static_cast<int32>(ECardinalDir::Count); ++i)
			{
				CardinalWeights[i] = TargetCardinal[i];
			}
		}
		else
		{
			const float DirRate = 1.0f / CachedData.StrafeDirectionBlendTime;
			float CardSum = 0.0f;
			for (int32 i = 0; i < static_cast<int32>(ECardinalDir::Count); ++i)
			{
				CardinalWeights[i] = FMath::FInterpConstantTo(CardinalWeights[i], TargetCardinal[i], DeltaTime, DirRate);
				CardSum += CardinalWeights[i];
			}

			if (CardSum > KINDA_SMALL_NUMBER)
			{
				const float InvCardSum = 1.0f / CardSum;
				for (int32 i = 0; i < static_cast<int32>(ECardinalDir::Count); ++i)
				{
					CardinalWeights[i] *= InvCardSum;
				}
			}
		}
	}

	// Smooth Walk/Run tier alpha so brief braking dips during Left <-> Right reversals don't flicker Walk/Run
	const float EffectiveSpeed = RuntimeSnapshot.bIsMoving ? RuntimeSnapshot.GroundSpeed : LatchedGroundSpeed;
	const float TargetRunAlpha = FMath::Clamp(
		(EffectiveSpeed - CachedData.WalkRefSpeed) / (CachedData.RunRefSpeed - CachedData.WalkRefSpeed),
		0.0f,
		1.0f);
	SmoothedRunAlpha = FMath::FInterpTo(SmoothedRunAlpha, TargetRunAlpha, DeltaTime, 10.0f);

	// 4. Advance Animation Clocks
	if (CachedData.Idle)
	{
		IdleTime = FMath::Fmod(IdleTime + DeltaTime, CachedData.Idle->GetPlayLength());
	}

	const float MoveWeight = StateWeights[static_cast<int32>(ELocomotionState::FreeMove)] +
	                         StateWeights[static_cast<int32>(ELocomotionState::LockOnStrafe)];
	if (MoveWeight > KINDA_SMALL_NUMBER)
	{
		const float WalkLen = CachedData.WalkForward ? CachedData.WalkForward->GetPlayLength() : 1.0f;
		const float RunLen = CachedData.RunForward ? CachedData.RunForward->GetPlayLength() : WalkLen;
		const float CycleLength = FMath::Max(FMath::Lerp(WalkLen, RunLen, SmoothedRunAlpha), 0.2f);
		const float RefSpeed = FMath::Lerp(CachedData.WalkRefSpeed, CachedData.RunRefSpeed, SmoothedRunAlpha);
		const float PlayRate = FMath::Clamp(
			EffectiveSpeed / FMath::Max(RefSpeed, 1.0f),
			CachedData.MinStridePlayRate,
			CachedData.MaxStridePlayRate);

		StridePhase = WrapPhase(StridePhase + (DeltaTime * PlayRate) / CycleLength);
	}

	if (StateWeights[static_cast<int32>(ELocomotionState::TurnInPlace)] > KINDA_SMALL_NUMBER)
	{
		const float TurnPlayRate = FMath::Clamp(AbsYawVel / CachedData.TurnRefYawSpeed, 0.75f, 1.8f);
		TurnTime += DeltaTime * TurnPlayRate;
	}

	// Two-phase platformer jump clock:
	// Phase 1: Immediate time-driven launch from TakeoffStart -> Apex (never freezes at high JumpZVelocity)
	// Phase 2: Smooth Velocity.Z scrub from Apex -> FallEnd once descending
	if (StateWeights[static_cast<int32>(ELocomotionState::Jump)] > KINDA_SMALL_NUMBER && CachedData.Jump)
	{
		const float PlayLen = CachedData.Jump->GetPlayLength();
		const float ApexTime = CachedData.JumpApexFraction * PlayLen;

		if (!bJumpTakeoffFinished)
		{
			JumpTime += DeltaTime * CachedData.JumpTakeoffPlayRate;
			if (JumpTime >= ApexTime || RuntimeSnapshot.WorldVelocity.Z <= 0.0f)
			{
				bJumpTakeoffFinished = true;
			}
		}

		if (bJumpTakeoffFinished)
		{
			const float FallAlpha = FMath::GetMappedRangeValueClamped(
				FVector2D(0.0f, CachedData.JumpFallRefVelocityZ),
				FVector2D(0.0f, 1.0f),
				RuntimeSnapshot.WorldVelocity.Z);

			const float TargetFrac = FMath::Lerp(CachedData.JumpApexFraction, CachedData.JumpFallEndFraction, FallAlpha);
			JumpTime = FMath::FInterpTo(JumpTime, TargetFrac * PlayLen, DeltaTime, CachedData.JumpTimeInterpSpeed);
		}
	}
}

void FAnimNode_MixamoLocomotion::Evaluate_AnyThread(FPoseContext& Output)
{
	Output.ResetToRefPose();

	// Apply S-curve easing to linear StateWeights so jump takeoff & state transitions never feel mechanical
	constexpr int32 StateCount = static_cast<int32>(ELocomotionState::Count);
	float EvalWeights[StateCount];
	float EvalSum = 0.0f;
	int32 ActiveCount = 0;
	int32 SingleActiveIdx = -1;

	for (int32 i = 0; i < StateCount; ++i)
	{
		EvalWeights[i] = FMath::SmoothStep(0.0f, 1.0f, StateWeights[i]);
		if (EvalWeights[i] > KINDA_SMALL_NUMBER)
		{
			++ActiveCount;
			SingleActiveIdx = i;
			EvalSum += EvalWeights[i];
		}
	}

	if (ActiveCount == 0 || EvalSum <= KINDA_SMALL_NUMBER)
	{
		return;
	}

	if (ActiveCount == 1)
	{
		FAnimationPoseData OutData(Output.Pose, Output.Curve, Output.CustomAttributes);
		EvaluateStatePose(static_cast<ELocomotionState>(SingleActiveIdx), Output, OutData);
		return;
	}

	const float InvEvalSum = 1.0f / EvalSum;
	for (int32 i = 0; i < StateCount; ++i)
	{
		EvalWeights[i] *= InvEvalSum;
	}

	FEvalPoseBuffer AccumBuffer;
	FEvalPoseBuffer StateBuffer;
	FEvalPoseBuffer BlendedBuffer;
	AccumBuffer.InitFrom(Output);
	StateBuffer.InitFrom(Output);
	BlendedBuffer.InitFrom(Output);

	float AccumulatedWeight = 0.0f;

	for (int32 i = 0; i < StateCount; ++i)
	{
		const float W = EvalWeights[i];
		if (W <= KINDA_SMALL_NUMBER)
		{
			continue;
		}

		FAnimationPoseData StateData = StateBuffer.AsPoseData();
		EvaluateStatePose(static_cast<ELocomotionState>(i), Output, StateData);

		if (AccumulatedWeight <= KINDA_SMALL_NUMBER)
		{
			AccumBuffer.Pose.CopyBonesFrom(StateBuffer.Pose);
			AccumBuffer.Curve.CopyFrom(StateBuffer.Curve);
			AccumBuffer.Attributes.CopyFrom(StateBuffer.Attributes);
			AccumulatedWeight = W;
		}
		else
		{
			const float NewTotal = AccumulatedWeight + W;
			const float WeightOfExisting = AccumulatedWeight / NewTotal;

			FAnimationPoseData ExistingData = AccumBuffer.AsPoseData();
			FAnimationPoseData ResultData = BlendedBuffer.AsPoseData();
			FAnimationRuntime::BlendTwoPosesTogether(ExistingData, StateData, WeightOfExisting, ResultData);

			AccumBuffer.Pose.CopyBonesFrom(BlendedBuffer.Pose);
			AccumBuffer.Curve.CopyFrom(BlendedBuffer.Curve);
			AccumBuffer.Attributes.CopyFrom(BlendedBuffer.Attributes);
			AccumulatedWeight = NewTotal;
		}
	}

	Output.Pose.CopyBonesFrom(AccumBuffer.Pose);
	Output.Curve.CopyFrom(AccumBuffer.Curve);
	Output.CustomAttributes.CopyFrom(AccumBuffer.Attributes);
}

void FAnimNode_MixamoLocomotion::EvaluateCardinalPose(
	ECardinalDir Dir,
	float RunAlpha,
	const FPoseContext& TemplateContext,
	FAnimationPoseData& OutPoseData) const
{
	const bool bLockRootXY = CachedData.bLockRootHorizontalTranslation;

	switch (Dir)
	{
	case ECardinalDir::Forward:
		BlendWalkRunTier(
			CachedData.WalkForward,
			CachedData.RunForward,
			StridePhase,
			RunAlpha,
			bLockRootXY,
			TemplateContext,
			OutPoseData);
		return;

	case ECardinalDir::Backward:
		BlendWalkRunTier(
			CachedData.WalkForward,
			CachedData.RunForward,
			WrapPhase(1.0f - StridePhase + CachedData.BackwardPhaseOffset),
			RunAlpha,
			bLockRootXY,
			TemplateContext,
			OutPoseData);
		return;

	case ECardinalDir::Left:
		BlendWalkRunTier(
			CachedData.StrafeLeftWalk,
			CachedData.StrafeLeftRun,
			WrapPhase(StridePhase + CachedData.StrafeLeftPhaseOffset),
			RunAlpha,
			bLockRootXY,
			TemplateContext,
			OutPoseData);
		return;

	case ECardinalDir::Right:
		BlendWalkRunTier(
			CachedData.StrafeRightWalk,
			CachedData.StrafeRightRun,
			WrapPhase(StridePhase + CachedData.StrafeRightPhaseOffset),
			RunAlpha,
			bLockRootXY,
			TemplateContext,
			OutPoseData);
		return;

	default:
		SampleSequenceAtTime(CachedData.Idle, IdleTime, /*bLooping=*/ true, bLockRootXY, OutPoseData);
		return;
	}
}

void FAnimNode_MixamoLocomotion::EvaluateStatePose(
	ELocomotionState State,
	const FPoseContext& TemplateContext,
	FAnimationPoseData& OutPoseData) const
{
	const bool bLockRootXY = CachedData.bLockRootHorizontalTranslation;

	switch (State)
	{
	case ELocomotionState::Idle:
		SampleSequenceAtTime(CachedData.Idle, IdleTime, /*bLooping=*/ true, bLockRootXY, OutPoseData);
		return;

	case ELocomotionState::Jump:
		SampleSequenceAtTime(
			CachedData.Jump ? CachedData.Jump : CachedData.Idle,
			JumpTime,
			/*bLooping=*/ false,
			bLockRootXY,
			OutPoseData);
		return;

	case ELocomotionState::FreeMove:
		BlendWalkRunTier(
			CachedData.WalkForward,
			CachedData.RunForward,
			StridePhase,
			SmoothedRunAlpha,
			bLockRootXY,
			TemplateContext,
			OutPoseData);
		return;

	case ELocomotionState::LockOnStrafe:
		{
			int32 ActiveCardinals = 0;
			int32 SingleDirIdx = -1;
			for (int32 i = 0; i < static_cast<int32>(ECardinalDir::Count); ++i)
			{
				if (CardinalWeights[i] > KINDA_SMALL_NUMBER)
				{
					++ActiveCardinals;
					SingleDirIdx = i;
				}
			}

			if (ActiveCardinals == 0)
			{
				SampleSequenceAtTime(CachedData.Idle, IdleTime, /*bLooping=*/ true, bLockRootXY, OutPoseData);
				return;
			}

			if (ActiveCardinals == 1)
			{
				EvaluateCardinalPose(static_cast<ECardinalDir>(SingleDirIdx), SmoothedRunAlpha, TemplateContext, OutPoseData);
				return;
			}

			// Smooth multi-cardinal crossfade (handles Left <-> Right, Fwd <-> Back, and diagonals)
			FEvalPoseBuffer AccumBuffer;
			FEvalPoseBuffer DirBuffer;
			FEvalPoseBuffer BlendedBuffer;
			AccumBuffer.InitFrom(TemplateContext);
			DirBuffer.InitFrom(TemplateContext);
			BlendedBuffer.InitFrom(TemplateContext);

			float AccumWeight = 0.0f;

			for (int32 i = 0; i < static_cast<int32>(ECardinalDir::Count); ++i)
			{
				const float W = CardinalWeights[i];
				if (W <= KINDA_SMALL_NUMBER)
				{
					continue;
				}

				FAnimationPoseData DirData = DirBuffer.AsPoseData();
				EvaluateCardinalPose(static_cast<ECardinalDir>(i), SmoothedRunAlpha, TemplateContext, DirData);

				if (AccumWeight <= KINDA_SMALL_NUMBER)
				{
					AccumBuffer.Pose.CopyBonesFrom(DirBuffer.Pose);
					AccumBuffer.Curve.CopyFrom(DirBuffer.Curve);
					AccumBuffer.Attributes.CopyFrom(DirBuffer.Attributes);
					AccumWeight = W;
				}
				else
				{
					const float NewTotal = AccumWeight + W;
					const float WeightOfExisting = AccumWeight / NewTotal;

					FAnimationPoseData ExistingData = AccumBuffer.AsPoseData();
					FAnimationPoseData ResultData = BlendedBuffer.AsPoseData();
					FAnimationRuntime::BlendTwoPosesTogether(ExistingData, DirData, WeightOfExisting, ResultData);

					AccumBuffer.Pose.CopyBonesFrom(BlendedBuffer.Pose);
					AccumBuffer.Curve.CopyFrom(BlendedBuffer.Curve);
					AccumBuffer.Attributes.CopyFrom(BlendedBuffer.Attributes);
					AccumWeight = NewTotal;
				}
			}

			OutPoseData.GetPose().CopyBonesFrom(AccumBuffer.Pose);
			OutPoseData.GetCurve().CopyFrom(AccumBuffer.Curve);
			OutPoseData.GetAttributes().CopyFrom(AccumBuffer.Attributes);
			return;
		}

	case ELocomotionState::TurnInPlace:
		{
			const UAnimSequence* TurnSeq = nullptr;
			if (bActiveTurnIsLeft)
			{
				TurnSeq = (bActiveTurnIs90 && CachedData.TurnLeft90) ? CachedData.TurnLeft90 : CachedData.TurnLeft;
			}
			else
			{
				TurnSeq = (bActiveTurnIs90 && CachedData.TurnRight90) ? CachedData.TurnRight90 : CachedData.TurnRight;
			}

			if (TurnSeq)
			{
				const float WrappedTime = FMath::Fmod(TurnTime, TurnSeq->GetPlayLength());
				SampleSequenceAtTime(TurnSeq, WrappedTime, /*bLooping=*/ true, bLockRootXY, OutPoseData);
			}
			else
			{
				SampleSequenceAtTime(CachedData.Idle, IdleTime, /*bLooping=*/ true, bLockRootXY, OutPoseData);
			}
			return;
		}

	default:
		SampleSequenceAtTime(CachedData.Idle, IdleTime, /*bLooping=*/ true, bLockRootXY, OutPoseData);
		return;
	}
}

float FAnimNode_MixamoLocomotion::WrapPhase(float Phase)
{
	float Wrapped = FMath::Fmod(Phase, 1.0f);
	if (Wrapped < 0.0f)
	{
		Wrapped += 1.0f;
	}
	return Wrapped;
}

void FAnimNode_MixamoLocomotion::SampleSequenceAtTime(
	const UAnimSequence* Seq,
	float TimeSeconds,
	bool bLooping,
	bool bLockRootXY,
	FAnimationPoseData& OutPoseData)
{
	if (!Seq)
	{
		OutPoseData.GetPose().ResetToRefPose();
		return;
	}

	const float PlayLen = Seq->GetPlayLength();
	const float SampleTime = bLooping
		                         ? FMath::Fmod(FMath::Max(TimeSeconds, 0.0f), PlayLen)
		                         : FMath::Clamp(TimeSeconds, 0.0f, PlayLen);

	FAnimExtractContext ExtractCtx(static_cast<double>(SampleTime), /*bExtractRootMotion=*/ bLockRootXY);
	ExtractCtx.bLooping = bLooping;
	Seq->GetAnimationPose(OutPoseData, ExtractCtx);

	FCompactPose& Pose = OutPoseData.GetPose();
	if (bLockRootXY && Pose.GetNumBones() > 0)
	{
		FTransform& RootTM = Pose[FCompactPoseBoneIndex(0)];
		FVector Loc = RootTM.GetTranslation();
		Loc.X = 0.0f;
		Loc.Y = 0.0f;
		RootTM.SetTranslation(Loc);
	}
}

void FAnimNode_MixamoLocomotion::SampleSequenceAtPhase(
	const UAnimSequence* Seq,
	float NormalizedPhase,
	bool bLockRootXY,
	FAnimationPoseData& OutPoseData)
{
	if (!Seq)
	{
		OutPoseData.GetPose().ResetToRefPose();
		return;
	}

	const float TimeSeconds = WrapPhase(NormalizedPhase) * Seq->GetPlayLength();
	SampleSequenceAtTime(Seq, TimeSeconds, /*bLooping=*/ true, bLockRootXY, OutPoseData);
}

void FAnimNode_MixamoLocomotion::BlendWalkRunTier(
	const UAnimSequence* WalkSeq,
	const UAnimSequence* RunSeq,
	float NormalizedPhase,
	float RunAlpha,
	bool bLockRootXY,
	const FPoseContext& TemplateContext,
	FAnimationPoseData& OutPoseData)
{
	if (!WalkSeq && !RunSeq)
	{
		OutPoseData.GetPose().ResetToRefPose();
		return;
	}
	if (!RunSeq || RunAlpha <= KINDA_SMALL_NUMBER)
	{
		SampleSequenceAtPhase(WalkSeq ? WalkSeq : RunSeq, NormalizedPhase, bLockRootXY, OutPoseData);
		return;
	}
	if (!WalkSeq || RunAlpha >= 1.0f - KINDA_SMALL_NUMBER)
	{
		SampleSequenceAtPhase(RunSeq, NormalizedPhase, bLockRootXY, OutPoseData);
		return;
	}

	FEvalPoseBuffer WalkBuffer;
	FEvalPoseBuffer RunBuffer;
	WalkBuffer.InitFrom(TemplateContext);
	RunBuffer.InitFrom(TemplateContext);

	FAnimationPoseData WalkData = WalkBuffer.AsPoseData();
	FAnimationPoseData RunData = RunBuffer.AsPoseData();

	SampleSequenceAtPhase(WalkSeq, NormalizedPhase, bLockRootXY, WalkData);
	SampleSequenceAtPhase(RunSeq, NormalizedPhase, bLockRootXY, RunData);

	const float WeightOfWalk = 1.0f - RunAlpha;
	FAnimationRuntime::BlendTwoPosesTogether(WalkData, RunData, WeightOfWalk, OutPoseData);
}

void FAnimNode_MixamoLocomotion::GatherDebugData(FNodeDebugData& DebugData)
{
	static const TCHAR* StateNames[] = {
		TEXT("Idle"),
		TEXT("FreeMove"),
		TEXT("LockOnStrafe"),
		TEXT("TurnInPlace"),
		TEXT("Jump")
	};
	const int32 StateIdx = static_cast<int32>(TargetState);

	const FString DebugLine = FString::Printf(
		TEXT("%s - State:%s Speed:%.0f Locked:%d F:%.2f B:%.2f L:%.2f R:%.2f"),
		*DebugData.GetNodeName(this),
		StateNames[StateIdx],
		RuntimeSnapshot.GroundSpeed,
		RuntimeSnapshot.bIsLockedOn ? 1 : 0,
		CardinalWeights[0],
		CardinalWeights[1],
		CardinalWeights[2],
		CardinalWeights[3]);

	DebugData.AddDebugItem(DebugLine);
}