// CameraDirectorComponent.cpp
#include "CameraDirectorComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraComponent.h"
#include "Camera/CameraActor.h"
#include "CameraZoneActor.h"
#include "CombatLockOnTargetComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/SpringArmComponent.h"
#include "CombatLockOnSubsystem.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

// ============================================================================
// ULockOnCameraFOVModifier
// ============================================================================

bool ULockOnCameraFOVModifier::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	if (FMath::IsNearlyEqual(CurrentFOVOffset, TargetFOVOffset, 0.01f))
	{
		CurrentFOVOffset = TargetFOVOffset;
	}
	else
	{
		CurrentFOVOffset = FMath::FInterpTo(CurrentFOVOffset, TargetFOVOffset, DeltaTime, InterpSpeed);
	}

	if (FMath::Abs(CurrentFOVOffset) > KINDA_SMALL_NUMBER)
	{
		InOutPOV.FOV = FMath::Clamp(InOutPOV.FOV + CurrentFOVOffset, 40.0f, 130.0f);
	}

	// Return false so other modifiers (camera shakes, sprint FOV, hit effects) continue to stack.
	return false;
}

// ============================================================================
// UCameraDirectorComponent
// ============================================================================

UCameraDirectorComponent::UCameraDirectorComponent()
{
	// Tick stays disabled during normal exploration and only runs during lock-on, center-snap, or arm restore.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UCameraDirectorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Restore ProbeSize cleanly if we were destroyed mid-lock
	if (CachedSpringArm.IsValid() && bHasCachedSpringArmBase)
	{
		CachedSpringArm->ProbeSize = BaseProbeSize;
	}

	// Clean up our additive FOV modifier from PlayerCameraManager
	if (CachedFOVModifier.IsValid())
	{
		if (APlayerController* PC = Cast<APlayerController>(GetOwner()))
		{
			if (PC->PlayerCameraManager)
			{
				PC->PlayerCameraManager->RemoveCameraModifier(CachedFOVModifier.Get());
			}
		}
		CachedFOVModifier.Reset();
	}

	Super::EndPlay(EndPlayReason);
}

void UCameraDirectorComponent::PushZone(ACameraZoneActor* Zone)
{
	if (!Zone)
	{
		return;
	}

	// Move to top of recency order if re-entered
	ZoneStack.Remove(Zone);
	ZoneStack.Add(Zone);

	EvaluateStack();
}

void UCameraDirectorComponent::PopZone(ACameraZoneActor* Zone)
{
	if (!Zone)
	{
		return;
	}

	ZoneStack.Remove(Zone);
	EvaluateStack(Zone);
}

void UCameraDirectorComponent::ClearAllZones(float BlendOutTime)
{
	ZoneStack.Empty();
	CurrentActiveZone.Reset();

	if (APlayerController* PC = Cast<APlayerController>(GetOwner()))
	{
		if (APawn* Pawn = PC->GetPawn())
		{
			PC->SetViewTargetWithBlend(Pawn, BlendOutTime, VTBlend_Cubic, 2.0f, false);
		}
	}

	UpdateTickState();
}

void UCameraDirectorComponent::BeginVoidFallCamera(bool bWatchFallingPlayer, float WatchRotationSpeed)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->PlayerCameraManager)
	{
		return;
	}

	// Cancel lock-on, center snap, indoor FOV boost, and movement basis latch immediately
	SetCombatLockTarget(nullptr);
	ResetIndoorAdaptation(/*bImmediate=*/ false);
	bCenterSnapActive = false;
	NotifyMoveInputReleased();

	// Prevent dropping out of a CameraZoneActor's TriggerBox from blending back to the falling pawn
	bZoneStackLocked = true;

	// If in a Fixed CameraZoneActor, keep that zone's view frozen on screen until the black cut
	if (IsInFixedCameraZone())
	{
		bVoidWatchActive = false;
		UpdateTickState();
		return;
	}

	// Free 3P: lazily spawn a single reusable camera actor and freeze it at the exact current camera view
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!IsValid(VoidWatchCameraActor))
	{
		FActorSpawnParameters SpawnParams;
		SpawnParams.ObjectFlags |= RF_Transient;
		SpawnParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		VoidWatchCameraActor = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity,
		                                                       SpawnParams);
		if (IsValid(VoidWatchCameraActor) && VoidWatchCameraActor->GetCameraComponent())
		{
			VoidWatchCameraActor->GetCameraComponent()->bConstrainAspectRatio = false;
		}
	}

	if (IsValid(VoidWatchCameraActor))
	{
		const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
		const FRotator CamRot = PC->PlayerCameraManager->GetCameraRotation();
		VoidWatchCameraActor->SetActorLocationAndRotation(CamLoc, CamRot);

		if (UCameraComponent* WatchCam = VoidWatchCameraActor->GetCameraComponent())
		{
			WatchCam->SetFieldOfView(PC->PlayerCameraManager->GetFOVAngle());
		}

		// Seamless 0-second cut to the identical world transform: camera stops chasing the falling player
		PC->SetViewTarget(VoidWatchCameraActor);

		bVoidWatchActive = true;
		bVoidWatchFollowFallingPawn = bWatchFallingPlayer;
		VoidWatchRotSpeed = WatchRotationSpeed;
		UpdateTickState();
	}
}

void UCameraDirectorComponent::UpdateVoidWatchCamera(float DeltaTime, APawn* Pawn)
{
	if (!bVoidWatchFollowFallingPawn || !IsValid(VoidWatchCameraActor) || !IsValid(Pawn))
	{
		return;
	}

	const FVector CamLoc = VoidWatchCameraActor->GetActorLocation();
	const FVector ToFallingPawn = (Pawn->GetActorLocation() - CamLoc).GetSafeNormal();
	if (ToFallingPawn.IsNearlyZero())
	{
		return;
	}

	// Gently tilt downward toward the falling player without ever translating into the pit
	const FRotator CurrentRot = VoidWatchCameraActor->GetActorRotation();
	const FRotator DesiredRot = ToFallingPawn.Rotation();
	const FRotator NewRot = FMath::RInterpTo(CurrentRot, DesiredRot, DeltaTime, VoidWatchRotSpeed);
	VoidWatchCameraActor->SetActorRotation(NewRot);
}

void UCameraDirectorComponent::EndVoidFallCameraAndSnapToPlayer(const FRotator& DesiredRespawnControlRot)
{
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !Pawn)
	{
		bZoneStackLocked = false;
		bVoidWatchActive = false;
		return;
	}

	bZoneStackLocked = false;
	bVoidWatchActive = false;
	NotifyMoveInputReleased();
	ResetIndoorAdaptation(/*bImmediate=*/ true);

	PC->SetControlRotation(DesiredRespawnControlRot);

	if (EnsureSpringArmCached(Pawn))
	{
		CachedSpringArm->TargetArmLength = BaseTargetArmLength;
		CachedSpringArm->SocketOffset = BaseSocketOffset;
		CachedSpringArm->TargetOffset = BaseTargetOffset;
		CachedSpringArm->ProbeSize = BaseProbeSize;
		bSpringArmNeedsRestore = false;

		if (!bSpringArmLagFlushing)
		{
			bSavedEnableCameraLag = CachedSpringArm->bEnableCameraLag;
			bSavedEnableCameraRotationLag = CachedSpringArm->bEnableCameraRotationLag;
			CachedSpringArm->bEnableCameraLag = false;
			CachedSpringArm->bEnableCameraRotationLag = false;
			bSpringArmLagFlushing = true;
		}
	}

	ACameraZoneActor* TopZone = GetTopPriorityZone();
	CurrentActiveZone = TopZone;

	FViewTargetTransitionParams InstantCut;
	InstantCut.BlendTime = 0.0f;

	if (TopZone)
	{
		TopZone->NotifyActivated(Pawn);
		TopZone->SnapLookToTargetImmediately();
		PC->SetViewTarget(TopZone, InstantCut);
	}
	else
	{
		PC->SetViewTarget(Pawn, InstantCut);
	}

	if (PC->PlayerCameraManager)
	{
		PC->PlayerCameraManager->SetGameCameraCutThisFrame();
	}

	UpdateTickState();
}

