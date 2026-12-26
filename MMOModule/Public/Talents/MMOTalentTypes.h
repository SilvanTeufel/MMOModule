// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MMOTalentTypes.generated.h"

/**
 * The MMO talent lines. Each is a simple stat lever that folds into MMO-controlled stats (so the effects
 * survive death like items/level-ups) or is read at cast time. Kept to five so a point actually matters.
 */
UENUM(BlueprintType)
enum class EMMOTalent : uint8
{
	Vitality,     // + max health per rank (folds into DefaultMaxHealth)
	Wisdom,       // + max mana per rank (folds into DefaultMaxMana)
	Strength,     // + ability damage % per rank (read by UMMOGameplayAbility)
	Haste,        // - ability cooldown/GCD % per rank (read by the ability bar)
	Regeneration, // + health regen/sec per rank (applied in the character server Tick)
	Count         UMETA(Hidden)
};

namespace MMOTalents
{
	constexpr int32 Num = (int32)EMMOTalent::Count;

	// Per-rank effect magnitudes.
	constexpr float HealthPerRank   = 30.f;   // Vitality
	constexpr float ManaPerRank     = 20.f;   // Wisdom
	constexpr float DamagePctPerRank = 0.08f; // Strength (+8% per rank)
	constexpr float HastePctPerRank  = 0.05f; // Haste (-5% per rank)
	constexpr float MaxHastePct      = 0.5f;  // clamp total haste to -50%
	constexpr float RegenPerRank     = 2.f;   // Regeneration (+2 HP/s per rank)
}

/** A saved talent build (preset/spec): a name + the rank per line. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOTalentSpec
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MMO") FName Name;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") TArray<uint8> Ranks;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") bool bSet = false;
};

/** Short German display name for a talent. */
FORCEINLINE FText MMOGetTalentName(EMMOTalent T)
{
	switch (T)
	{
	case EMMOTalent::Vitality:     return NSLOCTEXT("MMO", "TalentVitality", "Vitality");
	case EMMOTalent::Wisdom:       return NSLOCTEXT("MMO", "TalentWisdom", "Wisdom");
	case EMMOTalent::Strength:     return NSLOCTEXT("MMO", "TalentStrength", "Strength");
	case EMMOTalent::Haste:        return NSLOCTEXT("MMO", "TalentHaste", "Speed");
	case EMMOTalent::Regeneration: return NSLOCTEXT("MMO", "TalentRegen", "Regeneration");
	default:                       return FText::GetEmpty();
	}
}

/** One-line effect description for a talent (per rank). */
FORCEINLINE FText MMOGetTalentDesc(EMMOTalent T)
{
	switch (T)
	{
	case EMMOTalent::Vitality:     return NSLOCTEXT("MMO", "TalentVitalityD", "+30 health per rank");
	case EMMOTalent::Wisdom:       return NSLOCTEXT("MMO", "TalentWisdomD", "+20 mana per rank");
	case EMMOTalent::Strength:     return NSLOCTEXT("MMO", "TalentStrengthD", "+8% ability damage per rank");
	case EMMOTalent::Haste:        return NSLOCTEXT("MMO", "TalentHasteD", "-5% cooldown per rank");
	case EMMOTalent::Regeneration: return NSLOCTEXT("MMO", "TalentRegenD", "+2 health/s per rank");
	default:                       return FText::GetEmpty();
	}
}
