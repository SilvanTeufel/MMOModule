// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

using UnrealBuildTool;

public class MMOModule : ModuleRules
{
	public MMOModule(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Projects",

				// Base plugins. READ-ONLY: never modify RTSUnitTemplate or WeaponModule.
				"RTSUnitTemplate",
				"WeaponModule",

				"GameplayAbilities",
				"GameplayTags",
				"GameplayTasks",

				// Mass. Players and mobs are both entities; there is no CharacterMovement path.
				"MassCore",
				"MassEntity",
				"MassCommon",
				"MassMovement",
				"MassNavigation",   // FMassMoveTargetFragment's StaticStruct symbol lives here
				"MassSignals",
				"MassRepresentation",
				"MassSpawner",
				"MassActors",
				"MassReplication",

				"NetCore",
				"ReplicationGraph",
				"EnhancedInput",
				"UMG",

				"Json",
				"JsonUtilities",
				"HTTP",
				"DeveloperSettings",
				"Niagara"
			}
			);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreOnline", "CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"InputCore",
				"AnimationCore",
				"NavigationSystem"
			}
			);
	}
}
