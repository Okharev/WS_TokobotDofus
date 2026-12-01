// PlayerLocomotionAnimInstance.cpp
#include "PlayerLocomotionAnimInstance.h"
#include "CombatLockOnComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

void UPlayerLocomotionAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	CachedCharacter = Cast<ACharacter>(TryGetPawnOwner());
	if (CachedCharacter)
	{
		CachedMovement = CachedCharacter->GetCharacterMovement();
		CachedLockOn = CachedCharacter->FindComponentByClass<UCombatLockOnComponent>();
		PreviousActorRotation = CachedCharacter->GetActorRotation();
		bHasPreviousRotation = true;
	}
}

void UPlayerLocomotionAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	if (!CachedCharacter || !CachedMovement)
	{
		return;
	}

	// Game-thread safe snapshot of Actor & Component state
	WorldVelocity = CachedCharacter->GetVelocity();
	WorldAcceleration = CachedMovement->GetCurrentAcceleration();
	ActorRotation = CachedCharacter->GetActorRotation();
	MaxWalkSpeed = FMath::Max(CachedMovement->MaxWalkSpeed, 1.0f);
	bIsFalling = CachedMovement->IsFalling();
	bIsLockedOn = CachedLockOn ? CachedLockOn->IsLockedOn() : false;
}

void UPlayerLocomotionAnimInstance::NativeThreadSafeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeThreadSafeUpdateAnimation(DeltaSeconds);

	const FVector Vel2D(WorldVelocity.X, WorldVelocity.Y, 0.0f);
	GroundSpeed = Vel2D.Size();
	bIsMoving = GroundSpeed > 10.0f;
	bHasAcceleration = WorldAcceleration.SizeSquared2D() > 1.0f;

	// Local-space velocity (X = Forward, Y = Right)
	const FVector LocalVel = ActorRotation.UnrotateVector(Vel2D);
	LocalVelocity2D = FVector2D(LocalVel.X, LocalVel.Y);

	// Latch StrafeAngle so decelerating into Idle keeps the outgoing foot direction
	if (bIsMoving)
	{
		StrafeAngle = FMath::RadiansToDegrees(FMath::Atan2(LocalVel.Y, LocalVel.X));
	}

	// Track capsule yaw delta for Turn-in-Place
	if (bHasPreviousRotation && DeltaSeconds > KINDA_SMALL_NUMBER)
	{
		const float DeltaYaw = FMath::FindDeltaAngleDegrees(PreviousActorRotation.Yaw, ActorRotation.Yaw);
		YawVelocity = DeltaYaw / DeltaSeconds;

		if (!bIsMoving && !bIsFalling)
		{
			// Counter-rotate mesh so feet stay planted while CombatLockOnComponent turns the capsule
			RootYawOffset = FMath::Clamp(FRotator::NormalizeAxis(RootYawOffset - DeltaYaw), -135.0f, 135.0f);
		}
		else
		{
			// Smoothly realign mesh to capsule as soon as locomotion starts
			RootYawOffset = FMath::FInterpTo(RootYawOffset, 0.0f, DeltaSeconds, RootYawDecaySpeed);
		}
	}

	PreviousActorRotation = ActorRotation;
	bHasPreviousRotation = true;
}