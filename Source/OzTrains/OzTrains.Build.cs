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

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Slate",
			"SlateCore"
		});

		// So UI/ files can include headers at the module root and each other by module-relative path.
		PrivateIncludePaths.Add(ModuleDirectory);
	}
}
