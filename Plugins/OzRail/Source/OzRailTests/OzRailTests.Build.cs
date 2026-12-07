using UnrealBuildTool;

public class OzRailTests : ModuleRules
{
	public OzRailTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Tests for the sim only, so the same rule applies: no Engine. Json
		// (Core only) reads a route's processed track for the route tests.
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"Json",
			"OzRailCore"
		});
	}
}
