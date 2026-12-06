using UnrealBuildTool;

public class OzRailCore : ModuleRules
{
	public OzRailCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// Core only. The simulation must not depend on CoreUObject, Engine or
		// anything that renders. If the sim seems to need an actor, that code
		// belongs in OzRailRuntime.
		PublicDependencyModuleNames.Add("Core");
	}
}
