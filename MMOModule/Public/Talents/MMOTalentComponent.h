// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Talents/MMOTalentTypes.h"
#include "MMOTalentComponent.generated.h"

class AMMOPlayerCharacter;

/**
 * The MMO talent tree, bound to the character's leveling. UMMOProgressionComponent grants a point per
 * level into AvailablePoints; the player spends them into five talent lines. Vitality/Wisdom fold into
 * the character's DefaultMaxHealth/Mana (so, like items and level-ups, they survive death); Strength/
 * Haste are read at cast time by the ability system; Regeneration is applied in the character's Tick.
 *
 * It also mirrors AvailablePoints into the RTST ALevelUnit::LevelData.TalentPoints field, so the existing
 * RTST leveling data stays consistent (that is the "binding" to the base template's talent data).
 *
 * Server-authoritative; ranks + points replicate to the owner for the HUD; persisted via the save.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOTalentComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOTalentComponent();

	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Max points per talent line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Talents")
	int32 MaxRankPerTalent = 5;

	/** Server: add spendable talent points (called by progression on level-up). */
	void GrantPoints(int32 Count);

	/** Server: spend one point into a talent line. Returns false if none left or the line is maxed. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Talents")
	bool InvestTalent(EMMOTalent Talent);

	/** Server: refund every spent point and clear all ranks. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Talents")
	void ResetTalents();

	UFUNCTION(Server, Reliable) void Server_InvestTalent(EMMOTalent Talent);
	UFUNCTION(Server, Reliable) void Server_ResetTalents();

	// --- Presets / specs ---
	/** Number of preset slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Talents")
	int32 NumSpecSlots = 3;

	/** Server: capture the current ranks into a preset slot. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Talents")
	void SaveSpecToSlot(int32 Slot);

	/**
	 * Server: reset, then re-invest to match a saved preset (needs enough total points, which a reset
	 * always provides for a build earned at this level). No-op for an empty slot.
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Talents")
	bool ApplySpecSlot(int32 Slot);

	UFUNCTION(Server, Reliable) void Server_SaveSpecToSlot(int32 Slot);
	UFUNCTION(Server, Reliable) void Server_ApplySpecSlot(int32 Slot);

	UFUNCTION(BlueprintPure, Category = "MMO|Talents") bool IsSpecSlotSet(int32 Slot) const;

	// --- Queries (HUD + ability system) ---
	UFUNCTION(BlueprintPure, Category = "MMO|Talents") int32 GetAvailablePoints() const { return AvailablePoints; }
	UFUNCTION(BlueprintPure, Category = "MMO|Talents") int32 GetRank(EMMOTalent Talent) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Talents") bool CanInvest(EMMOTalent Talent) const;

	/** Ability damage multiplier from Strength (1.0 = none). */
	UFUNCTION(BlueprintPure, Category = "MMO|Talents") float GetAbilityDamageMultiplier() const;
	/** Cooldown/GCD multiplier from Haste (<= 1.0). */
	UFUNCTION(BlueprintPure, Category = "MMO|Talents") float GetCooldownMultiplier() const;
	/** Bonus health regen per second from Regeneration. */
	UFUNCTION(BlueprintPure, Category = "MMO|Talents") float GetBonusHealthRegen() const;

	// --- Persistence ---
	TArray<uint8> GetRanksSnapshot() const { return Ranks; }
	int32 GetAvailablePointsSnapshot() const { return AvailablePoints; }
	TArray<FMMOTalentSpec> GetSpecsSnapshot() const { return Specs; }
	/** Server: restore points + ranks (+ presets) from a save and re-apply the folds. */
	void RestoreTalents(int32 InPoints, const TArray<uint8>& InRanks, const TArray<FMMOTalentSpec>& InSpecs);

private:
	/** Spendable points. */
	UPROPERTY(Replicated) int32 AvailablePoints = 0;

	/** Invested rank per talent line (index = (int)EMMOTalent). */
	UPROPERTY(Replicated) TArray<uint8> Ranks;

	/** Saved presets (owner only). */
	UPROPERTY(Replicated) TArray<FMMOTalentSpec> Specs;

	/** Talent's current contribution to Default* (so re-apply/reset is idempotent, like the progression fold). */
	float HealthFolded = 0.f;
	float ManaFolded = 0.f;

	void EnsureSized();
	AMMOPlayerCharacter* GetPlayer() const;

	/** Recompute the Vitality/Wisdom fold into DefaultMaxHealth/Mana and push to attributes. */
	void ApplyStatFold();

	/** Mirror AvailablePoints/spent into the RTST LevelData.TalentPoints/UsedTalentPoints fields. */
	void SyncToLevelData();
};