void UCameraDirectorComponent::SetCombatLockTarget(UCombatLockOnTargetComponent* NewTarget)
{
	const bool bWasLocked = ActiveLockTarget.IsValid();
	ActiveLockTarget = NewTarget;
	CachedSecondaryTargets.Reset();
	SecondaryScanTimeRemaining = 0.0f;
	IndoorSpatialProbeTimeRemaining = 0.0f;

	if (IsValid(NewTarget))
	{
		InitializeDuelSide(NewTarget);

		// Only hard-reset smoothing states on fresh lock acquisition; preserve smoothness when cycling targets
		if (!bWasLocked)
		{
			SmoothedDuelSideSign = DuelSideSign;
			SmoothedSpaceAlpha = 1.0f;
			TargetCorridorCenterAlpha = 0.0f;
			SmoothedCorridorCenterAlpha = 0.0f;
			TargetCeilingPitchLimit = LockPitchMin;
			SmoothedCeilingPitchLimit = LockPitchMin;
			LastUnconstrainedArmLength = BaseTargetArmLength + LockExtraArmLength;
		}

		bCenterSnapActive = false;
		bSpringArmNeedsRestore = false;
		bIsBasisLatched = false;
		bNeedsSmoothCatchup = false;
	}
	else if (bWasLocked)
	{
		bSpringArmNeedsRestore = true;
		ResetIndoorAdaptation(/*bImmediate=*/ false);

		const bool bWasMoving = bHasValidBasis && (GFrameCounter - LastMoveInputFrame) <= 2;
		if (bWasMoving)
		{
			bIsBasisLatched = false;
			bNeedsSmoothCatchup = true;
		}
	}

	UpdateTickState();
}

bool UCameraDirectorComponent::EnsureSpringArmCached(APawn* Pawn)
{
	if (!IsValid(Pawn))
	{
		return false;
	}

	if (CachedSpringArmPawn.Get() != Pawn || !CachedSpringArm.IsValid())
	{
		CachedSpringArmPawn = Pawn;
		CachedSpringArm = Pawn->FindComponentByClass<USpringArmComponent>();
		if (CachedSpringArm.IsValid())
		{
			BaseTargetArmLength = CachedSpringArm->TargetArmLength;
			BaseProbeSize = CachedSpringArm->ProbeSize;
			BaseSocketOffset = CachedSpringArm->SocketOffset;
			BaseTargetOffset = CachedSpringArm->TargetOffset;
			bHasCachedSpringArmBase = true;
		}
		else
		{
			bHasCachedSpringArmBase = false;
		}
	}

	return CachedSpringArm.IsValid() && bHasCachedSpringArmBase;
}

ULockOnCameraFOVModifier* UCameraDirectorComponent::EnsureFOVModifier(APlayerController* PC)
{
	if (!PC || !PC->PlayerCameraManager)
	{
		return nullptr;
	}

	if (!CachedFOVModifier.IsValid())
	{
		CachedFOVModifier = Cast<ULockOnCameraFOVModifier>(
			PC->PlayerCameraManager->AddNewCameraModifier(ULockOnCameraFOVModifier::StaticClass()));
	}

	return CachedFOVModifier.Get();
}

void UCameraDirectorComponent::ResetIndoorAdaptation(bool bImmediate)
{
	TargetCorridorCenterAlpha = 0.0f;
	TargetCeilingPitchLimit = LockPitchMin;

	if (bImmediate)
	{
		SmoothedCorridorCenterAlpha = 0.0f;
		SmoothedCeilingPitchLimit = LockPitchMin;
		SmoothedSpaceAlpha = 1.0f;
	}

	if (CachedFOVModifier.IsValid())
	{
		if (bImmediate)
		{
			CachedFOVModifier->SnapFOVOffsetToZero();
		}
		else
		{
			CachedFOVModifier->SetTargetFOVOffset(0.0f, 5.0f);
		}
	}
}

void UCameraDirectorComponent::BuildIndoorProbeQueryParams(
	const APawn* Pawn,
	const UCombatLockOnTargetComponent* PrimaryTarget,
	FCollisionQueryParams& OutParams) const
{
	OutParams = FCollisionQueryParams(SCENE_QUERY_STAT(LockOnIndoorProbe), false, Pawn);
	if (Pawn)
	{
		OutParams.AddIgnoredActor(Pawn);
	}
	if (PrimaryTarget && PrimaryTarget->GetOwner())
	{
		OutParams.AddIgnoredActor(PrimaryTarget->GetOwner());
	}
	for (const TWeakObjectPtr<UCombatLockOnTargetComponent>& WeakSec : CachedSecondaryTargets)
	{
		if (const UCombatLockOnTargetComponent* Sec = WeakSec.Get())
		{
			if (const AActor* SecOwner = Sec->GetOwner())
			{
				OutParams.AddIgnoredActor(SecOwner);
			}
		}
	}
}

