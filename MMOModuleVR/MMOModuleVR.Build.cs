// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

using UnrealBuildTool;

public class MMOModuleVR : ModuleRules
{
	public MMOModuleVR(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// The dependency runs one way only: this module knows MMOModule, never the reverse.
		// MMOModule linking back would defeat the TargetAllowList in MMOModule.uplugin and drag
		// OpenXR onto the dedicated server. The rig is handed over via
		// UMMOViewModeSubsystem::RegisterViewModeProvider from StartupModule instead.
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"MMOModule",

				"XRBase",
				"HeadMountedDisplay",
				"EnhancedInput",
				"GameplayTags"
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"InputCore",
				"RTSUnitTemplate"
			}
			);
	}
}
