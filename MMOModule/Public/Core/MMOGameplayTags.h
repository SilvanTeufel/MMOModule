// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NativeGameplayTags.h"

/**
 * Input tags, resolved to UInputAction assets through RTSUnitTemplate's UInputConfig.
 *
 * Reusing UInputConfig rather than inventing a parallel asset type: it is already a
 * tag -> UInputAction map with FindInputActionForTag, and read-only reuse of RTSUnitTemplate is
 * exactly what this plugin is allowed to do.
 *
 * Keyboard/mouse and gamepad share one mapping context — Enhanced Input resolves both onto the
 * same actions, so there is nothing device-specific here. VR gets its own context because the
 * actions themselves differ (grip, curl), not because the device does.
 */
namespace MMOGameplayTags
{
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Move);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Look);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Jump);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Sprint);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Crouch);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_ToggleViewMode);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Zoom);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Interact);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Attack);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_CycleTarget);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Ability1);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Ability2);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Ability3);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Ability4);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Ability5);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_ToggleInventory);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_ToggleStore);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_ToggleQuestLog);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_ToggleTalents);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_PartyInvite);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_PartyAccept);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_PartyLeave);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_DuelChallenge);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_ToggleAchievements);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_ToggleGuild);
	MMOMODULE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_TradeRequest);
}