void UCameraDirectorComponent::UpdateIndoorSpatialProbe(
	const APawn* Pawn,
	const UCombatLockOnTargetComponent* PrimaryTarget,
	float PrimaryYaw,
	float SingleDuelMag)
{
	UWorld* World = GetWorld();
	if (!World || !Pawn || !CachedSpringArm.IsValid())
	{
		return;
	}

	FCollisionQueryParams QueryParams;
	BuildIndoorProbeQueryParams(Pawn, PrimaryTarget, QueryParams);

	const ECollisionChannel ProbeChan = CachedSpringArm->ProbeChannel.GetValue();
	const float ActiveProbeSize = bEnforceSafeLockOnProbeSize
		                              ? FMath::Max(BaseProbeSize, MinLockOnProbeSize)
		                              : BaseProbeSize;
	const FCollisionShape SideProbeSphere = FCollisionShape::MakeSphere(ActiveProbeSize + 4.0f);

	// Anchor spatial probes at the SpringArm's stable base origin (never shifted into a wall)
	const FVector ProbeOrigin = CachedSpringArm->GetComponentLocation() + BaseTargetOffset;
	const float ProbeDist = FMath::Clamp(LastUnconstrainedArmLength, BaseTargetArmLength, 650.0f);
	const float ProbePitch = FMath::Clamp(BaseLockPitch, LockPitchMin, LockPitchMax);

	auto SweepCandidateClearance = [&](float CandidateYaw, FVector& OutEndPoint) -> float
	{
		const FRotator CandRot(ProbePitch, FRotator::NormalizeAxis(CandidateYaw), 0.0f);
		const FVector CandEnd = ProbeOrigin - (CandRot.Vector() * ProbeDist);
		FHitResult Hit;
		const bool bHit = World->SweepSingleByChannel(
			Hit, ProbeOrigin, CandEnd, FQuat::Identity, ProbeChan, SideProbeSphere, QueryParams);

		OutEndPoint = bHit ? Hit.Location : CandEnd;
		return bHit ? FMath::Clamp(Hit.Time, 0.0f, 1.0f) : 1.0f;
	};

	// 1. 3-Candidate Side & Corridor Negotiation (Current 3/4, Opposite 3/4, Centerline)
	FVector CurrEnd, OppEnd, CenterEnd;
	float CurrRatio = SweepCandidateClearance(PrimaryYaw + (SingleDuelMag * DuelSideSign), CurrEnd);
	float OppRatio = SweepCandidateClearance(PrimaryYaw - (SingleDuelMag * DuelSideSign), OppEnd);
	const float CenterRatio = SweepCandidateClearance(PrimaryYaw, CenterEnd);

	// Flip duel side smoothly if current side is pinned against a wall and opposite side is meaningfully clearer
	const double Now = World->GetTimeSeconds();
	const bool bCooldownElapsed = (Now - LastSideFlipTime) >= SideFlipCooldown;
	if (bCooldownElapsed
		&& CurrRatio < SideFlipTriggerClearance
		&& OppRatio > (CurrRatio + SideFlipHysteresis))
	{
		DuelSideSign = -DuelSideSign;
		LastSideFlipTime = Now;
		Swap(CurrRatio, OppRatio);
		Swap(CurrEnd, OppEnd);
	}

	// If walls crowd the active side (or both sides in a corridor), blend oblique yaw toward centerline
	const float SideTightness = 1.0f - FMath::Clamp(
		CurrRatio / FMath::Max(CorridorNarrowThreshold, KINDA_SMALL_NUMBER), 0.0f, 1.0f);
	const bool bCenterIsClearer = CenterRatio > (CurrRatio + 0.10f);
	const bool bBothSidesCramped = FMath::Max(CurrRatio, OppRatio) < CorridorNarrowThreshold;
	TargetCorridorCenterAlpha = (bCenterIsClearer || bBothSidesCramped) ? SideTightness : 0.0f;

	// 2. Overhead Ceiling Probe (automatically flattens downward pitch under low roofs/doorways)
	const FVector CeilingEnd = ProbeOrigin + FVector(0.0f, 0.0f, CeilingProbeHeight);
	FHitResult CeilingHit;
	const bool bHitCeiling = World->SweepSingleByChannel(
		CeilingHit,
		ProbeOrigin,
		CeilingEnd,
		FQuat::Identity,
		ProbeChan,
		FCollisionShape::MakeSphere(24.0f),
		QueryParams);

	if (bHitCeiling)
	{
		// Exact trigonometry: L * sin(|pitch|) <= AvailableCeilingRise
		const float AvailableRise = FMath::Max(0.0f, CeilingHit.Distance - CeilingClearanceMargin);
		const float RefArm = FMath::Max(CachedSpringArm->TargetArmLength, MinIndoorArmLength);
		const float SinMaxDown = FMath::Clamp(AvailableRise / RefArm, 0.0f, 1.0f);
		const float MaxDownDeg = FMath::RadiansToDegrees(FMath::Asin(SinMaxDown));
		TargetCeilingPitchLimit = FMath::Clamp(-MaxDownDeg, LockPitchMin, IndoorCeilingFlatPitchMax);
	}
	else
	{
		TargetCeilingPitchLimit = LockPitchMin;
	}

	if (bDebugDrawLockFraming)
	{
		auto RatioToColor = [](float Ratio) -> FColor
		{
			if (Ratio > 0.75f) return FColor::Green;
			if (Ratio > 0.45f) return FColor::Orange;
			return FColor::Red;
		};
		DrawDebugLine(World, ProbeOrigin, CurrEnd, RatioToColor(CurrRatio), false, IndoorSpatialProbeInterval, 0, 2.0f);
		DrawDebugLine(World, ProbeOrigin, OppEnd, RatioToColor(OppRatio), false, IndoorSpatialProbeInterval, 0, 1.0f);
		DrawDebugLine(World, ProbeOrigin, CenterEnd, FColor::Cyan, false, IndoorSpatialProbeInterval, 0, 1.0f);
		if (bHitCeiling)
		{
			DrawDebugLine(World, ProbeOrigin, CeilingHit.Location, FColor::Purple, false, IndoorSpatialProbeInterval, 0, 1.5f);
			DrawDebugSphere(World, CeilingHit.Location, 14.0f, 8, FColor::Purple, false, IndoorSpatialProbeInterval, 0, 1.5f);
		}
	}
}

void UCameraDirectorComponent::InitializeDuelSide(const UCombatLockOnTargetComponent* NewTarget)
{
	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	const APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !Pawn || !IsValid(NewTarget))
	{
		return;
	}

	const FVector PlayerToTarget2D = (NewTarget->GetLockWorldLocation() - Pawn->GetActorLocation()).GetSafeNormal2D();
	if (PlayerToTarget2D.IsNearlyZero())
	{
		return;
	}

	const float PrimaryYaw = PlayerToTarget2D.Rotation().Yaw;
	const float CurrentCamYaw = PC->PlayerCameraManager
		                            ? PC->PlayerCameraManager->GetCameraRotation().Yaw
		                            : PC->GetControlRotation().Yaw;

	// Choose whichever 3/4 side the camera is already leaning toward (small deadzone keeps current preference)
	const float DeltaYaw = FMath::FindDeltaAngleDegrees(PrimaryYaw, CurrentCamYaw);
	if (FMath::Abs(DeltaYaw) >= 10.0f)
	{
		DuelSideSign = (DeltaYaw >= 0.0f) ? 1.0f : -1.0f;
	}
}

