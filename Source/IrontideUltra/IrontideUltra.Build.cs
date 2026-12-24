using UnrealBuildTool;

/// <summary>The only code module of the game.</summary>
public class IrontideUltra : ModuleRules
{
	public IrontideUltra(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "AIModule" });
		PrivateDependencyModuleNames.AddRange(new[] { "Json", "NavigationSystem" });
	}
}
