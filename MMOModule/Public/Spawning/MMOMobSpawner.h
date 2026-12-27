// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Core/UnitData.h"
#include "MMOMobSpawner.generated.h"

class AUnitBase;
class AWaypoint;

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

	/** Health, damage and what they teach follow from it, and so does the rank of the contract. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn", meta = (ClampMin = "1", ClampMax = "60"))
	int32 MobLevel = 1;

	/** Hard ones: a contract asks for one or two of them and pays more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Contract") bool bElite = false;

	/** Spawners with the same area belong together: the quest board offers one contract per area and kind of mob. None = no contract. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Contract") FName AreaId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Contract") FText AreaName;
	/** Several of them, as the board writes it. Empty = the name of the class. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Contract") FText MobName;

	/** How many mobs to keep alive at once. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	int32 MaxAlive = 3;

	/** Seconds between top-up passes that refill dead mobs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	float RespawnInterval = 6.f;

	/** Mobs spawn within this XY radius of the spawner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	float SpawnRadius = 400.f;

	/** Mobs keep at least this distance from each other when they appear, as far as the radius allows. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn", meta = (ClampMin = "0", Units = "cm"))
	float MinSpacing = 350.f;

	/**
	 * From how far away a mob notices a player. Smaller than the spacing, and single ones can be pulled out of a camp.
	 * 0 = whatever its Blueprint says.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn", meta = (ClampMin = "0", Units = "cm"))
	float AggroRadius = 900.f;

	/** Others of the camp this near join in when one of them is attacked. 0 = everybody for himself. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn", meta = (ClampMin = "0", Units = "cm"))
	float HelpRadius = 600.f;

	/** Height above the spawner to spawn at (collision adjust drops them to the ground). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	float SpawnZOffset = 120.f;

	/** The group wanders around a waypoint instead of standing in its camp. Radius and pauses: Project Settings, MMO Module, Mobs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Patrol") bool bPatrol = true;
	/** Where. Empty = a waypoint of its own at the spawner. */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "MMO|Patrol", meta = (EditCondition = "bPatrol")) TObjectPtr<AWaypoint> Waypoint;

	/** Farther than this from where it was lured away a mob gives up the chase and returns. 0 = never. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn", meta = (ClampMin = "0", Units = "cm"))
	float LeashRadius = 2000.f;

	/** State the mob starts in without a patrol. Patrol lets its detection/aggro acquire the player. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Spawn")
	TEnumAsByte<UnitData::EState> InitialState = UnitData::Patrol;

	/**
	 * Server: spawn one mob as a full RTS/Mass unit at Location. This is the one place the runtime-spawn
	 * recipe lives (deferred spawn, team/state, attributes, UnitIndex); returns null off-authority or when
	 * the game mode is not an ARTSGameModeBase.
	 */
	static AUnitBase* SpawnMob(UWorld* World, TSubclassOf<AUnitBase> Class, const FVector& Location, int32 TeamId,
		TEnumAsByte<UnitData::EState> State = UnitData::Patrol, float LeashRadius = 0.f, const FVector& Home = FVector::ZeroVector, float AggroRadius = 0.f, int32 Level = 1, AWaypoint* Around = nullptr);

	/** Mobs are out. False while no player is near, see UMMOModuleSettings::MobSleepRadius. */
	bool IsAwake() const { return bAwake; }
	int32 GetNumAlive() const;
	const TArray<TWeakObjectPtr<AUnitBase>>& GetMobs() const { return Spawned; }
	/** Server: how far the group wanders from its waypoint, 0 without one. */
	float GetPatrolRadius() const;

private:
	/** Prune dead/invalid entries, then refill the camp. */
	void TopUp();

	/** The waypoint of the group, on the navmesh. */
	void MakeWaypoint();
	/** Twice a second: is a player near enough to need this camp? */
	void CheckPlayers();
	/** Sets out one mob per frame, so a camp never costs a hitch. */
	void Refill();
	bool IsPlayerNear(const FVector& Location, float Distance) const;

	/** Spawn one mob via the RTS recipe. Returns the unit, or null on failure. */
	AUnitBase* SpawnOne();
	/** On the navmesh and away from the others. */
	FVector FindSpot() const;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<AUnitBase>> Spawned;

	FTimerHandle TopUpTimer;
	FTimerHandle CheckTimer;
	FTimerHandle RefillTimer;
	bool bAwake = false;
	float LonelySeconds = 0.f;
};
