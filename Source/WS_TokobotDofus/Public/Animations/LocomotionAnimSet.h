// Source/WS_TokobotDofus/Public/Animation/LocomotionAnimSet.h
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "LocomotionAnimSet.generated.h"

class UAnimSequence;

/**
 * Data-driven container for a 12-clip Mixamo in-place locomotion pack.
 * Create a DataAsset from this class (e.g., DA_PlayerLocomotion) and assign it
 * on ABP_PlayerShell or swap it at runtime via SetLocomotionAnimSet().
 */
UCLASS(BlueprintType)
class WS_TOKOBOTDOFUS_API ULocomotionAnimSet : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// --- Base ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Base")
	TObjectPtr<UAnimSequence> Idle = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Base")
	TObjectPtr<UAnimSequence> Jump = nullptr;

	// --- Forward / Backward (Backward is auto-reversed in C++ from these two clips) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Forward")
	TObjectPtr<UAnimSequence> WalkForward = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Forward")
	TObjectPtr<UAnimSequence> RunForward = nullptr;

	// --- Lock-On Lateral Strafes ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Strafe")
	TObjectPtr<UAnimSequence> StrafeLeftWalk = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Strafe")
	TObjectPtr<UAnimSequence> StrafeLeftRun = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Strafe")
	TObjectPtr<UAnimSequence> StrafeRightWalk = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|Strafe")
	TObjectPtr<UAnimSequence> StrafeRightRun = nullptr;

	// --- Stationary Turn-In-Place (Triggered while locked on & rotating in place) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|TurnInPlace")
	TObjectPtr<UAnimSequence> TurnLeft = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|TurnInPlace")
	TObjectPtr<UAnimSequence> TurnLeft90 = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|TurnInPlace")
	TObjectPtr<UAnimSequence> TurnRight = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Clips|TurnInPlace")
	TObjectPtr<UAnimSequence> TurnRight90 = nullptr;

	// --- Speed & Blend Tuning ---
	/** Character ground speed (cm/s) that matches your Walk clip at 1.0x play rate. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Speed", meta = (ClampMin = "50.0", Units = "cm/s"))
	float WalkRefSpeed = 250.0f;

	/** Character ground speed (cm/s) that matches your Run clip at 1.0x play rate. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Speed", meta = (ClampMin = "100.0", Units = "cm/s"))
	float RunRefSpeed = 600.0f;

	/** Minimum play rate clamp for locomotion stride cycles. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Speed", meta = (ClampMin = "0.25", ClampMax = "1.0"))
	float MinStridePlayRate = 0.6f;

	/** Maximum play rate clamp for locomotion stride cycles. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Speed", meta = (ClampMin = "1.0", ClampMax = "3.0"))
	float MaxStridePlayRate = 1.65f;

	/** Crossfade duration (seconds) between locomotion states (Idle, FreeMove, LockOnStrafe, Turn, Jump). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Blends", meta = (ClampMin = "0.02", ClampMax = "0.5", Units = "s"))
	float StateBlendTime = 0.15f;

	/**
	 * Strips horizontal (X/Y) translation from Bone 0 while preserving Z bob and rotation.
	 * Turn ON if Mixamo clips walk forward off the origin and snap back on loop.
	 */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|RootFix")
	bool bLockRootHorizontalTranslation = false;
	
	/** Faster blend duration used when entering Jump or interrupting TurnInPlace with movement. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Blends", meta = (ClampMin = "0.02", ClampMax = "0.3", Units = "s"))
	float FastBlendTime = 0.08f;

	/** Crossfade duration (seconds) when switching strafe directions (e.g., Left <-> Right or Fwd <-> Back). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Blends", meta = (ClampMin = "0.02", ClampMax = "0.5", Units = "s"))
	float StrafeDirectionBlendTime = 0.18f;
	
	// --- Turn-In-Place Tuning ---
	/** Angular speed (deg/s) required to enter TurnInPlace while locked on and standing still. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|TurnInPlace", meta = (ClampMin = "10.0"))
	float TurnEnterYawSpeed = 45.0f;

	/** Angular speed (deg/s) below which TurnInPlace returns to Idle (hysteresis prevents flicker). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|TurnInPlace", meta = (ClampMin = "5.0"))
	float TurnExitYawSpeed = 20.0f;

	/** Angular speed (deg/s) above which Turn90 clips are selected instead of standard Turn clips. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|TurnInPlace", meta = (ClampMin = "60.0"))
	float Turn90YawSpeed = 160.0f;

	/** Angular speed (deg/s) that corresponds to 1.0x turn clip play rate. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|TurnInPlace", meta = (ClampMin = "30.0"))
	float TurnRefYawSpeed = 140.0f;

	// --- Mixamo Phase Sync Offsets [0.0 .. 1.0) ---
	/** Nudge to 0.5 if Left Strafe starts on the opposite foot from WalkForward. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|PhaseSync", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StrafeLeftPhaseOffset = 0.0f;

	/** Nudge to 0.5 if Right Strafe starts on the opposite foot from WalkForward. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|PhaseSync", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float StrafeRightPhaseOffset = 0.0f;

	/** Nudge to 0.5 if reversed Walk/Run backpedal starts on the opposite foot from Strafes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|PhaseSync", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float BackwardPhaseOffset = 0.0f;
};