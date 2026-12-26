// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "Inventory/MMOSupplyComponent.h"
#include "MMOProfessionTypes.generated.h"

/** Each one is two trades in one: what it gathers and what it makes of it. A character has at most one. */
UENUM(BlueprintType)
enum class EMMOProfession : uint8
{
	None,
	/** Gathers herbs, brews potions. */
	Alchemist,
	/** The other three fell trees and mine ore. */
	Armorer,
	Weaponsmith,
	Jeweler,
	Count UMETA(Hidden)
};

/** What somebody is busy with. */
UENUM(BlueprintType)
enum class EMMOWork : uint8
{
	None,
	Chop,
	Mine,
	Herb,
	/** At the anvil. */
	Craft,
	/** At the cauldron. */
	Brew
};

/** One thing that can be made. Row name = id. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMORecipe : public FTableRowBase
{
	GENERATED_BODY()

	/** Row of the item table. None together with potions: they go to the two potion slots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe") FName Result;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe", meta = (ClampMin = "0")) int32 HealPotions = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe", meta = (ClampMin = "0")) int32 ManaPotions = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe", meta = (ClampMin = "1")) int32 Count = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe") EMMOProfession Profession = EMMOProfession::Alchemist;
	/** Skill it takes. It teaches until the own skill is 30 above that. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe", meta = (ClampMin = "0", ClampMax = "100")) int32 Skill = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe") TArray<FMMOSupply> Materials;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Recipe", meta = (ClampMin = "0.5", Units = "s")) float Seconds = 3.f;
};

/** What a number of worn pieces of one set gives. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOSetBonus
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set", meta = (ClampMin = "1", ClampMax = "8")) int32 Pieces = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set") float Health = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set") float Mana = 0.f;
	/** Share of additional damage and healing. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set") float Power = 0.f;
};

/** A set of equipment. Row name = FMMOItemDef::SetId. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOItemSet : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set", meta = (ClampMin = "1")) int32 Tier = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set") FLinearColor Color = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Set") TArray<FMMOSetBonus> Bonuses;
};

/** What a player is doing at a tree, a vein, a herb or the workbench. */
USTRUCT()
struct FMMOWorkState
{
	GENERATED_BODY()

	UPROPERTY() EMMOWork Kind = EMMOWork::None;
	UPROPERTY() TObjectPtr<class AMMOResourceNode> Node;
	UPROPERTY() FName Recipe;
	/** Server time. */
	UPROPERTY() float Start = 0.f;
	UPROPERTY() float End = 0.f;
};

/** Names and rules that belong to a profession. */
namespace MMOProfessions
{
	MMOMODULE_API FText Name(EMMOProfession Profession);
	MMOMODULE_API FText About(EMMOProfession Profession);
	inline bool IsMaking(EMMOWork Work) { return Work == EMMOWork::Craft || Work == EMMOWork::Brew; }
	MMOMODULE_API bool CanDo(EMMOProfession Profession, EMMOWork Work);
}
