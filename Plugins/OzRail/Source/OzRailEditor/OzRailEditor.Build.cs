using UnrealBuildTool;

public class OzRailEditor : ModuleRules
{
	public OzRailEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"UnrealEd",
			"OzRailCore",
			"OzRailRuntime"
		});
	}
}
