// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Characters/Unit/UnitBase.h"
#include "GameFramework/PlayerState.h"
#include "Input/MMOControls.h"
#include "Items/MMOItemTypes.h"

/** Words shared by the files of the interface. */
namespace MMOHUDText
{
	inline FString KeyOf(EMMOCommand Command) { return FMMOControls::Get().KeyText(Command); }

	/** What a player should read: the player's name, or the name set in the unit's Blueprint. */
	inline FString UnitLabel(const AUnitBase* Unit)
	{
		if (!Unit) { return TEXT("?"); }
		if (const APlayerState* State = Unit->GetPlayerState(); State && !State->GetPlayerName().IsEmpty()) { return State->GetPlayerName(); }
		return Unit->Name.IsEmpty() || Unit->Name == TEXT("Unit") ? Unit->GetActorNameOrLabel() : Unit->Name;
	}

	inline const TCHAR* SlotLabel(EMMOEquipSlot Slot)
	{
		switch (Slot)
		{
		case EMMOEquipSlot::Helmet:   return TEXT("Helm");
		case EMMOEquipSlot::Chest:    return TEXT("Rüstung");
		case EMMOEquipSlot::Gloves:   return TEXT("Handschuhe");
		case EMMOEquipSlot::Necklace: return TEXT("Halskette");
		case EMMOEquipSlot::Ring1:
		case EMMOEquipSlot::Ring2:    return TEXT("Ring");
		case EMMOEquipSlot::Belt:     return TEXT("Gürtel");
		case EMMOEquipSlot::Weapon:   return TEXT("Waffe");
		default:                      return TEXT("");
		}
	}
}
