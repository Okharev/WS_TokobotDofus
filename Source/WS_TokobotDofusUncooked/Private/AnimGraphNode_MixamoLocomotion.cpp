// Source/WS_TokobotDofusUncooked/Private/AnimGraphNode_MixamoLocomotion.cpp
#include "AnimGraphNode_MixamoLocomotion.h"

#define LOCTEXT_NAMESPACE "AnimGraphNode_MixamoLocomotion"

FText UAnimGraphNode_MixamoLocomotion::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	return LOCTEXT("NodeTitle", "Mixamo Locomotion (C++)");
}

FText UAnimGraphNode_MixamoLocomotion::GetTooltipText() const
{
	return LOCTEXT("NodeTooltip",
		"Evaluates Idle, Free Move, Lock-On 360 Strafe (with reversed backpedal), "
		"dual-speed Turn-In-Place, and Jump from a ULocomotionAnimSet DataAsset.");
}

FString UAnimGraphNode_MixamoLocomotion::GetNodeCategory() const
{
	return TEXT("Locomotion");
}

FLinearColor UAnimGraphNode_MixamoLocomotion::GetNodeTitleColor() const
{
	return FLinearColor(0.15f, 0.55f, 0.85f);
}

#undef LOCTEXT_NAMESPACE