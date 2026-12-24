using UnrealBuildTool;

/// <summary>The game inside the Unreal editor.</summary>
public class IrontideUltraEditorTarget : TargetRules
{
	public IrontideUltraEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("IrontideUltra");
	}
}
