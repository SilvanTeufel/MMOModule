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

	/** State the mob starts in. Patrol lets its detection/aggro acquire the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	TEnumAsByte<UnitData::EState> InitialState = UnitData::Patrol;

private:
	/** Prune dead/invalid entries, then spawn until MaxAlive. */
	void TopUp();

	/** Spawn one mob via the RTS recipe. Returns the unit, or null on failure. */
	AUnitBase* SpawnOne();

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AUnitBase>> Spawned;

	FTimerHandle TopUpTimer;
};
