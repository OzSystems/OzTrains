using UnrealBuildTool;

// The loading screen shown while a map loads, at startup and when joining a game.
// Loads in the PreLoadingScreen phase so it is ready before the first map load.
public class OzTrainsLoadingScreen : ModuleRules
{
	public OzTrainsLoadingScreen(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"MoviePlayer",
			"Slate",
			"SlateCore"
		});
	}
}
