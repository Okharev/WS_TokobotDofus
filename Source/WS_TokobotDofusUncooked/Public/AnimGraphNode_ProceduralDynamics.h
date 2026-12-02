// Source/WS_TokobotDofusUncooked/Public/AnimGraphNode_ProceduralDynamics.h
#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_SkeletalControlBase.h"
#include "Animations/AnimNode_ProceduralDynamics.h"
#include "AnimGraphNode_ProceduralDynamics.generated.h"

UCLASS()
class WS_TOKOBOTDOFUSUNCOOKED_API UAnimGraphNode_ProceduralDynamics : public UAnimGraphNode_SkeletalControlBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Settings")
	FAnimNode_ProceduralDynamics Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FString GetNodeCategory() const override;
	virtual FLinearColor GetNodeTitleColor() const override;

protected:
	virtual FText GetControllerDescription() const override;
	virtual const FAnimNode_SkeletalControlBase* GetNode() const override { return &Node; }
};