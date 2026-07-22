// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Quests/MMOQuestTypes.h"
#include "MMOQuestComponent.generated.h"

class UDataTable;
class AMMOPlayerCharacter;

/** Server: fires when a quest is turned in (completed). Achievements listen. */
DECLARE_MULTICAST_DELEGATE_OneParam(FMMOOnQuestCompleted, FName /*QuestId*/);

/**
 * Per-player quest log. Server-authoritative: accepting, kill-progress and reward granting all run on the
 * server; the active quest list replicates to the owner for the HUD. Progress comes from the progression
 * component's OnKillsCredited delegate — one kill-scan feeds XP, gold and quests alike.
 *
 * Quest TEXT (title/description) is cosmetic and resolved on the owning client through UMMOQuestTextService
 * (template or LLM): baked text on the def is used as-is, otherwise it is generated and cached.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOQuestComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOQuestComponent();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Definitions table (FMMOQuestDef rows). Defaulted from the character ctor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Quest")
	TObjectPtr<UDataTable> QuestTable;

	// --- Server API ---
	/** Accept a quest (must be offered by the vendor in range, prerequisite met, and not already held). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest")
	bool AcceptQuest(FName QuestId);

	/**
	 * Turn in a ReadyToTurnIn quest at the vendor in range: grants gold/XP and the reward item, consumes
	 * Collect items, marks Completed and auto-accepts NextQuestId. RewardChoice picks from RewardItemChoices
	 * (ignored / use -1 when the quest has a single fixed RewardItemId).
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest")
	bool TurnInQuest(FName QuestId, int32 RewardChoice = -1);

	/** True if a quest may currently be offered/accepted (prerequisite completed, not already held). */
	UFUNCTION(BlueprintPure, Category = "MMO|Quest")
	bool IsQuestAvailable(FName QuestId) const;

	/** Called (server) when the player reaches a vendor — completes matching TalkTo objectives. */
	void OnReachedVendor(class AMMOVendor* Vendor);

	/** Called by an AMMOEscortNpc when it reaches its destination / dies (server). */
	void OnEscortArrived(FName QuestId);
	void OnEscortFailed(FName QuestId);

	/** Server: advance every active Kill objective by Count (own kills OR shared from a party-mate). */
	void AdvanceKillQuests(int32 Count);

	/** Fires (server) when a quest is completed via turn-in. */
	FMMOOnQuestCompleted OnQuestCompleted;

	// --- Persistence ---
	/** Snapshot the active quests (for the save). */
	TArray<FMMOActiveQuest> GetActiveQuestsSnapshot() const { return ActiveQuests; }

	/** Restore active quests from a save (server): re-evaluates collect objectives + respawns escorts. */
	void RestoreQuests(const TArray<FMMOActiveQuest>& InQuests);

	// --- Client -> server request RPCs (HUD) ---
	UFUNCTION(Server, Reliable) void Server_AcceptQuest(FName QuestId);
	UFUNCTION(Server, Reliable) void Server_TurnInQuest(FName QuestId, int32 RewardChoice);

	// --- Queries (HUD) ---
	UFUNCTION(BlueprintPure, Category = "MMO|Quest") int32 GetActiveQuestCount() const { return ActiveQuests.Num(); }
	UFUNCTION(BlueprintPure, Category = "MMO|Quest") FMMOActiveQuest GetActiveQuestAt(int32 Index) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Quest") bool HasQuest(FName QuestId) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Quest") EMMOQuestState GetQuestState(FName QuestId) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Quest") int32 GetQuestProgress(FName QuestId) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Quest") FMMOQuestDef GetQuestDef(FName QuestId) const;

	/** Title/Description for the HUD: baked def text if present, else generated+cached (template/LLM). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest") FText GetQuestTitle(FName QuestId);
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest") FText GetQuestDescription(FName QuestId);

	/** Build the generation context for a quest (also used by the editor bake button). */
	FMMOQuestGenContext MakeGenContext(const FMMOQuestDef& Def) const;

	/**
	 * World actor a HUD marker should point at for this quest, or null if it has no fixed location:
	 * a ReadyToTurnIn quest points at its giver; an active TalkTo/Escort points at the destination
	 * vendor (or the live escort NPC). Kill/Collect have no world target.
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest")
	AActor* GetQuestMarkerTarget(const FMMOActiveQuest& Q) const;

	/** Testing hook: credit kills toward active quests without needing real mob deaths (server). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest|Debug")
	void MMO_DebugCreditKills(int32 Count);

	/** Testing hook: force an escort quest to register arrival (server). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest|Debug")
	void MMO_DebugForceEscortArrive(FName QuestId) { OnEscortArrived(QuestId); }

	/** Number of live escort NPCs (for tests/HUD). */
	UFUNCTION(BlueprintPure, Category = "MMO|Quest")
	int32 GetEscortNpcCount() const { return EscortNpcs.Num(); }

private:
	/** Replicated to the owner; the HUD reads it. */
	UPROPERTY(Replicated)
	TArray<FMMOActiveQuest> ActiveQuests;

	FMMOActiveQuest* FindQuest(FName QuestId);
	const FMMOActiveQuest* FindQuest(FName QuestId) const;

	/** Add a quest to the log, optionally bypassing the vendor-offer gate (used by chaining). */
	bool AcceptQuestInternal(FName QuestId, bool bBypassVendor);

	/** True if the quest is Completed (for prerequisite checks). */
	bool IsQuestCompleted(FName QuestId) const;

	/** Server: bound to the progression kill delegate; advances active kill objectives. */
	void HandleKillsCredited(int32 Count);

	/** Server: bound to the inventory bag-changed delegate; recomputes Collect objective progress. */
	void RefreshCollectObjectives();

	/** Flip a quest to ReadyToTurnIn if its progress meets the goal. */
	void MaybeComplete(FMMOActiveQuest& Q, const FMMOQuestDef& Def);

	/** Kick off text generation for a quest if we don't already have baked or cached text. */
	void EnsureText(FName QuestId);

	AMMOPlayerCharacter* GetPlayer() const;

	/** Find a placed vendor by its VendorId (escort destination + HUD markers). */
	class AMMOVendor* FindVendorById(FName VendorId) const;

	/** Spawn + start an escort NPC for an active Escort quest (server). */
	void StartEscort(FName QuestId);

	/** Destroy the escort NPC tracked for a quest, if any. */
	void ClearEscort(FName QuestId);

	/** Live escort NPCs by quest id (server only). */
	UPROPERTY(Transient)
	TMap<FName, TObjectPtr<class AMMOEscortNpc>> EscortNpcs;

	/** Client-side generated text cache (QuestId -> text). */
	TMap<FName, FText> CachedTitles;
	TMap<FName, FText> CachedDescriptions;
	/** Guards against firing duplicate generation requests. */
	TSet<FName> TextRequested;
};
