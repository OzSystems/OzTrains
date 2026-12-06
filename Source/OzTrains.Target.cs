using UnrealBuildTool;

public class OzTrainsTarget : TargetRules
{
	public OzTrainsTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.AddRange(new string[] { "OzTrains", "OzTrainsLoadingScreen" });
	}
}
