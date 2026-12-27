// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Characters/Unit/UnitBase.h"
#include "GameFramework/PlayerState.h"
#include "Input/MMOControls.h"
#include "Items/MMOItemTypes.h"
#include "UI/MMOSay.h"

/** Words shared by the files of the interface. */
namespace MMOHUDText
{
	using MMOText::Say;

	/** What a player should read: the player's name, or the name set in the unit's Blueprint. */
	inline FString UnitLabel(const AUnitBase* Unit)
	{
		if (!Unit) { return TEXT("?"); }
		if (const APlayerState* State = Unit->GetPlayerState(); State && !State->GetPlayerName().IsEmpty()) { return State->GetPlayerName(); }
		return Unit->Name.IsEmpty() || Unit->Name == TEXT("Unit") ? Unit->GetActorNameOrLabel() : Unit->Name;
	}

	inline FString SlotLabel(EMMOEquipSlot Slot)
	{
		switch (Slot)
		{
		case EMMOEquipSlot::Helmet:   return Say(NSLOCTEXT("MMOHUD", "Helmet", "Helmet"));
		case EMMOEquipSlot::Chest:    return Say(NSLOCTEXT("MMOHUD", "Armor", "Armor"));
		case EMMOEquipSlot::Gloves:   return Say(NSLOCTEXT("MMOHUD", "Gloves", "Gloves"));
		case EMMOEquipSlot::Necklace: return Say(NSLOCTEXT("MMOHUD", "Necklace", "Necklace"));
		case EMMOEquipSlot::Ring1:
		case EMMOEquipSlot::Ring2:    return Say(NSLOCTEXT("MMOHUD", "Ring", "Ring"));
		case EMMOEquipSlot::Belt:     return Say(NSLOCTEXT("MMOHUD", "Belt", "Belt"));
		case EMMOEquipSlot::Legs:     return Say(NSLOCTEXT("MMOHUD", "Legs", "Legs"));
		case EMMOEquipSlot::Feet:     return Say(NSLOCTEXT("MMOHUD", "Boots", "Boots"));
		case EMMOEquipSlot::Weapon:   return Say(NSLOCTEXT("MMOHUD", "Weapon", "Weapon"));
		default:                      return FString();
		}
	}
}
