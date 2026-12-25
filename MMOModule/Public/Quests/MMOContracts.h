// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Quests/MMOQuestTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "MMOContracts.generated.h"

class AMMOMobSpawner;

/** How dangerous a contract is. It follows from the level of the mobs alone. */
UENUM(BlueprintType)
enum class EMMOQuestRank : uint8 { F, E, D, C, B, A, S };

/** One kind of mob in one area. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOContract
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Contract") FName Id;
	UPROPERTY(BlueprintReadOnly, Category = "Contract") FText Area;
	UPROPERTY(BlueprintReadOnly, Category = "Contract") FText Mob;
	UPROPERTY(BlueprintReadOnly, Category = "Contract") int32 MinLevel = 1;
	UPROPERTY(BlueprintReadOnly, Category = "Contract") int32 MaxLevel = 1;
	/** How many live there at a time. */
	UPROPERTY(BlueprintReadOnly, Category = "Contract") int32 Population = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Contract") bool bElite = false;

	int32 GetLevel() const { return (MinLevel + MaxLevel + 1) / 2; }
};

/**
 * The work of the quest board. Nobody writes these quests: for every area and kind of mob that the spawners of the map
 * bring to life there is one, with a rank and a reward after the level of those mobs. Move a camp or change its level,
 * and the board changes with it. The spawners are part of the level, so server and clients come to the same list
 * without sending it.
 */
UCLASS()
class MMOMODULE_API UMMOContractSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	/** A player may take contracts this far above the own level. */
	static constexpr int32 LevelsAbove = 3;
	static constexpr int32 MaxActive = 5;

	static UMMOContractSubsystem* Get(const UObject* Context);
	/** By level. */
	const TArray<FMMOContract>& GetAll();
	const FMMOContract* Find(FName Id);
	/** The contract as a quest like any other. */
	bool MakeQuest(FName Id, FMMOQuestDef& Out);
	/** Where to go: the spawner of this contract next to a place. */
	AMMOMobSpawner* FindNearest(FName Id, const FVector& Location) const;

	/** What the mobs of a spawner count for; None without an area. */
	static FName IdOf(const AMMOMobSpawner& Spawner);
	static bool IsContract(FName Id);
	static EMMOQuestRank RankOf(int32 Level);
	static FString RankName(EMMOQuestRank Rank);
	static FLinearColor RankColor(EMMOQuestRank Rank);

private:
	TArray<FMMOContract> All;
	double BuiltAt = -1000.0;
};
