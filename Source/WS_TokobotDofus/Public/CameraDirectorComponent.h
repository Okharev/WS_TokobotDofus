// CameraDirectorComponent.h
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Camera/CameraModifier.h"
#include "CameraDirectorComponent.generated.h"

class ACameraZoneActor;
class ACameraActor;
class UCombatLockOnTargetComponent;
class USpringArmComponent;

/**
 * Lightweight additive FOV modifier managed by UCameraDirectorComponent.
 * Stacks cleanly on top of sprint/ability FOV changes without mutating UCameraComponent::FieldOfView directly.
 */
UCLASS(NotBlueprintable)
class WS_TOKOBOTDOFUS_API ULockOnCameraFOVModifier : public UCameraModifier
{
	GENERATED_BODY()

public:
	void SetTargetFOVOffset(float InTargetOffset, float InInterpSpeed = 5.5f)
	{
		TargetFOVOffset = InTargetOffset;
		InterpSpeed = FMath::Max(InInterpSpeed, 0.1f);
	}

	void SnapFOVOffsetToZero()
	{
		TargetFOVOffset = 0.0f;
		CurrentFOVOffset = 0.0f;
	}

	float GetCurrentFOVOffset() const { return CurrentFOVOffset; }

	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;

private:
	float TargetFOVOffset = 0.0f;
	float CurrentFOVOffset = 0.0f;
	float InterpSpeed = 5.5f;
};

