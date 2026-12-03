// BoarAnimInstance.h
#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "BoarEnemyTypes.h"
#include "BoarAnimInstance.generated.h"

class ABoarEnemyCharacter;

/**
 * Thread-safe AnimInstance base for ABP_BoarEnemy.
 * Copies FBoarAnimState on the Game Thread (NativeUpdateAnimation) and computes
 * flat Fast-Path transition variables on Worker Threads (NativeThreadSafeUpdateAnimation).
 */
UCLASS(Abstract, Blueprintable)
class WS_TOKOBOTDOFUS_API UBoarAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

protected:
	/** Full snapshot copied from ABoarEnemyCharacter on the Game Thread. */
	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation")
	FBoarAnimState CachedAnimState;

	// --- Flat Fast-Path Variables (Bind directly in AnimGraph / Transition Rules) ---

	/** Horizontal speed in cm/s (drive BS_BoarLocomotion axis). */
	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Locomotion")
	float GroundSpeed = 0.f;

	/** Speed ratio relative to PatrolSpeed (1.0 during Patrol, ~1.5 during ReturnToZone). */
	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Locomotion")
	float WalkPlayRate = 1.f;

	/** True when moving above idle threshold (use if not using a BlendSpace). */
	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Locomotion")
	bool bShouldMove = false;

	/** 0..1 progress through ChargeUpDuration (optional explicit time or material ramp). */
	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	float ChargeUpAlpha = 0.f;

	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	bool bIsChargingUp = false;

	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	bool bIsRushing = false;

	/** Unified stun flag (true for either post-clash vulnerable stun OR armored stun). */
	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	bool bIsStunned = false;

	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	bool bIsStunnedVulnerable = false;

	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	bool bIsArmoredStunned = false;

	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	bool bIsDead = false;

	UPROPERTY(BlueprintReadOnly, Category = "Boar|Animation|Combat")
	EBoarAIState CurrentAIState = EBoarAIState::Idle;

	/** Speed threshold (cm/s) above which Idle transitions into Walking. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Boar|Animation|Config", meta = (ClampMin = "1.0"))
	float MoveThresholdSpeed = 10.f;

private:
	UPROPERTY(Transient)
	TWeakObjectPtr<ABoarEnemyCharacter> BoarOwner;
};