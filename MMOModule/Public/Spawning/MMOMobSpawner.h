// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/UnitData.h"
#include "MMOMobSpawner.generated.h"

class AUnitBase;

/**
 * Placeable mob spawner for the MMO zone.
 *
 * Spawns and maintains a population of RTSUnitTemplate units (the mobs), respawning them as they die
 * so a zone stays populated. It follows RTSUnitTemplate's own runtime-spawn recipe exactly (the one
 * AUnitSpawnPlatform uses): deferred spawn -> set team/state -> FinishSpawning (runs the unit BP's
 * BeginPlay, which builds the Mass entity) -> InitializeAttributes -> the game mode assigns the
 * network UnitIndex and registers it -> schedule the nav update. All of that is RTSUnitTemplate public
 * API, so nothing in that plugin is modified — this lives entirely in MMOModule.
 *
 * Server-authoritative: mobs only spawn on the authority; clients receive them by replication.
 */
UCLASS()
class MMOMODULE_API AMMOMobSpawner : public AActor
{
	GENERATED_BODY()

public:
	AMMOMobSpawner();

	virtual void BeginPlay() override;

	/** The unit Blueprint to spawn. Defaults to RTSUnitTemplate's BP_UnitBase. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	TSubclassOf<AUnitBase> MobClass;

	/** Team for spawned mobs (enemy of the player's team 1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	int32 MobTeamId = 2;

	/** How many mobs to keep alive at once. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	int32 MaxAlive = 3;

	/** Seconds between top-up passes that refill dead mobs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	float RespawnInterval = 6.f;

	/** Mobs spawn within this XY radius of the spawner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	float SpawnRadius = 400.f;

	/** Height above the spawner to spawn at (collision adjust drops them to the ground). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	float SpawnZOffset = 120.f;

	/** Farther than this from the spawner a mob gives up the chase and returns. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn", meta = (ClampMin = "0", Units = "cm"))
	float LeashRadius = 2000.f;

	/** State the mob starts in. Patrol lets its detection/aggro acquire the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	TEnumAsByte<UnitData::EState> InitialState = UnitData::Patrol;

	/**
	 * Server: spawn one mob as a full RTS/Mass unit at Location. This is the one place the runtime-spawn
	 * recipe lives (deferred spawn, team/state, attributes, UnitIndex); returns null off-authority or when
	 * the game mode is not an ARTSGameModeBase.
	 */
	static AUnitBase* SpawnMob(UWorld* World, TSubclassOf<AUnitBase> Class, const FVector& Location, int32 TeamId,
		TEnumAsByte<UnitData::EState> State = UnitData::Patrol, float LeashRadius = 0.f, const FVector& Home = FVector::ZeroVector);

	/** Mobs are out. False while no player is near, see UMMOModuleSettings::MobSleepRadius. */
	bool IsAwake() const { return bAwake; }
	int32 GetNumAlive() const;
	const TArray<TWeakObjectPtr<AUnitBase>>& GetMobs() const { return Spawned; }

private:
	/** Prune dead/invalid entries, then refill the camp. */
	void TopUp();

	/** Twice a second: is a player near enough to need this camp? */
	void CheckPlayers();
	/** Sets out one mob per frame, so a camp never costs a hitch. */
	void Refill();
	bool IsPlayerNear(const FVector& Location, float Distance) const;

	/** Spawn one mob via the RTS recipe. Returns the unit, or null on failure. */
	AUnitBase* SpawnOne();

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AUnitBase>> Spawned;

	FTimerHandle TopUpTimer;
	FTimerHandle CheckTimer;
	FTimerHandle RefillTimer;
	bool bAwake = false;
	float LonelySeconds = 0.f;
};
