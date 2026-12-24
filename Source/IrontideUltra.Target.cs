using UnrealBuildTool;

/// <summary>The game as players run it.</summary>
public class IrontideUltraTarget : TargetRules
{
	public IrontideUltraTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("IrontideUltra");
	}
}
