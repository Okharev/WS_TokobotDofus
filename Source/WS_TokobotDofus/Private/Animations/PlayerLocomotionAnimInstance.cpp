// Source/WS_TokobotDofus/Private/Animation/PlayerLocomotionAnimInstance.cpp

#include "Animations/PlayerLocomotionAnimInstance.h"

#include "CombatLockOnComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/World.h"

void UPlayerLocomotionAnimInstance::ResolveCachedComponents()
{
	if (!IsValid(CachedCharacter))
	{
		CachedCharacter = Cast<ACharacter>(TryGetPawnOwner());
	}

	if (IsValid(CachedCharacter))
	{
		if (!IsValid(CachedMovement))
		{
			CachedMovement = CachedCharacter->GetCharacterMovement();
		}

		// Blueprint SCS components (like CombatLockOnComponent) may not exist yet during NativeInitializeAnimation
		if (!IsValid(CachedLockOn))
		{
			CachedLockOn = CachedCharacter->FindComponentByClass<UCombatLockOnComponent>();
		}

		if (!bHasPreviousYaw)
		{
			PreviousActorYaw = CachedCharacter->GetActorRotation().Yaw;
			bHasPreviousYaw = true;
		}
	}
}

void UPlayerLocomotionAnimInstance::NativeInitializeAnimation()
{
	Super::NativeInitializeAnimation();

	CachedCharacter = nullptr;
	CachedMovement = nullptr;
	CachedLockOn = nullptr;
	bHasPreviousYaw = false;
	LastCaptureWorldTime = -1.0;
	CachedYawVelocity = 0.0f;

	ResolveCachedComponents();
}

void UPlayerLocomotionAnimInstance::NativeBeginPlay()
{
	Super::NativeBeginPlay();

	// Guaranteed to run after Blueprint SCS has constructed all ActorComponents
	ResolveCachedComponents();
}

void UPlayerLocomotionAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);

	// Cheap pointer check handles late-added components or re-possession safely on the Game Thread
	if (!IsValid(CachedCharacter) || !IsValid(CachedMovement) || !IsValid(CachedLockOn))
	{
		ResolveCachedComponents();
	}

	const ULocomotionAnimSet* UnusedSet = nullptr;
	CaptureSnapshotForNode(Snapshot, UnusedSet);
}

void UPlayerLocomotionAnimInstance::CaptureSnapshotForNode(
	FLocomotionRuntimeSnapshot& OutSnapshot,
	const ULocomotionAnimSet*& OutAnimSet) const
{
	OutAnimSet = LocomotionAnimSet.Get();

	if (!IsValid(CachedCharacter) || !IsValid(CachedMovement))
	{
		OutSnapshot = FLocomotionRuntimeSnapshot();
		return;
	}

	const FVector Vel = CachedCharacter->GetVelocity();
	const FVector Accel = CachedMovement->GetCurrentAcceleration();
	const FRotator Rot = CachedCharacter->GetActorRotation();

	OutSnapshot.WorldVelocity = Vel;
	OutSnapshot.WorldAcceleration = Accel;
	OutSnapshot.ActorRotation = Rot;

	const FVector Vel2D(Vel.X, Vel.Y, 0.0f);
	OutSnapshot.GroundSpeed = Vel2D.Size();
	OutSnapshot.bIsMoving = OutSnapshot.GroundSpeed > 10.0f;
	OutSnapshot.bHasAcceleration = Accel.SizeSquared2D() > 1.0f;
	OutSnapshot.bIsFalling = CachedMovement->IsFalling();
	OutSnapshot.bIsLockedOn = IsValid(CachedLockOn) ? CachedLockOn->IsLockedOn() : false;

	OutSnapshot.ActorLocation = CachedCharacter->GetActorLocation();

	if (const USkeletalMeshComponent* MeshComp = CachedCharacter->GetMesh())
	{
		OutSnapshot.MeshRelativeRotation = MeshComp->GetRelativeRotation();
	}

	if (OutSnapshot.bIsLockedOn && IsValid(CachedLockOn))
	{
		OutSnapshot.bHasLockedTarget = true;
		OutSnapshot.LockedTargetLocation = CachedLockOn->GetLockedTargetLocation();
	}
	else
	{
		OutSnapshot.bHasLockedTarget = false;
		OutSnapshot.LockedTargetLocation = FVector::ZeroVector;
	}
	
	const FVector LocalVel = Rot.UnrotateVector(Vel2D);
	OutSnapshot.LocalVelocity2D = FVector2D(LocalVel.X, LocalVel.Y);

	const UWorld* World = GetWorld();
	const double Now = World ? World->GetTimeSeconds() : 0.0;
	const float CurrentYaw = Rot.Yaw;

	if (!bHasPreviousYaw)
	{
		PreviousActorYaw = CurrentYaw;
		bHasPreviousYaw = true;
		LastCaptureWorldTime = Now;
		CachedYawVelocity = 0.0f;
	}
	else if (Now > LastCaptureWorldTime + KINDA_SMALL_NUMBER)
	{
		const float DeltaTime = static_cast<float>(Now - LastCaptureWorldTime);
		const float DeltaYaw = FMath::FindDeltaAngleDegrees(PreviousActorYaw, CurrentYaw);
		CachedYawVelocity = DeltaYaw / DeltaTime;

		PreviousActorYaw = CurrentYaw;
		LastCaptureWorldTime = Now;
	}

	OutSnapshot.YawVelocity = CachedYawVelocity;
}