void UCameraDirectorComponent::RefreshNearbyFramingTargets(
	const APawn* Pawn,
	const UCombatLockOnTargetComponent* PrimaryTarget)
{
	CachedSecondaryTargets.Reset();

	if (MaxSecondaryFramingTargets <= 0 || MultiTargetSearchRadius <= KINDA_SMALL_NUMBER || !Pawn || !PrimaryTarget)
	{
		return;
	}

	UWorld* World = GetWorld();
	UCombatLockOnSubsystem* Sub = World ? World->GetSubsystem<UCombatLockOnSubsystem>() : nullptr;
	if (!Sub)
	{
		return;
	}

	const FVector PlayerLoc = Pawn->GetActorLocation();
	const float SearchRadiusSq = FMath::Square(MultiTargetSearchRadius);

	struct FNearbyCandidate
	{
		UCombatLockOnTargetComponent* Target = nullptr;
		float DistSq = 0.0f;
	};
	TArray<FNearbyCandidate, TInlineAllocator<16>> Candidates;

	for (const TWeakObjectPtr<UCombatLockOnTargetComponent>& WeakTarget : Sub->GetRegisteredTargets())
	{
		UCombatLockOnTargetComponent* Candidate = WeakTarget.Get();
		if (!IsValid(Candidate) || Candidate == PrimaryTarget || !Candidate->CanBeLockedOn())
		{
			continue;
		}

		const float DistSq = FVector::DistSquared(PlayerLoc, Candidate->GetLockWorldLocation());
		if (DistSq <= SearchRadiusSq)
		{
			Candidates.Add({Candidate, DistSq});
		}
	}

	if (Candidates.Num() == 0)
	{
		return;
	}

	Candidates.Sort([](const FNearbyCandidate& A, const FNearbyCandidate& B)
	{
		return A.DistSq < B.DistSq;
	});

	// LOS-gate secondary targets on the camera probe channel so enemies in adjacent rooms
	// never drag FocusPoint or inflate arm pullback through indoor walls.
	const FVector EyeLoc = PlayerLoc + FVector(0.0f, 0.0f, 65.0f);
	const ECollisionChannel TraceChannel = CachedSpringArm.IsValid()
		                                       ? CachedSpringArm->ProbeChannel.GetValue()
		                                       : ECC_Camera;

	FCollisionQueryParams BaseLOSParams(SCENE_QUERY_STAT(LockOnSecondaryFramingLOS), false, Pawn);
	BaseLOSParams.AddIgnoredActor(Pawn);
	if (const AActor* PrimaryOwner = PrimaryTarget->GetOwner())
	{
		BaseLOSParams.AddIgnoredActor(PrimaryOwner);
	}

	CachedSecondaryTargets.Reserve(FMath::Min(Candidates.Num(), MaxSecondaryFramingTargets));
	for (const FNearbyCandidate& Entry : Candidates)
	{
		if (CachedSecondaryTargets.Num() >= MaxSecondaryFramingTargets)
		{
			break;
		}

		FCollisionQueryParams CandParams = BaseLOSParams;
		if (const AActor* SecOwner = Entry.Target->GetOwner())
		{
			CandParams.AddIgnoredActor(SecOwner);
		}

		FHitResult Hit;
		if (!World->LineTraceSingleByChannel(Hit, EyeLoc, Entry.Target->GetLockWorldLocation(), TraceChannel, CandParams))
		{
			CachedSecondaryTargets.Add(Entry.Target);
		}
	}
}

