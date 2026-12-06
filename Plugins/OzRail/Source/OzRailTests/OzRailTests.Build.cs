using UnrealBuildTool;

public class OzRailTests : ModuleRules
{
	public OzRailTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Tests for the sim only, so the same rule applies: no Engine.
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"OzRailCore"
		});
	}
}
