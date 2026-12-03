// BoarAnimInstance.cpp
#include "BoarAnimInstance.h"
#include "BoarEnemyCharacter.h"

void UBoarAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();
	BoarOwner = Cast<ABoarEnemyCharacter>(TryGetPawnOwner());
}

void UBoarAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// Game Thread only: resolve owner and copy the value-type telemetry struct safely
	if (!BoarOwner.IsValid())
	{
		BoarOwner = Cast<ABoarEnemyCharacter>(TryGetPawnOwner());
	}

	if (const ABoarEnemyCharacter* Boar = BoarOwner.Get())
	{
		CachedAnimState = Boar->GetAnimState();
	}
}

void UBoarAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	// Worker Thread safe: read exclusively from CachedAnimState (no UObject pointer dereferences)
	GroundSpeed = CachedAnimState.GroundSpeed;
	WalkPlayRate = CachedAnimState.WalkPlayRate;
	ChargeUpAlpha = CachedAnimState.ChargeUpAlpha;

	bIsDead = CachedAnimState.bIsDead;
	bIsChargingUp = !bIsDead && CachedAnimState.bIsChargingUp;
	bIsRushing = !bIsDead && CachedAnimState.bIsRushing;
	bIsStunnedVulnerable = !bIsDead && CachedAnimState.bIsStunnedVulnerable;
	bIsArmoredStunned = !bIsDead && CachedAnimState.bIsArmoredStunned;
	bIsStunned = bIsStunnedVulnerable || bIsArmoredStunned;
	bShouldMove = !bIsDead && (GroundSpeed > MoveThresholdSpeed);
	CurrentAIState = CachedAnimState.CurrentAIState;
}