void UCameraDirectorComponent::UpdateFreeCameraLockOn(float DeltaTime, APlayerController* PC, APawn* Pawn)
{
	const UCombatLockOnTargetComponent* TargetComp = ActiveLockTarget.Get();
	if (!IsValid(TargetComp))
	{
		SetCombatLockTarget(nullptr);
		return;
	}

	const bool bHasSpringArm = EnsureSpringArmCached(Pawn);

	// 1. Periodically refresh closest visible secondary targets from the world subsystem
	SecondaryScanTimeRemaining -= DeltaTime;
	if (SecondaryScanTimeRemaining <= 0.0f)
	{
		RefreshNearbyFramingTargets(Pawn, TargetComp);
		SecondaryScanTimeRemaining = SecondaryScanInterval;
	}

	const FVector PlayerLoc = Pawn->GetActorLocation() + FVector(0.0f, 0.0f, 65.0f);
	const FVector PrimaryLoc = TargetComp->GetLockWorldLocation();
	const FVector PlayerToPrimary = PrimaryLoc - PlayerLoc;
	const float PrimaryDist = PlayerToPrimary.Size();
	const FVector PlayerToPrimary2D = PlayerToPrimary.GetSafeNormal2D();

	const FRotator CurrentControlRot = PC->GetControlRotation();
	const float PrimaryYaw = PlayerToPrimary2D.IsNearlyZero()
		                         ? CurrentControlRot.Yaw
		                         : PlayerToPrimary2D.Rotation().Yaw;

	// Compute single-target oblique duel angle magnitude early so spatial probes test the exact angle
	const float DuelDistAlpha = FMath::Clamp(
		(PrimaryDist - DuelAngleNearDistance) / FMath::Max(DuelAngleFarDistance - DuelAngleNearDistance, 1.0f),
		0.0f,
		1.0f);
	const float SingleDuelMag = FMath::Lerp(SingleTargetNearYawAngle, SingleTargetFarYawAngle, DuelDistAlpha);

	// 2. Periodically probe walls & ceiling automatically (0 placed actors needed)
	if (bHasSpringArm)
	{
		IndoorSpatialProbeTimeRemaining -= DeltaTime;
		if (IndoorSpatialProbeTimeRemaining <= 0.0f)
		{
			UpdateIndoorSpatialProbe(Pawn, TargetComp, PrimaryYaw, SingleDuelMag);
			IndoorSpatialProbeTimeRemaining = IndoorSpatialProbeInterval;
		}
	}

	// Smooth indoor negotiation scalars to guarantee zero snapping in corridors/doorways
	SmoothedDuelSideSign = FMath::FInterpTo(SmoothedDuelSideSign, DuelSideSign, DeltaTime, DuelSideFlipInterpSpeed);
	SmoothedCorridorCenterAlpha = FMath::FInterpTo(SmoothedCorridorCenterAlpha, TargetCorridorCenterAlpha, DeltaTime, 5.0f);
	SmoothedCeilingPitchLimit = FMath::FInterpTo(SmoothedCeilingPitchLimit, TargetCeilingPitchLimit, DeltaTime, 5.5f);

	// 3. Compute smooth proximity weights for active visible secondary targets
	struct FActiveSecondary
	{
		FVector Location = FVector::ZeroVector;
		float Weight = 0.0f;
		float RadiusScale = 1.0f;
	};
	TArray<FActiveSecondary, TInlineAllocator<6>> ActiveSecondaries;

	const float InnerRadius = MultiTargetSearchRadius * MultiTargetInnerRadiusRatio;
	float MaxSecondaryWeight = 0.0f;

	for (const TWeakObjectPtr<UCombatLockOnTargetComponent>& WeakSec : CachedSecondaryTargets)
	{
		const UCombatLockOnTargetComponent* SecComp = WeakSec.Get();
		if (!IsValid(SecComp) || !SecComp->CanBeLockedOn())
		{
			continue;
		}

		const FVector SecLoc = SecComp->GetLockWorldLocation();
		const float SecDist = FVector::Dist(PlayerLoc, SecLoc);
		if (SecDist >= MultiTargetSearchRadius)
		{
			continue;
		}

		const float Weight = 1.0f - FMath::SmoothStep(InnerRadius, MultiTargetSearchRadius, SecDist);
		if (Weight > KINDA_SMALL_NUMBER)
		{
			ActiveSecondaries.Add({SecLoc, Weight, SecComp->GetFramingRadiusScale()});
			MaxSecondaryWeight = FMath::Max(MaxSecondaryWeight, Weight);
		}
	}

	const float MultiTargetBlend = FMath::Clamp(MaxSecondaryWeight, 0.0f, 1.0f);

	// 4. Solve Yaw: Single-Target 3/4 Duel Angle blended with Multi-Target Cluster Angle & Corridor Centering
	const float SingleYawOffset = SingleDuelMag * SmoothedDuelSideSign;

	float MultiYawOffset = SingleYawOffset;
	if (ActiveSecondaries.Num() > 0)
	{
		const float CurrentYawOffset = FMath::FindDeltaAngleDegrees(PrimaryYaw, CurrentControlRot.Yaw);
		const float StableRearSign = (FMath::Abs(CurrentYawOffset) >= 5.0f)
			                             ? (CurrentYawOffset >= 0.0f ? 1.0f : -1.0f)
			                             : DuelSideSign;

		float WeightedBiasSum = 0.0f;
		float TotalBiasWeight = 0.0f;
		float MinRelAngle = 0.0f;
		float MaxRelAngle = 0.0f;

		for (const FActiveSecondary& Sec : ActiveSecondaries)
		{
			const FVector ToSec2D = (Sec.Location - PlayerLoc).GetSafeNormal2D();
			if (ToSec2D.IsNearlyZero())
			{
				continue;
			}

			float RelAngle = FMath::FindDeltaAngleDegrees(PrimaryYaw, ToSec2D.Rotation().Yaw);
			MinRelAngle = FMath::Min(MinRelAngle, RelAngle);
			MaxRelAngle = FMath::Max(MaxRelAngle, RelAngle);

			// Stabilize enemies crossing directly behind the player (+/-180 deg) so camera doesn't snap sides
			if (FMath::Abs(RelAngle) > 155.0f)
			{
				RelAngle = StableRearSign * FMath::Abs(RelAngle);
			}

			const float TargetBias = FMath::Clamp(RelAngle * 0.55f, -MaxMultiTargetYawAngle, MaxMultiTargetYawAngle);
			WeightedBiasSum += TargetBias * Sec.Weight;
			TotalBiasWeight += Sec.Weight;
		}

		if (TotalBiasWeight > KINDA_SMALL_NUMBER)
		{
			MultiYawOffset = WeightedBiasSum / TotalBiasWeight;

			// If enemies are tightly stacked in front, retain a gentle 3/4 duel angle so player doesn't block them
			const float AngularSpread = MaxRelAngle - MinRelAngle;
			const float NarrowClusterAlpha = 1.0f - FMath::Clamp(AngularSpread / 35.0f, 0.0f, 1.0f);
			const float MinClusterOffset = SingleYawOffset * NarrowClusterAlpha;
			if (FMath::Abs(MultiYawOffset) < FMath::Abs(MinClusterOffset))
			{
				MultiYawOffset = MinClusterOffset;
			}
		}
	}

	// Attenuate oblique yaw swing inside narrow corridors so camera aligns cleanly down the hallway axis
	float FinalYawOffset = FMath::Lerp(SingleYawOffset, MultiYawOffset, MultiTargetBlend);
	FinalYawOffset *= (1.0f - (SmoothedCorridorCenterAlpha * 0.85f));
	const float DesiredYaw = FRotator::NormalizeAxis(PrimaryYaw + FinalYawOffset);

	// 5. Solve Focus Point & World-Space Boom Pivot (TargetOffset)
	const FVector ClampedPrimaryLoc = PlayerLoc + PlayerToPrimary.GetClampedToMaxSize(MaxPrimaryFramingDistance);
	const FVector SingleFocus = FMath::Lerp(PlayerLoc, ClampedPrimaryLoc, LockCameraFocusWeight);

	FVector MultiFocus = SingleFocus;
	if (ActiveSecondaries.Num() > 0)
	{
		FVector PosSum = (PlayerLoc * MultiPlayerFocusWeight) + (ClampedPrimaryLoc * MultiPrimaryFocusWeight);
		float WeightSum = MultiPlayerFocusWeight + MultiPrimaryFocusWeight;

		for (const FActiveSecondary& Sec : ActiveSecondaries)
		{
			const float W = Sec.Weight * MultiSecondaryFocusWeight;
			PosSum += Sec.Location * W;
			WeightSum += W;
		}
		MultiFocus = PosSum / FMath::Max(WeightSum, KINDA_SMALL_NUMBER);
	}

	const FVector FocusPoint = FMath::Lerp(SingleFocus, MultiFocus, MultiTargetBlend);
	FVector DesiredTargetOffset = FocusPoint - PlayerLoc;
	{
		// Scale pivot shift down when confined indoors so boom stays anchored near player center
		const float IndoorPivotScale = FMath::Lerp(MinIndoorTargetOffsetScale, 1.0f, SmoothedSpaceAlpha);
		DesiredTargetOffset *= IndoorPivotScale;

		const FVector2D OffsetXY = FVector2D(DesiredTargetOffset.X, DesiredTargetOffset.Y)
			.GetClampedToMaxSize(MaxFramingTargetOffset);
		DesiredTargetOffset = FVector(
			OffsetXY.X,
			OffsetXY.Y,
			FMath::Clamp(DesiredTargetOffset.Z, -MaxFramingTargetOffsetZ, MaxFramingTargetOffsetZ));
	}

	// 6. Solve Pitch (decoupled from post-collision camera location + ceiling-aware flattening)
	const float HorizontalFocusDist = FMath::Max(FVector::Dist2D(PlayerLoc, FocusPoint), 100.0f);
	const float FocusElevationDeg = FMath::RadiansToDegrees(
		FMath::Atan2(FocusPoint.Z - PlayerLoc.Z, HorizontalFocusDist));

	float DesiredPitch = BaseLockPitch + FMath::Clamp(FocusElevationDeg * 0.5f, -12.0f, 10.0f);
	const float CloseAlpha = 1.0f - FMath::Clamp(PrimaryDist / 700.0f, 0.0f, 1.0f);
	DesiredPitch -= (CloseAlpha * 6.0f);
	DesiredPitch -= (MultiTargetBlend * MultiTargetExtraPitchDown * SmoothedSpaceAlpha);

	const float EffectivePitchMin = FMath::Clamp(SmoothedCeilingPitchLimit, LockPitchMin, IndoorCeilingFlatPitchMax);
	const float EffectivePitchMax = FMath::Max(LockPitchMax, EffectivePitchMin);
	DesiredPitch = FMath::Clamp(DesiredPitch, EffectivePitchMin, EffectivePitchMax);

	const FRotator DesiredControlRot(DesiredPitch, DesiredYaw, 0.0f);
	const FRotator NewControlRot = FMath::RInterpTo(
		CurrentControlRot,
		DesiredControlRot,
		DeltaTime,
		LockCameraRotInterpSpeed);
	PC->SetControlRotation(NewControlRot);

	// 7. Solve FOV-Driven Bounded Arm Length, Sphere-Swept Pivot Safety, & Indoor FOV Compensation
	if (bHasSpringArm)
	{
		// Enforce frustum-safe ProbeSize during lock-on to stop near-clip edges slicing through walls
		const float ActiveProbeSize = bEnforceSafeLockOnProbeSize
			                              ? FMath::Max(BaseProbeSize, MinLockOnProbeSize)
			                              : BaseProbeSize;
		CachedSpringArm->ProbeSize = ActiveProbeSize;

		const float RadiusScale = TargetComp->GetFramingRadiusScale();
		const float MinLockArm = BaseTargetArmLength + (LockExtraArmLength * RadiusScale);
		const float MaxLockArm = FMath::Min(
			BaseTargetArmLength + (MaxLockExtraArmLength * FMath::Max(1.0f, RadiusScale)),
			AbsoluteMaxLockArmLength);

		// Account for live FOV (including any active indoor FOV compensation)
		const float HFOV = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 90.0f;
		float AspectRatio = 16.0f / 9.0f;
		int32 ViewX = 0, ViewY = 0;
		PC->GetViewportSize(ViewX, ViewY);
		if (ViewX > 0 && ViewY > 0)
		{
			AspectRatio = static_cast<float>(ViewX) / static_cast<float>(ViewY);
		}

		const float TanHalfH = FMath::Max(
			FMath::Tan(FMath::DegreesToRadians(HFOV * 0.5f)) * FramingScreenMargin, 0.1f);
		const float TanHalfV = FMath::Max(TanHalfH / AspectRatio, 0.1f);

		const FRotationMatrix DesiredCamMat(DesiredControlRot);
		const FVector CamForward = DesiredCamMat.GetUnitAxis(EAxis::X);
		const FVector CamRight = DesiredCamMat.GetUnitAxis(EAxis::Y);
		const FVector CamUp = DesiredCamMat.GetUnitAxis(EAxis::Z);
		const FVector PivotWorld = PlayerLoc + DesiredTargetOffset;

		auto ComputeRequiredArm = [&](const FVector& SubjectLoc, float SubjectRadius) -> float
		{
			const FVector Delta = SubjectLoc - PivotWorld;
			const float LocalZ = FVector::DotProduct(Delta, CamForward);
			const float LocalX = FMath::Abs(FVector::DotProduct(Delta, CamRight)) + SubjectRadius;
			const float LocalY = FMath::Abs(FVector::DotProduct(Delta, CamUp)) + SubjectRadius;

			const float ArmH = (LocalX / TanHalfH) - LocalZ;
			const float ArmV = (LocalY / TanHalfV) - LocalZ;
			const float ArmClearance = MinCameraToSubjectDistance - LocalZ;
			return FMath::Max3(ArmH, ArmV, ArmClearance);
		};

		float RequiredArm = MinLockArm;
		RequiredArm = FMath::Max(RequiredArm, ComputeRequiredArm(PlayerLoc, PlayerFramingRadius));
		RequiredArm = FMath::Max(RequiredArm, ComputeRequiredArm(ClampedPrimaryLoc, EnemyFramingRadius * RadiusScale));

		for (const FActiveSecondary& Sec : ActiveSecondaries)
		{
			const float SecArm = ComputeRequiredArm(Sec.Location, EnemyFramingRadius * Sec.RadiusScale);
			RequiredArm = FMath::Max(RequiredArm, FMath::Lerp(MinLockArm, SecArm, Sec.Weight));
		}

		const float UnconstrainedArmLength = FMath::Clamp(RequiredArm, MinLockArm, MaxLockArm);
		LastUnconstrainedArmLength = UnconstrainedArmLength;

		// Mirror lateral shoulder offset with smoothed duel side & collapse it when confined by walls
		FVector EffectiveAdditionalSocket = LockAdditionalSocketOffset;
		EffectiveAdditionalSocket.Y *= (-SmoothedDuelSideSign)
			* (1.0f - (MultiTargetBlend * 0.7f))
			* SmoothedSpaceAlpha;
		const FVector DesiredSocketOffset = BaseSocketOffset + EffectiveAdditionalSocket;

		// Guard boom pivot against walls using a sphere sweep from the SpringArm's TRUE world origin
		const FVector SpringArmCompLoc = CachedSpringArm->GetComponentLocation();
		const float MaxSafePivotOffset = UnconstrainedArmLength * 0.42f;
		if (DesiredTargetOffset.SizeSquared() > FMath::Square(MaxSafePivotOffset))
		{
			DesiredTargetOffset = DesiredTargetOffset.GetSafeNormal() * MaxSafePivotOffset;
		}

		FVector FinalTargetOffset = BaseTargetOffset + DesiredTargetOffset;
		bool bPivotBlocked = false;
		float SafePivotMaxDist = FinalTargetOffset.Size();

		UWorld* World = GetWorld();
		FCollisionQueryParams SweepParams;
		BuildIndoorProbeQueryParams(Pawn, TargetComp, SweepParams);
		const ECollisionChannel ProbeChan = CachedSpringArm->ProbeChannel.GetValue();

		if (World && FinalTargetOffset.SizeSquared() > 4.0f)
		{
			FHitResult PivotHit;
			const float PivotSafetyRadius = ActiveProbeSize + 6.0f;
			if (World->SweepSingleByChannel(
				PivotHit,
				SpringArmCompLoc,
				SpringArmCompLoc + FinalTargetOffset,
				FQuat::Identity,
				ProbeChan,
				FCollisionShape::MakeSphere(PivotSafetyRadius),
				SweepParams))
			{
				bPivotBlocked = true;
				SafePivotMaxDist = PivotHit.bStartPenetrating ? 0.0f : FMath::Max(0.0f, PivotHit.Distance - 6.0f);
				FinalTargetOffset = FinalTargetOffset.GetSafeNormal() * SafePivotMaxDist;
			}
		}

		// Interpolate TargetOffset faster inward than outward, and hard-clamp if blocked so ArmOrigin never enters walls
		const bool bPivotShrinking = FinalTargetOffset.SizeSquared() < CachedSpringArm->TargetOffset.SizeSquared();
		const float PivotInterpSpeed = bPivotShrinking ? IndoorArmPullInSpeed : LockSpringArmInterpSpeed;
		FVector NextTargetOffset = FMath::VInterpTo(
			CachedSpringArm->TargetOffset, FinalTargetOffset, DeltaTime, PivotInterpSpeed);
		if (bPivotBlocked && NextTargetOffset.SizeSquared() > FMath::Square(SafePivotMaxDist))
		{
			NextTargetOffset = FinalTargetOffset;
		}
		CachedSpringArm->TargetOffset = NextTargetOffset;

		CachedSpringArm->SocketOffset = FMath::VInterpTo(
			CachedSpringArm->SocketOffset, DesiredSocketOffset, DeltaTime, LockSpringArmInterpSpeed);

		// Active-Ray Room Depth Sweep (matches USpringArmComponent::UpdateDesiredArmLocation geometry)
		float AvailableArmDist = UnconstrainedArmLength;
		if (World)
		{
			const FVector FinalArmOrigin = SpringArmCompLoc + NextTargetOffset;
			const FRotationMatrix LiveCamMat(NewControlRot);
			const FVector UnclampedCamLoc = FinalArmOrigin
				- (LiveCamMat.GetUnitAxis(EAxis::X) * UnconstrainedArmLength)
				+ LiveCamMat.TransformVector(CachedSpringArm->SocketOffset);

			FHitResult ArmHit;
			if (World->SweepSingleByChannel(
				ArmHit,
				FinalArmOrigin,
				UnclampedCamLoc,
				FQuat::Identity,
				ProbeChan,
				FCollisionShape::MakeSphere(ActiveProbeSize + 4.0f),
				SweepParams))
			{
				if (ArmHit.bStartPenetrating)
				{
					AvailableArmDist = MinIndoorArmLength;
				}
				else
				{
					const float HitArm = (UnconstrainedArmLength * FMath::Clamp(ArmHit.Time, 0.0f, 1.0f))
						- IndoorWallClearanceBuffer;
					AvailableArmDist = FMath::Max(MinIndoorArmLength, HitArm);
				}
			}
		}

		const float BoundedArmLength = FMath::Clamp(AvailableArmDist, MinIndoorArmLength, UnconstrainedArmLength);

		// Derive SpaceAlpha [0 = tight room/wall contact, 1 = full unobstructed framing]
		const float TargetSpaceAlpha = FMath::Clamp(
			(AvailableArmDist - MinIndoorArmLength) / FMath::Max(UnconstrainedArmLength - MinIndoorArmLength, 1.0f),
			0.0f,
			1.0f);
		const float SpaceInterpSpeed = (TargetSpaceAlpha < SmoothedSpaceAlpha) ? 10.0f : 3.5f;
		SmoothedSpaceAlpha = FMath::FInterpTo(SmoothedSpaceAlpha, TargetSpaceAlpha, DeltaTime, SpaceInterpSpeed);

		// Asymmetrical arm interpolation: fast pull-in on wall approach, gentle ease-out past doorways
		const float ArmInterpSpeed = (BoundedArmLength < CachedSpringArm->TargetArmLength)
			                             ? IndoorArmPullInSpeed
			                             : FMath::Min(LockSpringArmInterpSpeed, IndoorArmRecoverSpeed);
		CachedSpringArm->TargetArmLength = FMath::FInterpTo(
			CachedSpringArm->TargetArmLength, BoundedArmLength, DeltaTime, ArmInterpSpeed);

		// Trade lost indoor pullback distance for subtle additive FOV so enemies remain readable in frame
		if (MaxIndoorFOVCompensation > KINDA_SMALL_NUMBER)
		{
			if (ULockOnCameraFOVModifier* FOVMod = EnsureFOVModifier(PC))
			{
				const float ArmDeficit = FMath::Max(0.0f, UnconstrainedArmLength - BoundedArmLength);
				const float DeficitAlpha = FMath::Clamp(
					ArmDeficit / FMath::Max(MaxLockExtraArmLength, 150.0f), 0.0f, 1.0f);
				const float DesiredFOVOffset = DeficitAlpha * MaxIndoorFOVCompensation;
				FOVMod->SetTargetFOVOffset(DesiredFOVOffset, 5.5f);
			}
		}

		if (bDebugDrawLockFraming && World)
		{
			DrawDebugSphere(World, SpringArmCompLoc + NextTargetOffset, 18.0f, 10, FColor::Cyan, false, -1.0f, 0, 2.0f);
			DrawDebugCircle(World, Pawn->GetActorLocation(), MultiTargetSearchRadius, 32, FColor::Yellow, false,
			                -1.0f, 0, 1.5f, FVector(1, 0, 0), FVector(0, 1, 0), false);
			for (const FActiveSecondary& Sec : ActiveSecondaries)
			{
				DrawDebugLine(World, SpringArmCompLoc + NextTargetOffset, Sec.Location, FColor::Green, false, -1.0f, 0,
				              1.5f);
			}
		}
	}
}

