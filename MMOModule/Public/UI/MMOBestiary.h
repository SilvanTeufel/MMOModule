// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MMOBestiary.generated.h"

class UTexture2D;

UENUM(BlueprintType)
enum class EMMOMobRank : uint8 { Normal, Elite, Boss };

/** What the target frame says about a kind of monster. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOMobInfo
{
	GENERATED_BODY()

	/** Empty: the name of the unit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob") FText Name;
	/** "Beast", "Humanoid" ... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob") FText Kind;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob") EMMOMobRank Rank = EMMOMobRank::Normal;
	/** Without one the unit's own UnitIcon is used, and without that the symbol. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob") TObjectPtr<UTexture2D> Portrait;
	/** Index in the symbol sheet, see EMMOIcon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob") uint8 Symbol = 38;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob") FLinearColor Color = FLinearColor(0.95f, 0.3f, 0.2f);
};

/** Names, kinds and portraits of all monsters. An entry also covers the classes derived from its class. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOBestiary : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mobs") TMap<TSoftClassPtr<AActor>, FMMOMobInfo> Mobs;

	const FMMOMobInfo* Find(const AActor* Unit) const;
};
