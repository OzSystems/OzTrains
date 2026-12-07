using UnrealBuildTool;

public class OzRailRuntime : ModuleRules
{
	public OzRailRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"NetCore",
			"OzRailCore"
		});

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Json",
			"ProceduralMeshComponent"
		});
	}
}
