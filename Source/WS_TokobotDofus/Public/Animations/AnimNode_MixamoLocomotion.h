// Source/WS_TokobotDofus/Public/Animation/AnimNode_MixamoLocomotion.h
#pragma once

#include "CoreMinimal.h"
#include "PlayerLocomotionAnimInstance.h"
#include "AnimNode_MixamoLocomotion.generated.h"

class UAnimSequence;
class ULocomotionAnimSet;

USTRUCT(BlueprintInternalUseOnly)
struct WS_TOKOBOTDOFUS_API FAnimNode_MixamoLocomotion : public FAnimNode_Base
{
	GENERATED_BODY()

public:
	/** Optional override on the node itself; leave null to pull from UPlayerLocomotionAnimInstance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Settings", meta = (PinHiddenByDefault))
	TObjectPtr<ULocomotionAnimSet> AnimSetOverride = nullptr;

	virtual void Initialize_AnyThread(const FAnimationInitializeContext& Context) override;
	virtual bool HasPreUpdate() const override { return true; }
	virtual void PreUpdate(const UAnimInstance* InAnimInstance) override;
	virtual void Update_AnyThread(const FAnimationUpdateContext& Context) override;
	virtual void Evaluate_AnyThread(FPoseContext& Output) override;
	virtual void GatherDebugData(FNodeDebugData& DebugData) override;

private:
	enum class ELocomotionState : uint8
	{
		Idle = 0,
		FreeMove = 1,
		LockOnStrafe = 2,
		TurnInPlace = 3,
		Jump = 4,
		Count = 5
	};

	enum class ECardinalDir : uint8
	{
		Forward = 0,
		Backward = 1,
		Left = 2,
		Right = 3,
		Count = 4
	};

	struct FCachedAnimData
	{
		const UAnimSequence* Idle = nullptr;
		const UAnimSequence* Jump = nullptr;
		const UAnimSequence* WalkForward = nullptr;
		const UAnimSequence* RunForward = nullptr;
		const UAnimSequence* StrafeLeftWalk = nullptr;
		const UAnimSequence* StrafeLeftRun = nullptr;
		const UAnimSequence* StrafeRightWalk = nullptr;
		const UAnimSequence* StrafeRightRun = nullptr;
		const UAnimSequence* TurnLeft = nullptr;
		const UAnimSequence* TurnLeft90 = nullptr;
		const UAnimSequence* TurnRight = nullptr;
		const UAnimSequence* TurnRight90 = nullptr;

		float WalkRefSpeed = 250.0f;
		float RunRefSpeed = 600.0f;
		float MinStridePlayRate = 0.6f;
		float MaxStridePlayRate = 1.65f;
		float StateBlendTime = 0.15f;
		float FastBlendTime = 0.08f;
		float StrafeDirectionBlendTime = 0.18f;
		float TurnEnterYawSpeed = 45.0f;
		float TurnExitYawSpeed = 20.0f;
		float Turn90YawSpeed = 160.0f;
		float TurnRefYawSpeed = 140.0f;
		float StrafeLeftPhaseOffset = 0.0f;
		float StrafeRightPhaseOffset = 0.0f;
		float BackwardPhaseOffset = 0.0f;
		bool bLockRootHorizontalTranslation = false;
		
		float JumpBlendInTime = 0.06f;
		float JumpTakeoffStartFraction = 0.25f;
		float JumpApexFraction = 0.50f;
		float JumpFallEndFraction = 0.70f;
		float JumpTakeoffPlayRate = 1.25f;
		float JumpFallRefVelocityZ = -1000.0f;
		float JumpTimeInterpSpeed = 14.0f;
	};

	// --- Worker-Thread State ---
	FLocomotionRuntimeSnapshot RuntimeSnapshot;
	FCachedAnimData CachedData;

	ELocomotionState TargetState = ELocomotionState::Idle;
	float StateWeights[static_cast<int32>(ELocomotionState::Count)] = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f};

	/** Smoothed 4-way strafe weights [Fwd, Back, Left, Right] to eliminate instant direction snaps. */
	float CardinalWeights[static_cast<int32>(ECardinalDir::Count)] = {1.0f, 0.0f, 0.0f, 0.0f};
	float SmoothedRunAlpha = 0.0f;

	float StridePhase = 0.0f;
	float IdleTime = 0.0f;
	float TurnTime = 0.0f;
	float JumpTime = 0.0f;

	float LatchedGroundSpeed = 0.0f;
	bool bActiveTurnIsLeft = false;
	bool bActiveTurnIs90 = false;
	bool bWasFalling = false;
	bool bJumpTakeoffFinished = false;
	
	// --- Helpers (Worker Thread Only) ---
	static float WrapPhase(float Phase);
	static void SampleSequenceAtTime(
		const UAnimSequence* Seq,
		float TimeSeconds,
		bool bLooping,
		bool bLockRootXY,
		FAnimationPoseData& OutPoseData);

	static void SampleSequenceAtPhase(
		const UAnimSequence* Seq,
		float NormalizedPhase,
		bool bLockRootXY,
		FAnimationPoseData& OutPoseData);

	static void BlendWalkRunTier(
		const UAnimSequence* WalkSeq,
		const UAnimSequence* RunSeq,
		float NormalizedPhase,
		float RunAlpha,
		bool bLockRootXY,
		const FPoseContext& TemplateContext,
		FAnimationPoseData& OutPoseData);

	void EvaluateCardinalPose(
		ECardinalDir Dir,
		float RunAlpha,
		const FPoseContext& TemplateContext,
		FAnimationPoseData& OutPoseData) const;

	void EvaluateStatePose(
		ELocomotionState State,
		const FPoseContext& TemplateContext,
		FAnimationPoseData& OutPoseData) const;
};