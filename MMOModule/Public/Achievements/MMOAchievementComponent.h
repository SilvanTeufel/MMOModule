// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Achievements/MMOAchievementTypes.h"
#include "MMOAchievementComponent.generated.h"

class AMMOPlayerCharacter;

/**
 * Tracks achievements + the title the player wears. Counters come from events (kills via progression,
 * quests via the quest component, duels via the duel component) plus a slow poll for level/gold. Unlocking
 * grants a title; the active title replicates to everyone (nameplates/party frames). Persisted.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOAchievementComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOAchievementComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	// --- Queries ---
	UFUNCTION(BlueprintPure, Category = "MMO|Achievements") bool IsUnlocked(EMMOAchievement A) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Achievements") int32 GetTotalKills() const { return TotalKills; }
	UFUNCTION(BlueprintPure, Category = "MMO|Achievements") int32 GetQuestsCompleted() const { return QuestsCompleted; }
	UFUNCTION(BlueprintPure, Category = "MMO|Achievements") int32 GetDuelsWon() const { return DuelsWon; }
	/** The active title text (e.g. "der Veteran"), or empty. */
	UFUNCTION(BlueprintPure, Category = "MMO|Achievements") FText GetActiveTitle() const;
	/** Newly-unlocked achievement toast text, cleared after a few seconds (HUD reads it). */
	UFUNCTION(BlueprintPure, Category = "MMO|Achievements") FText GetToast() const { return Toast; }

	/** Server: wear the title granted by an unlocked achievement (or Count to clear the title). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Achievements")
	void SetActiveTitle(EMMOAchievement A);

	UFUNCTION(Server, Reliable) void Server_SetActiveTitle(EMMOAchievement A);

	// --- Persistence ---
	void GetSnapshot(TArray<uint8>& OutUnlocked, int32& OutKills, int32& OutQuests, int32& OutDuels, uint8& OutTitle) const;
	void RestoreState(const TArray<uint8>& InUnlocked, int32 InKills, int32 InQuests, int32 InDuels, uint8 InTitle);

private:
	UPROPERTY(Replicated) TArray<uint8> Unlocked;   // 1 per achievement
	UPROPERTY(Replicated) uint8 ActiveTitleIndex = 255; // 255 = none
	UPROPERTY(Replicated) int32 TotalKills = 0;
	UPROPERTY(Replicated) int32 QuestsCompleted = 0;
	UPROPERTY(Replicated) int32 DuelsWon = 0;

	/** Local toast (owner) for the last unlock. */
	UPROPERTY(Replicated) FText Toast;
	float ToastTimer = 0.f;
	float PollTimer = 0.f;

	AMMOPlayerCharacter* GetPlayer() const;
	void EnsureSized();

	void OnKills(int32 Count);
	void OnQuestCompleted(FName QuestId);
	void OnDuelWon(AMMOPlayerCharacter* Winner);

	/** Server: evaluate all criteria and unlock any newly-earned achievements. */
	void Recheck();
	void Unlock(EMMOAchievement A);
};
