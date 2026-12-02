// Source/WS_TokobotDofusUncooked/WS_TokobotDofusUncooked.Build.cs
using UnrealBuildTool;

public class WS_TokobotDofusUncooked : ModuleRules
{
	public WS_TokobotDofusUncooked(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"AnimGraph",
			"BlueprintGraph",
			"AnimGraphRuntime",
			"WS_TokobotDofus"
		});
	}
}