// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/UnitData.h"
#include "MMODungeon.generated.h"

class AUnitBase;
class USphereComponent;
class UStaticMeshComponent;
class AMMOPlayerCharacter;

/**
 * A wave-based dungeon encounter (a lightweight "instance"). A player starts it; the dungeon spawns
 * successive waves of mobs (RTSUnitTemplate's runtime-spawn recipe, same as AMMOMobSpawner), advancing
 * when a wave is cleared, then a boss. Clearing the boss rewards the starter's whole party (gold/XP/item)
 * and resets. True per-party world-instancing needs server travel / separate worlds (out of scope for a
 * single-process MMO layer); this is a self-contained scripted encounter in the shared world.
 *
 * Server-authoritative; progress state replicates for the HUD.
 */
UCLASS()
class MMOMODULE_API AMMODungeon : public AActor
{
	GENERATED_BODY()

public:
	AMMODungeon();

	virtual void BeginPlay() override;

	// --- Config ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") TSubclassOf<AUnitBase> MobClass;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") TSubclassOf<AUnitBase> BossClass;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") int32 MobTeamId = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") int32 NumWaves = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") int32 MobsPerWave = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") float SpawnRadius = 500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") int32 RewardGold = 200;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") int32 RewardXP = 250;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon") FName RewardItemId;
	/** After a victory nobody starts it again for this long, in seconds. Without it a step across the edge brings back the first wave at once. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Dungeon", meta = (ClampMin = "0")) float RestSeconds = 15.f;

	/** Server: begin the run (no-op if already running). Auto-called when a player enters. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Dungeon") void StartDungeon(AMMOPlayerCharacter* Starter);

	// --- Progress (replicated for HUD) ---
	UFUNCTION(BlueprintPure, Category = "MMO|Dungeon") bool IsActive() const { return bActive; }
	UFUNCTION(BlueprintPure, Category = "MMO|Dungeon") int32 GetCurrentWave() const { return CurrentWave; }
	UFUNCTION(BlueprintPure, Category = "MMO|Dungeon") int32 GetTotalWaves() const { return NumWaves; }
	UFUNCTION(BlueprintPure, Category = "MMO|Dungeon") bool IsBossPhase() const { return bBossPhase; }
	UFUNCTION(BlueprintPure, Category = "MMO|Dungeon") int32 GetMobsAlive() const;

protected:
	UFUNCTION()
	void OnTriggerBegin(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& Sweep);

private:
	UPROPERTY(Replicated) bool bActive = false;
	UPROPERTY(Replicated) int32 CurrentWave = 0;
	UPROPERTY(Replicated) bool bBossPhase = false;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Transient) TWeakObjectPtr<AMMOPlayerCharacter> Starter;
	double RestUntil = 0.0;

	/** True once the current phase's mobs have been seen alive; a phase only completes after that + they're gone. */
	bool bPhaseEngaged = false;

	/** Where the encounter's mobs spawn (the starter's location — guaranteed valid ground). */
	FVector EncounterCenter = FVector::ZeroVector;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Dungeon", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> Trigger;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Dungeon", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> Body;

	FTimerHandle PollTimer;

	void SpawnWave(bool bBoss);
	void SpawnOne(TSubclassOf<AUnitBase> Class);
	/** Count living team-MobTeamId mobs within the encounter radius (robust to actor swaps). */
	int32 CountNearbyAliveMobs() const;
	void Poll();
	void Complete();
	void ResetDungeon();
};
