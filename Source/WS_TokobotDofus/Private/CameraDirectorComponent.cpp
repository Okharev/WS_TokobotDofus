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
#include "DrawDebugHelpers.h"
#include "Engine/World.h"

UCameraDirectorComponent::UCameraDirectorComponent()
{
	// Tick stays disabled during normal exploration and only runs during lock-on, center-snap, or arm restore.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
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

	// Cancel lock-on, center snap, and movement basis latch immediately
	SetCombatLockTarget(nullptr);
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

	PC->SetControlRotation(DesiredRespawnControlRot);

	if (EnsureSpringArmCached(Pawn))
	{
		CachedSpringArm->TargetArmLength = BaseTargetArmLength;
		CachedSpringArm->SocketOffset = BaseSocketOffset;
		CachedSpringArm->TargetOffset = BaseTargetOffset;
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

	if (IsValid(NewTarget))
	{
		InitializeDuelSide(NewTarget);
		bCenterSnapActive = false;
		bSpringArmNeedsRestore = false;
		bIsBasisLatched = false;
		bNeedsSmoothCatchup = false;
	}
	else if (bWasLocked)
	{
		bSpringArmNeedsRestore = true;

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

	const int32 KeepCount = FMath::Min(Candidates.Num(), MaxSecondaryFramingTargets);
	CachedSecondaryTargets.Reserve(KeepCount);
	for (int32 Idx = 0; Idx < KeepCount; ++Idx)
	{
		CachedSecondaryTargets.Add(Candidates[Idx].Target);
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

	// 1. Periodically refresh closest secondary targets from the world subsystem (zero per-frame scan)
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

	// 2. Compute smooth proximity weights for active secondary targets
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

	// 3. Solve Yaw: Single-Target 3/4 Duel Angle blended smoothly into Multi-Target Cluster Angle
	const float DuelDistAlpha = FMath::Clamp(
		(PrimaryDist - DuelAngleNearDistance) / FMath::Max(DuelAngleFarDistance - DuelAngleNearDistance, 1.0f),
		0.0f,
		1.0f);
	const float SingleDuelMag = FMath::Lerp(SingleTargetNearYawAngle, SingleTargetFarYawAngle, DuelDistAlpha);
	const float SingleYawOffset = SingleDuelMag * DuelSideSign;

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

	const float FinalYawOffset = FMath::Lerp(SingleYawOffset, MultiYawOffset, MultiTargetBlend);
	const float DesiredYaw = FRotator::NormalizeAxis(PrimaryYaw + FinalYawOffset);

	// 4. Solve Focus Point & World-Space Boom Pivot (TargetOffset)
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
		const FVector2D OffsetXY = FVector2D(DesiredTargetOffset.X, DesiredTargetOffset.Y)
			.GetClampedToMaxSize(MaxFramingTargetOffset);
		DesiredTargetOffset = FVector(
			OffsetXY.X,
			OffsetXY.Y,
			FMath::Clamp(DesiredTargetOffset.Z, -MaxFramingTargetOffsetZ, MaxFramingTargetOffsetZ));
	}

	// Prevent shifting the SpringArm pivot into walls/pillars
	const bool bHasSpringArm = EnsureSpringArmCached(Pawn);
	if (DesiredTargetOffset.SizeSquared() > 4.0f)
	{
		if (UWorld* World = GetWorld())
		{
			FHitResult PivotHit;
			FCollisionQueryParams PivotParams(SCENE_QUERY_STAT(LockOnPivotSafety), false, Pawn);
			PivotParams.AddIgnoredActor(Pawn);
			if (AActor* TargetOwner = TargetComp->GetOwner())
			{
				PivotParams.AddIgnoredActor(TargetOwner);
			}

			const ECollisionChannel ProbeChan = bHasSpringArm
				                                    ? CachedSpringArm->ProbeChannel.GetValue()
				                                    : ECC_Camera;
			if (World->LineTraceSingleByChannel(PivotHit, PlayerLoc, PlayerLoc + DesiredTargetOffset, ProbeChan,
			                                    PivotParams))
			{
				const float SafeDist = FMath::Max(0.0f, PivotHit.Distance - 25.0f);
				DesiredTargetOffset = DesiredTargetOffset.GetSafeNormal() * SafeDist;
			}
		}
	}

	// 5. Solve Pitch (slightly more top-down in close duels and multi-target brawls)
	const FVector CamLoc = PC->PlayerCameraManager
		                       ? PC->PlayerCameraManager->GetCameraLocation()
		                       : PlayerLoc;
	const FVector CamToFocus = (FocusPoint - CamLoc).GetSafeNormal();
	float DesiredPitch = CamToFocus.IsNearlyZero() ? LockPitchMax : CamToFocus.Rotation().Pitch;

	const float CloseAlpha = 1.0f - FMath::Clamp(PrimaryDist / 700.0f, 0.0f, 1.0f);
	DesiredPitch -= (CloseAlpha * 6.0f);
	DesiredPitch -= (MultiTargetBlend * MultiTargetExtraPitchDown);
	DesiredPitch = FMath::Clamp(DesiredPitch, LockPitchMin, LockPitchMax);

	const FRotator DesiredControlRot(DesiredPitch, DesiredYaw, 0.0f);
	const FRotator NewControlRot = FMath::RInterpTo(
		CurrentControlRot,
		DesiredControlRot,
		DeltaTime,
		LockCameraRotInterpSpeed);
	PC->SetControlRotation(NewControlRot);

	// 6. Solve FOV-Driven Bounded Arm Length, TargetOffset & SocketOffset
	if (bHasSpringArm)
	{
		const float RadiusScale = TargetComp->GetFramingRadiusScale();
		const float MinLockArm = BaseTargetArmLength + (LockExtraArmLength * RadiusScale);
		const float MaxLockArm = FMath::Min(
			BaseTargetArmLength + (MaxLockExtraArmLength * FMath::Max(1.0f, RadiusScale)),
			AbsoluteMaxLockArmLength);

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

		const float DesiredArmLength = FMath::Clamp(RequiredArm, MinLockArm, MaxLockArm);

		// Final guard: keep boom pivot within 42% of arm length so the player can never fall behind the camera
		const float MaxSafePivotOffset = DesiredArmLength * 0.42f;
		if (DesiredTargetOffset.SizeSquared() > FMath::Square(MaxSafePivotOffset))
		{
			DesiredTargetOffset = DesiredTargetOffset.GetSafeNormal() * MaxSafePivotOffset;
		}

		// Mirror lateral shoulder offset with DuelSideSign and soften it during centered multi-target framing
		FVector EffectiveAdditionalSocket = LockAdditionalSocketOffset;
		EffectiveAdditionalSocket.Y *= (-DuelSideSign) * (1.0f - (MultiTargetBlend * 0.7f));
		const FVector DesiredSocketOffset = BaseSocketOffset + EffectiveAdditionalSocket;
		const FVector FinalTargetOffset = BaseTargetOffset + DesiredTargetOffset;

		CachedSpringArm->TargetArmLength = FMath::FInterpTo(
			CachedSpringArm->TargetArmLength,
			DesiredArmLength,
			DeltaTime,
			LockSpringArmInterpSpeed);

		CachedSpringArm->TargetOffset = FMath::VInterpTo(
			CachedSpringArm->TargetOffset,
			FinalTargetOffset,
			DeltaTime,
			LockSpringArmInterpSpeed);

		CachedSpringArm->SocketOffset = FMath::VInterpTo(
			CachedSpringArm->SocketOffset,
			DesiredSocketOffset,
			DeltaTime,
			LockSpringArmInterpSpeed);

		if (bDebugDrawLockFraming)
		{
			if (UWorld* World = GetWorld())
			{
				DrawDebugSphere(World, PlayerLoc + DesiredTargetOffset, 18.0f, 10, FColor::Cyan, false, -1.0f, 0, 2.0f);
				DrawDebugCircle(World, Pawn->GetActorLocation(), MultiTargetSearchRadius, 32, FColor::Yellow, false,
				                -1.0f, 0, 1.5f, FVector(1, 0, 0), FVector(0, 1, 0), false);
				for (const FActiveSecondary& Sec : ActiveSecondaries)
				{
					DrawDebugLine(World, PlayerLoc + DesiredTargetOffset, Sec.Location, FColor::Green, false, -1.0f, 0,
					              1.5f);
				}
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
