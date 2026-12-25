// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOProgressionComponent.generated.h"

class AUnitBase;

/** Broadcast on the server when the kill-scan credits one or more hostile kills. Quests listen to this. */
DECLARE_MULTICAST_DELEGATE_OneParam(FMMOOnKillsCredited, int32 /*Count*/);

/**
 * Player XP / level progression.
 *
 * Lives on the MMO player character. A player gets credit for a hostile they attacked themselves: every
 * attack path calls MarkEngaged, and when a marked unit dies its XP, gold, quest progress and loot follow.
 * Several attackers each get credit. Party members who did not fight share XP and quest progress; a party
 * gets one drop per kill. Level ups raise the player's DefaultMaxHealth/DefaultMaxMana (so the respawn and
 * startup init, which both re-apply those, keep the gains) and heal to full. Level/XP replicate for the HUD.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOProgressionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOProgressionComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Add XP (server); rolls over into level-ups. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Progression")
	void GrantXP(int32 Amount);

	/**
	 * Server: restore Level/XP from a save and re-fold the accumulated level-up bonuses onto the
	 * character's Default* (matching what the level-ups themselves did). Meant to run ONCE at load,
	 * before any in-session XP — it adds gains onto the current Default*, so a second call would
	 * double-count.
	 */
	void RestoreState(int32 InLevel, int32 InXP);

	UPROPERTY(ReplicatedUsing = OnRep_Progress, BlueprintReadOnly, Category = "MMO|Progression") int32 Level = 1;
	UPROPERTY(ReplicatedUsing = OnRep_Progress, BlueprintReadOnly, Category = "MMO|Progression") int32 CurrentXP = 0;
	UPROPERTY(ReplicatedUsing = OnRep_Progress, BlueprintReadOnly, Category = "MMO|Progression") int32 XPToNext = 100;

	// --- Tuning ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") int32 XPPerKill = 25;
	/** Gold awarded per credited kill (into the player's WeaponComponent wallet). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") int32 GoldPerKill = 15;
	/** Talent points granted per level gained (into the talent component). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") int32 TalentPointsPerLevel = 1;
	/** Party members within this range of a credited kill also get XP. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") float SharedXPRange = 4000.f;
	/** Fraction of the kill XP each nearby party member receives. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") float SharedXPFraction = 1.f;

	/** Server: this player attacked Unit. Call it before the damage lands. */
	void MarkEngaged(AUnitBase* Unit);
	bool HasEngaged(const AUnitBase* Unit) const;

	/** Server: XP for party members within SharedXPRange. With a Victim, those who fought it themselves are left out. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Progression")
	void ShareXPWithParty(int32 KillXP, const AUnitBase* Victim = nullptr);

	/** Server: kill quest progress for the whole party. With a Victim, those who fought it themselves are left out. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Progression")
	void ShareQuestKillsWithParty(int32 Count, const AUnitBase* Victim = nullptr);

	/** A victim must die within this time after the player's last attack on it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") float KillCreditSeconds = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") float HealthPerLevel = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Progression") float ManaPerLevel = 10.f;

	UFUNCTION()
	void OnRep_Progress();

	/** Server-side: fires with the number of kills each time the scan credits some. */
	FMMOOnKillsCredited OnKillsCredited;

private:
	/** XP needed to go from InLevel to InLevel+1. */
	int32 XPForLevel(int32 InLevel) const;

	/** Find engaged units that died since the last scan. */
	void ScanKills();
	void CreditKill(const AUnitBase* Victim);

	float ScanTimer = 0.f;

	/**
	 * The level whose worth of bonuses is currently folded into the character's Default*. Kept in sync
	 * by GrantXP and RestoreState so a restore folds only the DELTA — that makes RestoreState idempotent
	 * (a second call, or a reset-then-reload, never double-counts the health/mana gains).
	 */
	int32 FoldedLevel = 1;

	struct FEngagement { double Time = 0.0; bool bCredited = false; };
	TMap<TWeakObjectPtr<AUnitBase>, FEngagement> Engaged;
};
