// PlayerLocomotionAnimInstance.h
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "PlayerLocomotionAnimInstance.generated.h"

class ACharacter;
class UCharacterMovementComponent;
class UCombatLockOnComponent;

UCLASS()
class WS_TOKOBOTDOFUS_API UPlayerLocomotionAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

protected:
	// --- Cached References (Game Thread Only) ---
	UPROPERTY(Transient)
	TObjectPtr<ACharacter> CachedCharacter;

	UPROPERTY(Transient)
	TObjectPtr<UCharacterMovementComponent> CachedMovement;

	UPROPERTY(Transient)
	TObjectPtr<UCombatLockOnComponent> CachedLockOn;

	// --- Game-Thread Snapshots ---
	FVector WorldVelocity = FVector::ZeroVector;
	FVector WorldAcceleration = FVector::ZeroVector;
	FRotator ActorRotation = FRotator::ZeroRotator;
	FRotator PreviousActorRotation = FRotator::ZeroRotator;
	bool bHasPreviousRotation = false;

	// --- AnimGraph Read-Only State (Thread-Safe) ---
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float GroundSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float MaxWalkSpeed = 600.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsMoving = false;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bHasAcceleration = false;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsFalling = false;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion|Combat")
	bool bIsLockedOn = false;

	/** Polar strafe angle [-180, 180], latched while stopping so legs do not snap to 0. */
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion|Combat")
	float StrafeAngle = 0.0f;

	/** Cartesian local velocity (X = Forward/Back, Y = Right/Left) for seam-free 2D BlendSpaces. */
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion|Combat")
	FVector2D LocalVelocity2D = FVector2D::ZeroVector;

	/** Actor yaw turn rate in deg/sec (for lightweight Turn-in-Place). */
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion|TurnInPlace")
	float YawVelocity = 0.0f;

	/** Mesh yaw counter-offset in degrees (for Rotate Root Bone Turn-in-Place). */
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion|TurnInPlace")
	float RootYawOffset = 0.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion|TurnInPlace")
	float TurnInPlaceThreshold = 65.0f;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion|TurnInPlace")
	float RootYawDecaySpeed = 10.0f;
};