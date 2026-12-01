// Source/WS_TokobotDofusUncooked/Public/AnimGraphNode_MixamoLocomotion.h
#pragma once

#include "CoreMinimal.h"
#include "AnimGraphNode_Base.h"
#include "Animations/AnimNode_MixamoLocomotion.h"
#include "AnimGraphNode_MixamoLocomotion.generated.h"

/**
 * Editor/UncookedOnly graph node exposing FAnimNode_MixamoLocomotion in the AnimGraph palette.
 */
UCLASS()
class WS_TOKOBOTDOFUSUNCOOKED_API UAnimGraphNode_MixamoLocomotion : public UAnimGraphNode_Base
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Settings")
	FAnimNode_MixamoLocomotion Node;

	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual FText GetTooltipText() const override;
	virtual FString GetNodeCategory() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
};