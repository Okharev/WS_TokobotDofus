
#include "BirdAnimInstance.h"

#include "BirdEnemyCharacter.h"

void UBirdAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	OwningBird = Cast<ABirdEnemyCharacter>(TryGetPawnOwner());
}

void UBirdAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// Game-thread only: safely snapshot the POD telemetry struct from the character.
	// Re-acquire once if the AnimInstance initialized before Pawn possession/attachment.
	if (!OwningBird.IsValid())
	{
		OwningBird = Cast<ABirdEnemyCharacter>(TryGetPawnOwner());
	}

	if (const ABirdEnemyCharacter* Bird = OwningBird.Get())
	{
		AnimState = Bird->GetAnimState();
	}
}

void UBirdAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	// Worker-thread safe: derive all AnimGraph transition booleans purely from the copied struct.
	bIsMoving = AnimState.GroundSpeed > MoveSpeedThreshold;
	bIsChasing = bIsMoving && AnimState.bIsAggroed;
	BankAngle = AnimState.BankAngle;

	// Reuse the single Chase AnimSequence cleanly across both Patrol (slower wingbeats) and Chase (urgent wingbeats).
	FlightAnimPlayRate = AnimState.bIsAggroed ? ChaseFlightPlayRate : PatrolFlightPlayRate;
}