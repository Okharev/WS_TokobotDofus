#pragma once

#include "CoreMinimal.h"
#include "BirdEnemyTypes.h"
#include "BirdAnimInstance.generated.h"

class ABirdEnemyCharacter;

/**
 * Thread-safe AnimInstance for ABirdEnemyCharacter.
 * Copies FBirdAnimState once on the game thread and computes Fast-Path locomotion flags
 * on the animation worker thread — leaving ABP_BirdEnemy's EventGraph completely empty.
 */
UCLASS(Blueprintable)
class WS_TOKOBOTDOFUS_API UBirdAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;
	virtual void NativeThreadSafeUpdateAnimation(float DeltaSeconds) override;

protected:
	// --- Tunable Thresholds (Editable in ABP_BirdEnemy Class Defaults) ---

	/** Ground speed (cm/s) above which the bird transitions from Idle to Chase flight. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Bird|Animation|Config")
	float MoveSpeedThreshold = 15.f;

	/** Play rate multiplier for the Chase sequence while calmly patrolling (not aggroed). */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Bird|Animation|Config", meta = (ClampMin = "0.1", ClampMax = "3.0"))
	float PatrolFlightPlayRate = 0.75f;

	/** Play rate multiplier for the Chase sequence while aggroed and pursuing the player. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Bird|Animation|Config", meta = (ClampMin = "0.1", ClampMax = "3.0"))
	float ChaseFlightPlayRate = 1.15f;

	// --- AnimGraph Fast-Path Readouts (Zero VM overhead in State Machine transitions) ---

	UPROPERTY(BlueprintReadOnly, Category = "Bird|Animation")
	FBirdAnimState AnimState;

	/** True when moving above MoveSpeedThreshold (drives Idle <-> Chase state transitions). */
	UPROPERTY(BlueprintReadOnly, Category = "Bird|Animation")
	bool bIsMoving = false;

	/** True when moving AND aggroed (useful for VFX/wingbeat intensity). */
	UPROPERTY(BlueprintReadOnly, Category = "Bird|Animation")
	bool bIsChasing = false;

	/** Dynamic play rate fed into the Chase sequence node so Patrol feels calmer than Chase. */
	UPROPERTY(BlueprintReadOnly, Category = "Bird|Animation")
	float FlightAnimPlayRate = 1.f;

	/** Exposed directly for optional Modify Bone / Additive Banking in AnimGraph. */
	UPROPERTY(BlueprintReadOnly, Category = "Bird|Animation")
	float BankAngle = 0.f;

private:
	/** Cached once on initialization to avoid per-frame Cast<ABirdEnemyCharacter>() overhead. */
	TWeakObjectPtr<ABirdEnemyCharacter> OwningBird;
};