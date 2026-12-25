// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Instances/MMOInstance.h"
#include "MMODungeonInstance.generated.h"

/** Enemies that stand together in a dungeon. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMODungeonGroup
{
	GENERATED_BODY()

	/** Relative to the instance. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Group", meta = (MakeEditWidget)) FVector Location = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Group") TSubclassOf<AUnitBase> Class;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Group", meta = (ClampMin = "1")) int32 Num = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Group", meta = (Units = "cm")) float Radius = 250.f;
	/** The dungeon is won when every boss is dead. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Group") bool bBoss = false;
};

/**
 * A dungeon for one party, or for a player alone. The party is the key: members who arrive later join the running
 * copy, everybody else gets another one, and whoever leaves the party has to leave the dungeon.
 */
UCLASS()
class MMOMODULE_API AMMODungeonInstance : public AMMOInstance
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dungeon") TArray<FMMODungeonGroup> Groups;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dungeon") int32 MaxPlayers = 5;
	/** Of the mobs. The boss is two levels above. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dungeon", meta = (ClampMin = "1")) int32 MobLevel = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dungeon") int32 RewardGold = 250;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dungeon") int32 RewardXP = 400;
	/** Everybody gets one of these, chosen at random. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dungeon") TArray<FName> RewardItems;
	/** After the victory, before everybody is taken out. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Dungeon") float CloseAfterSeconds = 120.f;

	/** Groups that still stand, without the bosses. */
	int32 GetGroupsLeft() const { return GroupsLeft; }
	bool IsWon() const { return bWon; }
	/** Whether this copy belongs to the player's party. */
	bool IsFor(const AMMOPlayerCharacter& Player) const;

protected:
	virtual void Step(float Seconds) override;
	virtual void OnTaken() override;
	virtual void OnReleased() override;
	virtual bool MayStay(const AMMOPlayerCharacter& Player) const override;

private:
	friend class UMMOInstanceSubsystem;
	UPROPERTY(Replicated) int32 GroupsLeft = 0;
	UPROPERTY(Replicated) bool bWon = false;
	FGuid PartyId;
	TWeakObjectPtr<AMMOPlayerCharacter> Alone;
	bool bEngaged = false;
	float Age = 0.f, WonFor = 0.f;
};
