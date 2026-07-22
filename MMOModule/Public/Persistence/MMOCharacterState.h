// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Quests/MMOQuestTypes.h"
#include "Talents/MMOTalentTypes.h"
#include "MMOCharacterState.generated.h"

/** Health/mana/XP. Restored as raw state, never by replaying the events that produced it. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOAttributeState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MMO") float Health = 100.f;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") float MaxHealth = 100.f;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") float Mana = 100.f;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") float MaxMana = 100.f;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") int32 Level = 1;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") int32 Experience = 0;
};

/**
 * Everything that survives a logout or a zone handoff.
 *
 * One struct, two sinks: FJsonObjectConverter for the HTTP backend, USaveGame for development.
 *
 * SaveVersion is here in v1 on purpose. Every save format in this project has needed a
 * migration eventually (GameCassette went 1 -> 2), and for an MMO's character state that is not
 * a maybe. Bump it and branch in the provider; never reinterpret an old blob silently.
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOCharacterState
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MMO") int32 SaveVersion = 1;

	UPROPERTY(BlueprintReadWrite, Category = "MMO") FString AccountId;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") FGuid CharacterId;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") FString CharacterName;

	UPROPERTY(BlueprintReadWrite, Category = "MMO") FName ZoneId;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") FTransform Transform = FTransform::Identity;

	UPROPERTY(BlueprintReadWrite, Category = "MMO") FMMOAttributeState Attributes;

	/**
	 * Equipped item ids, one entry per equip slot (index = (int)EMMOEquipSlot; None = empty). Restored
	 * by re-equipping each id, which re-folds its stat bonus and rebuilds its visual — never by trusting
	 * a stored MaxHealth (that would double-count against the fold). See UMMOInventoryComponent::RestoreState.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "MMO") TArray<FName> EquippedItemIds;

	/** Bag contents (item ids), order preserved. */
	UPROPERTY(BlueprintReadWrite, Category = "MMO") TArray<FName> BagItemIds;

	/** Active/held quests (id + progress + state), so quest lines survive a logout. */
	UPROPERTY(BlueprintReadWrite, Category = "MMO") TArray<FMMOActiveQuest> Quests;

	/** Talent tree: unspent points + invested rank per line + saved presets. */
	UPROPERTY(BlueprintReadWrite, Category = "MMO") int32 TalentPoints = 0;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") TArray<uint8> TalentRanks;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") TArray<FMMOTalentSpec> TalentSpecs;

	/** Achievements: unlocked flags + counters + active title index (255 = none). */
	UPROPERTY(BlueprintReadWrite, Category = "MMO") TArray<uint8> AchievementsUnlocked;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") int32 AchTotalKills = 0;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") int32 AchQuestsCompleted = 0;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") int32 AchDuelsWon = 0;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") uint8 ActiveTitle = 255;

	/** Guild: persistent id + name + rank (0=Member,1=Officer,2=Leader). */
	UPROPERTY(BlueprintReadWrite, Category = "MMO") FGuid GuildId;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") FString GuildName;
	UPROPERTY(BlueprintReadWrite, Category = "MMO") uint8 GuildRank = 0;

	/**
	 * Standing eye height from the VR calibration step. Body size, not headset model — which is
	 * why it belongs to the character and not in FMMOVRHeadsetProfile.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "MMO") float VRStandingHeight = 0.f;

	// WeaponModule (gold, weapons, ammo, talents) / RTST AttributeTree / quests land here later.
	// They are deliberately absent rather than stubbed: an empty field that looks implemented is
	// worse than one that obviously is not.
};
