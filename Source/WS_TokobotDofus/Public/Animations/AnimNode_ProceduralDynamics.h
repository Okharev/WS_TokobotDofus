// Source/WS_TokobotDofus/Public/Animation/AnimNode_ProceduralDynamics.h
#pragma once

#include "CoreMinimal.h"
#include "LocomotionAnimSet.h"
#include "PlayerLocomotionAnimInstance.h"
#include "BoneControllers/AnimNode_SkeletalControlBase.h"
#include "AnimNode_ProceduralDynamics.generated.h"

/**
 * Component-space procedural dynamics pass layered downstream of locomotion and montages:
 *  - Spring-damped acceleration & turn banking across the spine chain
 *  - Impulse-driven pelvis & chest compression on landing (non-blocking)
 *  - Critically damped Lock-On target LookAt across upper spine, neck, and head
 *
 * Automatically adapts to Mixamo (-90 deg Mesh Yaw) or standard UE rigs via MeshRelativeRotation.
 */
USTRUCT(BlueprintInternalUseOnly)
struct WS_TOKOBOTDOFUS_API FAnimNode_ProceduralDynamics : public FAnimNode_SkeletalControlBase
{
	GENERATED_BODY()

public:
	// --- Bone References (Assigned once in ABP_PlayerShell Details Panel) ---
	UPROPERTY(EditAnywhere, Category = "Bones")
	FBoneReference PelvisBone;

	UPROPERTY(EditAnywhere, Category = "Bones")
	FBoneReference SpineLowerBone;

	UPROPERTY(EditAnywhere, Category = "Bones")
	FBoneReference SpineMidBone;

	UPROPERTY(EditAnywhere, Category = "Bones")
	FBoneReference SpineUpperBone;

	UPROPERTY(EditAnywhere, Category = "Bones")
	FBoneReference NeckBone;

	UPROPERTY(EditAnywhere, Category = "Bones")
	FBoneReference HeadBone;

	/** Optional override; leave null to automatically pull ProceduralDynamics from UPlayerLocomotionAnimInstance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PinHiddenByDefault))
	TObjectPtr<ULocomotionAnimSet> AnimSetOverride = nullptr;

	// --- FAnimNode_Base / FAnimNode_SkeletalControlBase Interface ---
	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual bool HasPreUpdate() const override { return true; }
	virtual void PreUpdate(const UAnimInstance* InAnimInstance) override;
	virtual void UpdateInternal(const FAnimationUpdateContext& Context) override;
	virtual void EvaluateSkeletalControl_AnyThread(
		FComponentSpacePoseContext& Output,
		TArray<FBoneTransform>& OutBoneTransforms) override;
	virtual bool IsValidToEvaluate(const USkeleton* Skeleton, const FBoneContainer& RequiredBones) override;
	virtual void GatherDebugData(FNodeDebugData& DebugData) override;

protected:
	virtual void InitializeBoneReferences(const FBoneContainer& RequiredBones) override;

private:
	struct FDampedSpringFloat
	{
		float Value = 0.0f;
		float Velocity = 0.0f;

		void Reset()
		{
			Value = 0.0f;
			Velocity = 0.0f;
		}

		void AddImpulse(float VelocityDelta)
		{
			Velocity += VelocityDelta;
		}

		float Step(float Target, float DeltaTime, float FreqHz, float DampingRatio)
		{
			const float DT = FMath::Min(DeltaTime, 0.05f);
			const float Omega = 2.0f * PI * FMath::Max(FreqHz, 0.1f);
			const float Accel = (Target - Value) * (Omega * Omega) - (2.0f * DampingRatio * Omega * Velocity);

			Velocity += Accel * DT;
			Value += Velocity * DT;
			return Value;
		}
	};

	// Game-Thread snapshot copied in PreUpdate()
	FLocomotionRuntimeSnapshot RuntimeSnapshot;
	FProceduralDynamicsSettings Settings;

	// Worker-Thread spring & momentum state
	FVector PreviousWorldVelocity = FVector::ZeroVector;
	bool bHasPreviousVelocity = false;
	bool bWasFalling = false;
	float LastAirVelZ = 0.0f;

	FDampedSpringFloat LeanPitchSpring;
	FDampedSpringFloat LeanRollSpring;
	FDampedSpringFloat LandingDipSpring;
	FDampedSpringFloat LookAtYawSpring;
	FDampedSpringFloat LookAtPitchSpring;
};