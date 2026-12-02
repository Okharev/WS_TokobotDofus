// Source/WS_TokobotDofus/Public/Animation/PlayerLocomotionAnimInstance.h
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "PlayerLocomotionAnimInstance.generated.h"

class ACharacter;
class UCharacterMovementComponent;
class UCombatLockOnComponent;
class ULocomotionAnimSet;

USTRUCT(BlueprintType)
struct FLocomotionRuntimeSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FVector WorldVelocity = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FVector WorldAcceleration = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FRotator ActorRotation = FRotator::ZeroRotator;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FVector2D LocalVelocity2D = FVector2D::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float GroundSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	float YawVelocity = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsMoving = false;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bHasAcceleration = false;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsFalling = false;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	bool bIsLockedOn = false;
	
	// Add inside FLocomotionRuntimeSnapshot in PlayerLocomotionAnimInstance.h:
	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FVector ActorLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FRotator MeshRelativeRotation = FRotator(0.0f, -90.0f, 0.0f);

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion|Combat")
	FVector LockedTargetLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion|Combat")
	bool bHasLockedTarget = false;
};

UCLASS()
class WS_TOKOBOTDOFUS_API UPlayerLocomotionAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeBeginPlay() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "Locomotion")
	void SetLocomotionAnimSet(ULocomotionAnimSet* NewAnimSet) { LocomotionAnimSet = NewAnimSet; }

	UFUNCTION(BlueprintPure, Category = "Locomotion")
	ULocomotionAnimSet* GetLocomotionAnimSet() const { return LocomotionAnimSet; }

	void CaptureSnapshotForNode(FLocomotionRuntimeSnapshot& OutSnapshot, const ULocomotionAnimSet*& OutAnimSet) const;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Locomotion")
	TObjectPtr<ULocomotionAnimSet> LocomotionAnimSet = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Locomotion")
	FLocomotionRuntimeSnapshot Snapshot;

	UPROPERTY(Transient)
	TObjectPtr<ACharacter> CachedCharacter = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCharacterMovementComponent> CachedMovement = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UCombatLockOnComponent> CachedLockOn = nullptr;

private:
	void ResolveCachedComponents();

	mutable float PreviousActorYaw = 0.0f;
	mutable bool bHasPreviousYaw = false;
	mutable double LastCaptureWorldTime = -1.0;
	mutable float CachedYawVelocity = 0.0f;
};