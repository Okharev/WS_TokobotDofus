// Source/WS_TokobotDofusUncooked/Private/AnimGraphNode_ProceduralDynamics.cpp
#include "AnimGraphNode_ProceduralDynamics.h"

#define LOCTEXT_NAMESPACE "AnimGraphNode_ProceduralDynamics"

FText UAnimGraphNode_ProceduralDynamics::GetControllerDescription() const
{
	return LOCTEXT("ControllerDesc", "Procedural Dynamics (C++)");
}

FText UAnimGraphNode_ProceduralDynamics::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return GetControllerDescription();
}

FText UAnimGraphNode_ProceduralDynamics::GetTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Applies spring-damped acceleration/turn spine lean, landing pelvis compression, "
		"and Lock-On target LookAt in Component Space.");
}

FString UAnimGraphNode_ProceduralDynamics::GetNodeCategory() const
{
	return TEXT("Locomotion");
}

FLinearColor UAnimGraphNode_ProceduralDynamics::GetNodeTitleColor() const
{
	return FLinearColor(0.20f, 0.70f, 0.45f);
}

#undef LOCTEXT_NAMESPACE