void UCameraDirectorComponent::RestoreSpringArmToBase(float DeltaTime, APawn* Pawn)
{
	if (!EnsureSpringArmCached(Pawn))
	{
		bSpringArmNeedsRestore = false;
		UpdateTickState();
		return;
	}

	CachedSpringArm->TargetArmLength = FMath::FInterpTo(
		CachedSpringArm->TargetArmLength,
		BaseTargetArmLength,
		DeltaTime,
		LockSpringArmInterpSpeed);

	CachedSpringArm->SocketOffset = FMath::VInterpTo(
		CachedSpringArm->SocketOffset,
		BaseSocketOffset,
		DeltaTime,
		LockSpringArmInterpSpeed);

	CachedSpringArm->TargetOffset = FMath::VInterpTo(
		CachedSpringArm->TargetOffset,
		BaseTargetOffset,
		DeltaTime,
		LockSpringArmInterpSpeed);

	const bool bArmDone = FMath::IsNearlyEqual(CachedSpringArm->TargetArmLength, BaseTargetArmLength, 1.0f);
	const bool bOffsetDone = CachedSpringArm->SocketOffset.Equals(BaseSocketOffset, 1.0f);
	const bool bTargetOffsetDone = CachedSpringArm->TargetOffset.Equals(BaseTargetOffset, 1.0f);

	if (bArmDone && bOffsetDone && bTargetOffsetDone)
	{
		CachedSpringArm->TargetArmLength = BaseTargetArmLength;
		CachedSpringArm->SocketOffset = BaseSocketOffset;
		CachedSpringArm->TargetOffset = BaseTargetOffset;
		CachedSpringArm->ProbeSize = BaseProbeSize;
		bSpringArmNeedsRestore = false;
		UpdateTickState();
	}
}

