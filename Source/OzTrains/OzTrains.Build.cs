using UnrealBuildTool;

public class OzTrains : ModuleRules
{
	public OzTrains(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"OzRailCore",
			"OzRailRuntime"
		});
	}
}
