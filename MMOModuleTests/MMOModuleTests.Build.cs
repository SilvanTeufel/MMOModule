// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

using UnrealBuildTool;

public class MMOModuleTests : ModuleRules
{
	public MMOModuleTests(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreOnline", "CoreUObject", "Engine", "RHI", "InputCore", "EnhancedInput", "Slate", "SlateCore", "FunctionalTesting",
			"MMOModule", "RTSUnitTemplate", "WeaponModule", "GameplayAbilities", "GameplayTags", "GameplayTasks",
			"MassCore", "MassEntity", "MassCommon", "MassMovement", "MassNavigation", "MassSignals", "MassRepresentation",
			"MassSpawner", "MassActors", "MassReplication", "NavigationSystem", "NetCore", "ReplicationGraph", "UMG"
		});

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("UnrealEd"); // opening a map for a test
			PrivateDependencyModuleNames.AddRange(new string[] { "AudioMixer", "AudioMixerCore", "NonRealtimeAudioRenderer", "SignalProcessing", "AudioPlatformConfiguration" }); // the sound of the product video
		}
	}
}