void UCameraDirectorComponent::RestoreSpringArmLagAfterTeleport()
{
	if (!bSpringArmLagFlushing)
	{
		return;
	}

	if (CachedSpringArm.IsValid())
	{
		CachedSpringArm->bEnableCameraLag = bSavedEnableCameraLag;
		CachedSpringArm->bEnableCameraRotationLag = bSavedEnableCameraRotationLag;
	}
	bSpringArmLagFlushing = false;
}

ACameraZoneActor* UCameraDirectorComponent::GetTopPriorityZone()
{
	// Prune any destroyed/streamed-out zones first
	ZoneStack.RemoveAll([](const TWeakObjectPtr<ACameraZoneActor>& Ptr) { return !Ptr.IsValid(); });

	ACameraZoneActor* BestZone = nullptr;
	for (const TWeakObjectPtr<ACameraZoneActor>& Entry : ZoneStack)
	{
		ACameraZoneActor* Candidate = Entry.Get();
		// >= ensures newer zones win ties at equal priority
		if (!BestZone || Candidate->Priority >= BestZone->Priority)
		{
			BestZone = Candidate;
		}
	}
	return BestZone;
}

void UCameraDirectorComponent::EvaluateStack(const ACameraZoneActor* ExitingZone)
{
	if (bZoneStackLocked)
	{
		return;
	}

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC)
	{
		return;
	}

	ACameraZoneActor* NextZone = GetTopPriorityZone();
	if (NextZone == CurrentActiveZone.Get())
	{
		return;
	}

	// Latch the outgoing movement basis if the player is actively holding a direction during the cut
	const bool bWasMoving = bHasValidBasis && (GFrameCounter - LastMoveInputFrame) <= 2;
	if (bLatchBasisOnCameraSwitch && bWasMoving && !ActiveLockTarget.IsValid())
	{
		bIsBasisLatched = true;
		bNeedsSmoothCatchup = false;
	}

	CurrentActiveZone = NextZone;

	if (NextZone)
	{
		bCenterSnapActive = false;
		// Ease out indoor FOV boost when transitioning into an authored fixed camera zone
		ResetIndoorAdaptation(/*bImmediate=*/ false);
		NextZone->NotifyActivated(PC->GetPawn());
		PC->SetViewTarget(NextZone, NextZone->BlendIn.ToTransitionParams());
	}
	else if (APawn* Pawn = PC->GetPawn())
	{
		FViewTargetTransitionParams OutParams;
		if (ExitingZone)
		{
			OutParams = ExitingZone->BlendOut.ToTransitionParams();
		}
		else
		{
			OutParams.BlendTime = 0.5f;
			OutParams.BlendFunction = VTBlend_Cubic;
			OutParams.BlendExp = 2.0f;
		}

		PC->SetViewTarget(Pawn, OutParams);
	}

	UpdateTickState();
}

void UCameraDirectorComponent::RequestCameraCenterSnap()
{
	if (IsInFixedCameraZone() || ActiveLockTarget.IsValid())
	{
		return;
	}

	bCenterSnapActive = true;
	UpdateTickState();
}

void UCameraDirectorComponent::NotifyManualLookInput()
{
	if (bCenterSnapActive)
	{
		bCenterSnapActive = false;
		UpdateTickState();
	}
}

