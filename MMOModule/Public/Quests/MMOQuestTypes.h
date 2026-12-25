// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MMOQuestTypes.generated.h"

/** Lifecycle of a quest for one player. */
UENUM(BlueprintType)
enum class EMMOQuestState : uint8
{
	Available,       // offered by a giver, not yet accepted
	Active,          // accepted, objective in progress
	ReadyToTurnIn,   // objective met, waiting for turn-in at the giver
	Completed        // turned in, rewards granted
};

/** What a quest asks you to do. */
UENUM(BlueprintType)
enum class EMMOObjectiveType : uint8
{
	/** Kill Count hostiles (credited by the progression kill-scan). */
	Kill,
	/** Gather Count of CollectItemId in your bag (consumed on turn-in). */
	Collect,
	/** Reach the vendor whose VendorId matches TalkToVendorId. */
	TalkTo,
	/** Escort a spawned NPC to the vendor whose VendorId matches TalkToVendorId (the destination). */
	Escort
};

/**
 * A quest objective. Type selects which field matters: Kill uses Count + EnemyLabel; Collect uses Count +
 * CollectItemId; TalkTo uses TalkToVendorId. Progress is tallied differently per type but always caps at
 * Count (TalkTo is 0/1).
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOQuestObjective
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") EMMOObjectiveType Type = EMMOObjectiveType::Kill;

	/** How many (kills / items). TalkTo ignores this (always 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") int32 Count = 5;

	/** Kill: the enemy noun for the text/generator (does not gate the kill credit). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FText EnemyLabel;

	/** Kill: only mobs with this actor tag count. None = every hostile. Contracts name their mobs this way. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FName KillTag;

	/** Collect: the DT_MMOItems id to gather (and consume on hand-in). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FName CollectItemId;

	/** TalkTo: the AMMOVendor VendorId to reach. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FName TalkToVendorId;
};

/**
 * One quest definition (a DataTable row). Title/Description may be authored by hand OR produced by the
 * quest-text generator (template / LLM) — see UMMOQuestTextService. Theme is a hint for that generator.
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOQuestDef : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FName QuestId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FText Title;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest", meta = (MultiLine = true)) FText Description;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FMMOQuestObjective Objective;

	/** Level of what one meets there; the rank follows from it. 0 = not ranked. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest", meta = (ClampMin = "0")) int32 Level = 0;
	/** Can be taken again once it is turned in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") bool bRepeatable = false;

	// --- Rewards ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Reward") int32 RewardGold = 100;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Reward") int32 RewardXP = 100;
	/** Optional fixed item id (DT_MMOItems) granted on completion. Ignored if RewardItemChoices is set. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Reward") FName RewardItemId;
	/** If non-empty, the player picks ONE of these item ids as the reward on turn-in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Reward") TArray<FName> RewardItemChoices;

	// --- Chaining ---
	/** This quest can only be accepted/offered once RequiredQuestId is completed (None = no gate). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Chain") FName RequiredQuestId;
	/** On turn-in, this quest is automatically accepted next (None = end of chain). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest|Chain") FName NextQuestId;

	/** Free-text theme hint for the text generator, e.g. "Wald, Wölfe, Räuber". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Quest") FText Theme;

	bool IsValid() const { return !QuestId.IsNone(); }
};

/** Per-player runtime state of an accepted quest (replicated to the owner). */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOActiveQuest
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Quest") FName QuestId;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") int32 Progress = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Quest") EMMOQuestState State = EMMOQuestState::Active;
	/** VendorId of the giver, so the HUD can point a turn-in marker back at it. */
	UPROPERTY(BlueprintReadOnly, Category = "Quest") FName GiverVendorId;
};

/** Everything the text generator needs to write a title + description for a quest. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOQuestGenContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Quest") FName QuestId;
	UPROPERTY(BlueprintReadWrite, Category = "Quest") EMMOObjectiveType ObjectiveType = EMMOObjectiveType::Kill;
	UPROPERTY(BlueprintReadWrite, Category = "Quest") int32 KillCount = 5;
	/** The universal target noun: the enemy (Kill), the item (Collect) or the NPC (TalkTo). */
	UPROPERTY(BlueprintReadWrite, Category = "Quest") FString EnemyLabel;
	UPROPERTY(BlueprintReadWrite, Category = "Quest") FString Theme;
	UPROPERTY(BlueprintReadWrite, Category = "Quest") FString ZoneName;
	UPROPERTY(BlueprintReadWrite, Category = "Quest") int32 RewardGold = 0;
};
