// Source/WS_TokobotDofus/Public/Animation/LocomotionAnimSet.h
#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "LocomotionAnimSet.generated.h"

class UAnimSequence;

// Add above UCLASS() in Source/WS_TokobotDofus/Public/Animation/LocomotionAnimSet.h

USTRUCT(BlueprintType)
struct FProceduralDynamicsSettings
{
	GENERATED_BODY()

	// --- Spine Acceleration & Turn Lean ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean")
	bool bEnableSpineLean = true;

	/** Degrees of forward/back torso pitch per 1000 cm/s^2 of local acceleration. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean", meta = (ClampMin = "0.0", ClampMax = "25.0"))
	float AccelPitchGain = 6.5f;

	/** Degrees of sideways torso roll per 1000 cm/s^2 of local lateral acceleration (strafe reversals). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean", meta = (ClampMin = "0.0", ClampMax = "25.0"))
	float StrafeRollGain = 7.5f;

	/** Degrees of sideways banking while curving/turning at run speed (unlocked). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean", meta = (ClampMin = "0.0", ClampMax = "30.0"))
	float TurnBankGain = 11.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean", meta = (ClampMin = "0.0", ClampMax = "25.0"))
	float MaxLeanPitchDegrees = 10.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean", meta = (ClampMin = "0.0", ClampMax = "25.0"))
	float MaxLeanRollDegrees = 13.0f;

	/** Second-order spring frequency (Hz) for spine lean responsiveness. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean|Spring", meta = (ClampMin = "0.5", ClampMax = "12.0"))
	float LeanSpringFreqHz = 3.6f;

	/** Spring damping ratio (<1.0 gives slight physical follow-through; 1.0 = no overshoot). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean|Spring", meta = (ClampMin = "0.2", ClampMax = "2.0"))
	float LeanSpringDamping = 0.72f;

	// --- Impulse-Driven Landing Compression ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing")
	bool bEnableLandingCompression = true;

	/** Downward impact speed (cm/s) that triggers maximum landing compression. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing", meta = (ClampMin = "200.0", Units = "cm/s"))
	float LandingFullImpactSpeed = 900.0f;

	/** Downward spring impulse applied to pelvis on full impact (cm/s). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing", meta = (ClampMin = "0.0"))
	float LandingPelvisImpulse = 135.0f;

	/** Maximum downward pelvis dip (cm). Keep around 8-10 without Foot IK, or 14-18 with Foot IK. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing", meta = (ClampMin = "0.0", ClampMax = "25.0", Units = "cm"))
	float MaxLandingDipCm = 9.0f;

	/** Forward torso pitch degrees added per cm of downward pelvis dip. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing", meta = (ClampMin = "0.0", ClampMax = "3.0"))
	float LandingPitchPerCm = 1.15f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing|Spring", meta = (ClampMin = "1.0", ClampMax = "12.0"))
	float LandingSpringFreqHz = 4.2f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing|Spring", meta = (ClampMin = "0.25", ClampMax = "1.5"))
	float LandingSpringDamping = 0.62f;

	// --- Lock-On Target LookAt ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LookAt")
	bool bEnableLockOnLookAt = true;

	/** Approximate head height above Actor root used to compute vertical LookAt pitch. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LookAt", meta = (Units = "cm"))
	float HeadHeightOffset = 155.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LookAt", meta = (ClampMin = "0.0", ClampMax = "85.0"))
	float MaxLookAtYawDegrees = 60.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LookAt", meta = (ClampMin = "0.0", ClampMax = "50.0"))
	float MaxLookAtPitchDegrees = 32.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LookAt|Spring", meta = (ClampMin = "1.0", ClampMax = "15.0"))
	float LookAtSpringFreqHz = 5.5f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "LookAt|Spring", meta = (ClampMin = "0.5", ClampMax = "2.0"))
	float LookAtSpringDamping = 0.95f;
	
	/** Brief downward pelvis lag on takeoff so feet visually push off the ground before springing upward. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing", meta = (ClampMin = "0.0"))
	float TakeoffPelvisImpulse = 65.0f;

	/** Upward pelvis stretch ceiling (cm) during jump launch rebound. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Landing", meta = (ClampMin = "0.0", ClampMax = "12.0", Units = "cm"))
	float MaxTakeoffStretchCm = 4.5f;

	/** Subtle torso pitch while airborne (chest opens slightly on rise, tucks slightly forward on fall). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Lean", meta = (ClampMin = "0.0", ClampMax = "20.0"))
	float AirSpinePitchDegrees = 9.0f;
};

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
	
	// --- Platformer Two-Phase Jump ---
	/** Fast blend-in duration on jump launch (0.05-0.08s keeps platformer jumps crisp). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Jump", meta = (ClampMin = "0.02", ClampMax = "0.25", Units = "s"))
	float JumpBlendInTime = 0.06f;

	/** Normalized clip position [0..1] where feet actually leave the ground (skips Mixamo's ground crouch). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Jump", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JumpTakeoffStartFraction = 0.25f;

	/** Normalized clip position [0..1] of the peak mid-air apex pose. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Jump", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JumpApexFraction = 0.50f;

	/** Normalized clip position [0..1] of the full fall pose (set BEFORE Mixamo's baked landing frames). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Jump", meta = (ClampMin = "0.0", ClampMax = "1.0"))
	float JumpFallEndFraction = 0.70f;

	/** Real-time playback speed during takeoff (JumpTakeoffStartFraction -> JumpApexFraction). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Jump", meta = (ClampMin = "0.5", ClampMax = "3.0"))
	float JumpTakeoffPlayRate = 1.25f;

	/** Downward Velocity.Z (cm/s) that maps to full JumpFallEndFraction. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Jump", meta = (ClampMax = "-100.0", Units = "cm/s"))
	float JumpFallRefVelocityZ = -1000.0f;

	/** How smoothly the fall pose tracks downward Velocity.Z after apex. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|Jump", meta = (ClampMin = "2.0", ClampMax = "30.0"))
	float JumpTimeInterpSpeed = 14.0f;
	
	// --- Procedural Dynamics (Lean, Landing Compression, Lock-On LookAt) ---
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Tuning|ProceduralDynamics")
	FProceduralDynamicsSettings ProceduralDynamics;
	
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