void UCameraDirectorComponent::UpdateTickState()
{
	const bool bNeedLockDrive = ActiveLockTarget.IsValid() && !IsInFixedCameraZone();
	const bool bNeedSnapDrive = bCenterSnapActive && !IsInFixedCameraZone();
	const bool bNeedsTick = bNeedLockDrive || bNeedSnapDrive || bSpringArmNeedsRestore || bVoidWatchActive;
	SetComponentTickEnabled(bNeedsTick);
}

void UCameraDirectorComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	APlayerController* PC = Cast<APlayerController>(GetOwner());
	APawn* Pawn = PC ? PC->GetPawn() : nullptr;
	if (!PC || !Pawn)
	{
		return;
	}

	if (bVoidWatchActive)
	{
		UpdateVoidWatchCamera(DeltaTime, Pawn);
		return;
	}

	if (!IsInFixedCameraZone())
	{
		if (ActiveLockTarget.IsValid())
		{
			UpdateFreeCameraLockOn(DeltaTime, PC, Pawn);
			return;
		}

		if (bCenterSnapActive)
		{
			UpdateCameraCenterSnap(DeltaTime, PC, Pawn);
		}
	}

	if (bSpringArmNeedsRestore)
	{
		RestoreSpringArmToBase(DeltaTime, Pawn);
	}
}

void UCameraDirectorComponent::UpdateCameraCenterSnap(float DeltaTime, APlayerController* PC, APawn* Pawn)
{
	const FRotator CurrentRot = PC->GetControlRotation();
	const FRotator TargetRot(CenterSnapPitch, Pawn->GetActorRotation().Yaw, 0.0f);
	const FRotator NewRot = FMath::RInterpTo(CurrentRot, TargetRot, DeltaTime, CenterSnapInterpSpeed);
	PC->SetControlRotation(NewRot);

	const float YawDelta = FMath::Abs(FMath::FindDeltaAngleDegrees(NewRot.Yaw, TargetRot.Yaw));
	const float PitchDelta = FMath::Abs(FMath::FindDeltaAngleDegrees(NewRot.Pitch, TargetRot.Pitch));
	if (YawDelta < 1.0f && PitchDelta < 1.0f)
	{
		bCenterSnapActive = false;
		UpdateTickState();
	}
}

void UCameraDirectorComponent::NotifyMoveInputReleased()
{
	bIsBasisLatched = false;
	bNeedsSmoothCatchup = false;
}

void UCameraDirectorComponent::ComputeScreenBasis(const FRotator& CamRot, FVector& OutForward, FVector& OutRight) const
{
	// Derive Right from Camera Y first, then cross with World Up.
	// This stays completely gimbal-safe even if a puzzle camera points straight down (-90 pitch).
	const FRotationMatrix CamMatrix(CamRot);
	FVector Right = CamMatrix.GetUnitAxis(EAxis::Y);
	Right.Z = 0.f;

	if (!Right.Normalize())
	{
		Right = FVector::RightVector;
	}

	// In UE's left-handed Z-up space, Cross(Right, Up) = Forward
	const FVector Forward = FVector::CrossProduct(Right, FVector::UpVector).GetSafeNormal();

	OutForward = Forward;
	OutRight = Right;
}

FVector UCameraDirectorComponent::GetWorldMoveDirection(FVector2D MoveInput)
{
	if (MoveInput.SizeSquared() < 0.01f)
	{
		NotifyMoveInputReleased();
		return FVector::ZeroVector;
	}

	const APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->PlayerCameraManager)
	{
		return FVector::ZeroVector;
	}

	// --- Z-TARGET ORBIT BASIS (Ocarina-style circular strafing in Free 3P and Fixed Camera Zones) ---
	if (bUseTargetOrbitMovement && ActiveLockTarget.IsValid())
	{
		if (const APawn* Pawn = PC->GetPawn())
		{
			const FVector ToTarget = (ActiveLockTarget->GetLockWorldLocation() - Pawn->GetActorLocation()).
				GetSafeNormal2D();
			if (!ToTarget.IsNearlyZero())
			{
				ActiveForward = ToTarget;
				ActiveRight = FVector::CrossProduct(FVector::UpVector, ActiveForward).GetSafeNormal();
				LastMoveInputFrame = GFrameCounter;
				bHasValidBasis = true;
				bIsBasisLatched = false;
				bNeedsSmoothCatchup = false;

				const FVector WorldDir = (ActiveRight * MoveInput.X) + (ActiveForward * MoveInput.Y);
				return WorldDir.GetClampedToMaxSize(1.0f);
			}
		}
	}

	FVector LiveForward, LiveRight;
	ComputeScreenBasis(PC->PlayerCameraManager->GetCameraRotation(), LiveForward, LiveRight);

	// Treat a 2+ frame gap in input as a fresh press (works even if Completed wasn't bound)
	const bool bFreshPress = !bHasValidBasis || (GFrameCounter - LastMoveInputFrame) > 2;
	LastMoveInputFrame = GFrameCounter;
	bHasValidBasis = true;

	const FVector2D InputDir = MoveInput.GetSafeNormal();
	const bool bInLookAtZone = CurrentActiveZone.IsValid() && CurrentActiveZone->LookAt.bLookAtPlayer;

	if (bFreshPress)
	{
		ActiveForward = LiveForward;
		ActiveRight = LiveRight;
		LatchedStickDir = InputDir;
		bNeedsSmoothCatchup = false;
		bIsBasisLatched = (bInLookAtZone && bLatchBasisDuringLookAt);
	}
	else if (bIsBasisLatched)
	{
		const float CosThreshold = FMath::Cos(FMath::DegreesToRadians(StickBreakAngleDegrees));
		if (FVector2D::DotProduct(InputDir, LatchedStickDir) < CosThreshold)
		{
			// Player intentionally steered in a new direction: unlatch and blend smoothly to the live view
			bIsBasisLatched = false;
			bNeedsSmoothCatchup = true;
		}
	}
	else
	{
		LatchedStickDir = InputDir;

		if (bNeedsSmoothCatchup)
		{
			const float DeltaTime = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f;
			const float CurrentYaw = ActiveForward.Rotation().Yaw;
			const float TargetYaw = LiveForward.Rotation().Yaw;
			const float NewYaw = FMath::RInterpTo(
				FRotator(0.f, CurrentYaw, 0.f),
				FRotator(0.f, TargetYaw, 0.f),
				DeltaTime,
				BasisCatchupSpeed
			).Yaw;

			ActiveForward = FRotator(0.f, NewYaw, 0.f).Vector();
			ActiveRight = FVector::CrossProduct(FVector::UpVector, ActiveForward).GetSafeNormal();

			if (FMath::IsNearlyZero(FMath::FindDeltaAngleDegrees(NewYaw, TargetYaw), 0.5f))
			{
				bNeedsSmoothCatchup = false;
			}
		}
		else
		{
			ActiveForward = LiveForward;
			ActiveRight = LiveRight;
		}
	}

	// X = Right/Left, Y = Forward/Back (standard UE5 Enhanced Input IA_Move layout)
	const FVector WorldDir = (ActiveRight * MoveInput.X) + (ActiveForward * MoveInput.Y);
	return WorldDir.GetClampedToMaxSize(1.0f);
}