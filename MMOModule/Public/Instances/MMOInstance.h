// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "GameFramework/Actor.h"
#include "MMOInstance.generated.h"


/**
 * A closed-off copy of a place that belongs to one group of players: a layer of its own inside the zone.
 *
 * Copies stand far apart from each other and from the open world, outside of everybody's relevancy radius, and
 * UMMOReplicationGraph never shows members and outsiders to each other. Place as many copies in the map as groups may
 * play at the same time; UMMOInstanceSubsystem hands them out and takes them back when they are empty.
 */
UCLASS(Abstract, Blueprintable)
class MMOMODULE_API AMMOInstance : public AActor
{
	GENERATED_BODY()

public:
	AMMOInstance();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** What portals and queues ask for. Copies of the same place share it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Instance") FName Kind;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Instance") FText DisplayName;
	/** Where members appear, relative to this actor. One for each team. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Instance", meta = (MakeEditWidget)) TArray<FTransform> Entries;
	/** Whoever gets farther away than this is no longer inside. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Instance", meta = (Units = "cm")) float Extent = 9000.f;

	bool IsFree() const { return !bTaken; }
	const TArray<TObjectPtr<AMMOPlayerCharacter>>& GetMembers() const { return Members; }

	/** Server. Remembers where the player stood and puts them inside. */
	void Enter(AMMOPlayerCharacter& Player, int32 Team);
	/** Server. Back to where they came from. */
	void Leave(AMMOPlayerCharacter& Player);

	/** The place for this player to appear, also after a death. */
	FTransform GetEntry(const AMMOPlayerCharacter& Player) const;
	/** Whether the two are enemies in here although they belong to the same side of the world. */
	virtual bool AreFoes(const AMMOPlayerCharacter& A, const AMMOPlayerCharacter& B) const { return false; }
	/** Server. Seconds until the player stands again; negative: not before this instance says so. */
	virtual float OnMemberDied(AMMOPlayerCharacter& Player) { return 5.f; }

protected:
	/** Server, twice a second while taken. */
	virtual void Step(float Seconds) {}
	virtual void OnTaken() {}
	/** Server: the last one has left. Clean up for the next group. */
	virtual void OnReleased() {}
	virtual bool MayStay(const AMMOPlayerCharacter& Player) const { return true; }

	void SpawnMobs(TSubclassOf<AUnitBase> Class, const FVector& Around, int32 Num, float Radius, float Aggro, FName Tag, int32 Level = 1);
	int32 CountMobs(FName Tag) const;
	void RemoveMobs();

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Instance") TObjectPtr<USceneComponent> Root;
	UPROPERTY(Replicated) TArray<TObjectPtr<AMMOPlayerCharacter>> Members;

private:
	friend class UMMOInstanceSubsystem;
	void Poll();
	void Expel(AMMOPlayerCharacter& Player);

	UPROPERTY(Replicated) bool bTaken = false;
	TArray<TWeakObjectPtr<AUnitBase>> Mobs;
	FTimerHandle PollTimer;
};