UCLASS(ClassGroup=(Camera), meta=(BlueprintSpawnableComponent))
class WS_TOKOBOTDOFUS_API UCameraDirectorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCameraDirectorComponent();

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
	                           FActorComponentTickFunction* ThisTickFunction) override;

	// --- Retro Camera Zone Stack ---
	UFUNCTION(BlueprintCallable, Category = "Retro Camera")
	void PushZone(ACameraZoneActor* Zone);

	UFUNCTION(BlueprintCallable, Category = "Retro Camera")
	void PopZone(ACameraZoneActor* Zone);

	UFUNCTION(BlueprintCallable, Category = "Retro Camera")
	void ClearAllZones(float BlendOutTime = 0.5f);

	UFUNCTION(BlueprintPure, Category = "Retro Camera")
	bool IsInFixedCameraZone() const { return CurrentActiveZone.IsValid(); }

	// --- Void-Fall Recovery Camera Controls ---
	UFUNCTION(BlueprintCallable, Category = "Retro Camera|VoidRecovery")
	void BeginVoidFallCamera(bool bWatchFallingPlayer = true, float WatchRotationSpeed = 4.0f);

	UFUNCTION(BlueprintCallable, Category = "Retro Camera|VoidRecovery")
	void EndVoidFallCameraAndSnapToPlayer(const FRotator& DesiredRespawnControlRot);

	UFUNCTION(BlueprintCallable, Category = "Retro Camera|VoidRecovery")
	void RestoreSpringArmLagAfterTeleport();

	// --- Combat Z-Targeting & Center Snap ---
	UFUNCTION(BlueprintCallable, Category = "Retro Camera|LockOn")
	void SetCombatLockTarget(UCombatLockOnTargetComponent* NewTarget);

	UFUNCTION(BlueprintPure, Category = "Retro Camera|LockOn")
	UCombatLockOnTargetComponent* GetActiveCombatLockTarget() const { return ActiveLockTarget.Get(); }

	UFUNCTION(BlueprintCallable, Category = "Retro Camera|LockOn")
	void RequestCameraCenterSnap();

	UFUNCTION(BlueprintCallable, Category = "Retro Camera|LockOn")
	void NotifyManualLookInput();

	// --- Movement Basis ---
	UFUNCTION(BlueprintCallable, Category = "Retro Camera|Movement")
	FVector GetWorldMoveDirection(FVector2D MoveInput);

	UFUNCTION(BlueprintCallable, Category = "Retro Camera|Movement")
	void NotifyMoveInputReleased();

	// --- Retro Camera Movement Latching Tuning ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|Movement")
	bool bLatchBasisOnCameraSwitch = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|Movement")
	bool bLatchBasisDuringLookAt = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|Movement",
		meta = (ClampMin = "5.0", ClampMax = "180.0"))
	float StickBreakAngleDegrees = 35.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|Movement", meta = (ClampMin = "1.0"))
	float BasisCatchupSpeed = 8.0f;

	// --- Combat Z-Target Movement & Base Camera Framing ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn")
	bool bUseTargetOrbitMovement = true;

	/** Blend weight between Player (0.0) and Locked Enemy (1.0) for single-target focus pivot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn",
		meta = (ClampMin = "0.1", ClampMax = "0.85"))
	float LockCameraFocusWeight = 0.42f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn", meta = (ClampMin = "1.0"))
	float LockCameraRotInterpSpeed = 8.5f;

	/** Minimum extra SpringArm length added while Z-Targeting (scaled by target's FramingRadiusScale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn", meta = (Units = "cm"))
	float LockExtraArmLength = 110.0f;

	/** Subtle lateral/vertical SocketOffset added during lock-on (Y mirrors automatically with duel side). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn")
	FVector LockAdditionalSocketOffset = FVector(0.0f, 45.0f, 22.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn", meta = (ClampMin = "1.0"))
	float LockSpringArmInterpSpeed = 6.5f;

	/** Neutral downward pitch (degrees) during level-ground lock-on before elevation/close-range biases. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn",
		meta = (ClampMin = "-45.0", ClampMax = "0.0"))
	float BaseLockPitch = -14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn",
		meta = (ClampMin = "-60.0", ClampMax = "10.0"))
	float LockPitchMin = -30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn",
		meta = (ClampMin = "-45.0", ClampMax = "20.0"))
	float LockPitchMax = -10.0f;

	// --- Single-Target 3/4 Duel Framing ---
	/** Oblique yaw angle (degrees) at close melee distance so player and enemy sit side-by-side in view. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|DuelFraming",
		meta = (ClampMin = "0.0", ClampMax = "50.0"))
	float SingleTargetNearYawAngle = 28.0f;

	/** Oblique yaw angle (degrees) at long range so distant targets stay centered rather than drifting to screen edge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|DuelFraming",
		meta = (ClampMin = "0.0", ClampMax = "30.0"))
	float SingleTargetFarYawAngle = 10.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|DuelFraming",
		meta = (ClampMin = "100.0", Units = "cm"))
	float DuelAngleNearDistance = 250.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|DuelFraming",
		meta = (ClampMin = "400.0", Units = "cm"))
	float DuelAngleFarDistance = 1200.0f;

	/** Caps how far a distant primary target can pull the world-space boom pivot away from the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|DuelFraming",
		meta = (ClampMin = "200.0", Units = "cm"))
	float MaxPrimaryFramingDistance = 850.0f;

	// --- Multi-Target Group Framing (Bounded Pullback) ---
	/** Radius around the player used to detect additional nearby enemies for group framing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget",
		meta = (ClampMin = "200.0", Units = "cm"))
	float MultiTargetSearchRadius = 950.0f;

	/** Fraction of MultiTargetSearchRadius where secondary targets reach full weight (smooth falloff beyond this). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget",
		meta = (ClampMin = "0.1", ClampMax = "0.95"))
	float MultiTargetInnerRadiusRatio = 0.55f;

	/** Maximum number of closest secondary enemies factored into group framing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget",
		meta = (ClampMin = "0", ClampMax = "6"))
	int32 MaxSecondaryFramingTargets = 3;

	/** How often (seconds) UCombatLockOnSubsystem is queried to refresh the closest secondary target list. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget",
		meta = (ClampMin = "0.05", Units = "s"))
	float SecondaryScanInterval = 0.15f;

	/** Maximum yaw swing (degrees) off the Player->Primary axis to bring flanking/nearby enemies into view. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget",
		meta = (ClampMin = "10.0", ClampMax = "65.0"))
	float MaxMultiTargetYawAngle = 48.0f;

	/** Extra downward pitch (degrees) added during multi-target fights to improve spatial readability without huge zoom-out. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget",
		meta = (ClampMin = "0.0", ClampMax = "20.0"))
	float MultiTargetExtraPitchDown = 6.0f;

	/** Relative centroid weights when framing multiple targets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget", meta = (ClampMin = "0.1"))
	float MultiPlayerFocusWeight = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget", meta = (ClampMin = "0.1"))
	float MultiPrimaryFocusWeight = 1.15f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|MultiTarget", meta = (ClampMin = "0.0"))
	float MultiSecondaryFocusWeight = 0.65f;

	// --- Frustum Fit & Pullback Bounds ---
	/** Maximum extra arm length above BaseTargetArmLength (scaled gently by boss FramingRadiusScale). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "50.0", Units = "cm"))
	float MaxLockExtraArmLength = 340.0f;

	/** Hard ceiling on SpringArm TargetArmLength during combat so camera never zooms out too far. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "300.0", Units = "cm"))
	float AbsoluteMaxLockArmLength = 880.0f;

	/** Max horizontal world-space pivot shift (SpringArm TargetOffset) away from the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "0.0", Units = "cm"))
	float MaxFramingTargetOffset = 200.0f;

	/** Max vertical world-space pivot shift (prevents flying targets pulling the boom into ceilings). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "0.0", Units = "cm"))
	float MaxFramingTargetOffsetZ = 80.0f;

	/** Portion of the screen half-width/height targeted by frustum fit (0.78 = keeps subjects inside inner 78% of view). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "0.45", ClampMax = "0.95"))
	float FramingScreenMargin = 0.78f;

	/** Minimum clearance kept in front of the camera for framed actors. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "120.0", Units = "cm"))
	float MinCameraToSubjectDistance = 240.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "20.0", Units = "cm"))
	float PlayerFramingRadius = 65.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Bounds",
		meta = (ClampMin = "20.0", Units = "cm"))
	float EnemyFramingRadius = 75.0f;

	// --- Automatic Indoor Spatial Negotiation (Zero Placed Actors) ---
	/** Temporarily raises SpringArm ProbeSize during lock-on so near-clip frustum corners cannot slice through walls. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor")
	bool bEnforceSafeLockOnProbeSize = true;

	/** Minimum SpringArm ProbeSize enforced during lock-on (~18-22cm covers 90 deg FOV + 10cm near clip). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (EditCondition = "bEnforceSafeLockOnProbeSize", ClampMin = "12.0", ClampMax = "36.0", Units = "cm"))
	float MinLockOnProbeSize = 20.0f;

	/** Interval (seconds) between proactive 3-ray side/corridor and upward ceiling sweeps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.04", ClampMax = "0.5", Units = "s"))
	float IndoorSpatialProbeInterval = 0.10f;

	/** Minimum TargetArmLength target during tight indoor compression (SpringArm collision still handles closer walls). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "80.0", Units = "cm"))
	float MinIndoorArmLength = 180.0f;

	/** Extra buffer kept shy of wall hits so TargetArmLength stops smoothly before grinding the wall. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.0", ClampMax = "60.0", Units = "cm"))
	float IndoorWallClearanceBuffer = 16.0f;

	/** Fast arm pull-in speed when a wall enters behind the camera (prevents wall clipping). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "4.0"))
	float IndoorArmPullInSpeed = 16.0f;

	/** Gentle arm recovery speed when clearing a pillar/doorframe (eliminates camera yo-yoing). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "1.0"))
	float IndoorArmRecoverSpeed = 3.0f;

	/** Clearance ratio [0..1] below which the camera looks to flip to the opposite 3/4 side. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.2", ClampMax = "0.9"))
	float SideFlipTriggerClearance = 0.60f;

	/** Opposite side must have at least this much more clearance ratio before flipping (prevents ping-pong). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.05", ClampMax = "0.6"))
	float SideFlipHysteresis = 0.25f;

	/** Minimum seconds between automatic duel-side flips. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.1", Units = "s"))
	float SideFlipCooldown = 0.65f;

	/** Interpolation speed for smoothly gliding from one 3/4 side to the other. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "1.0"))
	float DuelSideFlipInterpSpeed = 4.0f;

	/** Clearance ratio below which narrow corridors pull the oblique 3/4 yaw toward centerline. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.2", ClampMax = "0.95"))
	float CorridorNarrowThreshold = 0.72f;

	/** Upward sweep distance from SpringArm origin used to detect indoor ceilings automatically. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "150.0", Units = "cm"))
	float CeilingProbeHeight = 480.0f;

	/** Vertical margin kept below detected ceilings when flattening camera pitch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "15.0", Units = "cm"))
	float CeilingClearanceMargin = 50.0f;

	/** Shallowest pitch (degrees) allowed when a very low ceiling/tunnel forces the boom flat. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "-20.0", ClampMax = "0.0"))
	float IndoorCeilingFlatPitchMax = -5.0f;

	/** Max additive FOV (degrees) smoothly applied when walls prevent desired arm pullback. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.0", ClampMax = "25.0"))
	float MaxIndoorFOVCompensation = 12.0f;

	/** Minimum scale factor applied to TargetOffset when completely confined indoors (0.25 keeps slight focus lead). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Indoor",
		meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float MinIndoorTargetOffsetScale = 0.25f;

	// --- Center Snap ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn",
		meta = (ClampMin = "-45.0", ClampMax = "10.0"))
	float CenterSnapPitch = -14.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn", meta = (ClampMin = "1.0"))
	float CenterSnapInterpSpeed = 12.0f;

	// --- Debug ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Retro Camera|LockOn|Debug")
	bool bDebugDrawLockFraming = false;

private:
	void EvaluateStack(const ACameraZoneActor* ExitingZone = nullptr);
	ACameraZoneActor* GetTopPriorityZone();
	void ComputeScreenBasis(const FRotator& CamRot, FVector& OutForward, FVector& OutRight) const;

	bool EnsureSpringArmCached(APawn* Pawn);
	ULockOnCameraFOVModifier* EnsureFOVModifier(APlayerController* PC);
	void ResetIndoorAdaptation(bool bImmediate = false);
	void BuildIndoorProbeQueryParams(const APawn* Pawn, const UCombatLockOnTargetComponent* PrimaryTarget,
	                                 FCollisionQueryParams& OutParams) const;
	void UpdateIndoorSpatialProbe(const APawn* Pawn, const UCombatLockOnTargetComponent* PrimaryTarget,
	                              float PrimaryYaw, float SingleDuelMag);

	void InitializeDuelSide(const UCombatLockOnTargetComponent* NewTarget);
	void RefreshNearbyFramingTargets(const APawn* Pawn, const UCombatLockOnTargetComponent* PrimaryTarget);
	void UpdateFreeCameraLockOn(float DeltaTime, APlayerController* PC, APawn* Pawn);
	void UpdateCameraCenterSnap(float DeltaTime, APlayerController* PC, APawn* Pawn);
	void RestoreSpringArmToBase(float DeltaTime, APawn* Pawn);
	void UpdateTickState();

	UPROPERTY()
	TArray<TWeakObjectPtr<ACameraZoneActor>> ZoneStack;

	UPROPERTY()
	TWeakObjectPtr<ACameraZoneActor> CurrentActiveZone;

	void UpdateVoidWatchCamera(float DeltaTime, APawn* Pawn);

	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> VoidWatchCameraActor;

	TWeakObjectPtr<ULockOnCameraFOVModifier> CachedFOVModifier;

	bool bZoneStackLocked = false;
	bool bVoidWatchActive = false;
	bool bVoidWatchFollowFallingPawn = true;
	float VoidWatchRotSpeed = 4.0f;

	// Cached SpringArm lag flags for 1-frame teleport lag flush
	bool bSpringArmLagFlushing = false;
	bool bSavedEnableCameraLag = false;
	bool bSavedEnableCameraRotationLag = false;

	// Movement latching state
	FVector ActiveForward = FVector::ForwardVector;
	FVector ActiveRight = FVector::RightVector;
	FVector2D LatchedStickDir = FVector2D::ZeroVector;
	uint64 LastMoveInputFrame = 0;
	bool bHasValidBasis = false;
	bool bIsBasisLatched = false;
	bool bNeedsSmoothCatchup = false;

	// Combat Z-Targeting & SpringArm framing state
	TWeakObjectPtr<UCombatLockOnTargetComponent> ActiveLockTarget;
	TArray<TWeakObjectPtr<UCombatLockOnTargetComponent>> CachedSecondaryTargets;
	float SecondaryScanTimeRemaining = 0.0f;

	// Automatic indoor spatial negotiation state
	float DuelSideSign = -1.0f;           // Target side: -1 = camera right / player left; +1 = camera left / player right
	float SmoothedDuelSideSign = -1.0f;   // Continuously interpolated side sign to prevent snap-flips
	double LastSideFlipTime = -10.0;
	float IndoorSpatialProbeTimeRemaining = 0.0f;
	float LastUnconstrainedArmLength = 500.0f;
	float TargetCorridorCenterAlpha = 0.0f;
	float SmoothedCorridorCenterAlpha = 0.0f;
	float TargetCeilingPitchLimit = -30.0f;
	float SmoothedCeilingPitchLimit = -30.0f;
	float SmoothedSpaceAlpha = 1.0f;

	TWeakObjectPtr<APawn> CachedSpringArmPawn;
	TWeakObjectPtr<USpringArmComponent> CachedSpringArm;
	float BaseTargetArmLength = 400.0f;
	float BaseProbeSize = 12.0f;
	FVector BaseSocketOffset = FVector::ZeroVector;
	FVector BaseTargetOffset = FVector::ZeroVector;
	bool bHasCachedSpringArmBase = false;
	bool bSpringArmNeedsRestore = false;
	bool bCenterSnapActive = false;
};