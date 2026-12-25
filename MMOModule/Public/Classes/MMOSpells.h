// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Classes/MMOClassTypes.h"
#include "CoreMinimal.h"

class AMMOPlayerCharacter;

/** Executes the spells of the classes. All damage and healing runs through the ability system, like everywhere else. */
namespace MMOSpells
{
	/** Whether the spell can be used now, and if not, what to tell the player. Asked before anything is paid. */
	MMOMODULE_API bool CanUse(const AMMOPlayerCharacter& Caster, const FMMOSpell& Spell, const AActor* Target, FText& OutWhy);

	/** Server: moves the caster, finds the targets, shows it to everybody, and hits when the blow or missile arrives. */
	MMOMODULE_API void Release(AMMOPlayerCharacter& Caster, int32 Class, int32 Index, const FMMOSpell& Spell, AActor* Target);

	/**
	 * Server: one missile of a spell with Orbs leaves From, and hits when it arrives. Target may be null or lost; then it
	 * is replaced by the first enemy in the way straight ahead. Returns where the flight ends.
	 */
	MMOMODULE_API FVector LaunchOrb(AMMOPlayerCharacter& Caster, const FMMOSpell& Spell, const FVector& From, AActor*& Target);

	/** Damage or healing of one hit, with the weapon in the hands but without the target's part. */
	MMOMODULE_API float GetAmount(const AMMOPlayerCharacter& Caster, const FMMOSpell& Spell);

	/** Description and all numbers, several lines. */
	MMOMODULE_API TArray<FText> Describe(const AMMOPlayerCharacter& Caster, const FMMOSpell& Spell);
}
