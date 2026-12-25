// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "MMOMap.generated.h"

class UTexture;
class UTexture2D;

/** A name on the map. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOMapLabel
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map") FText Text;
	/** Relative to the map actor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map", meta = (MakeEditWidget)) FVector Location = FVector::ZeroVector;
	/** Index in the symbol sheet, see EMMOIcon; 255 = none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map") uint8 Symbol = 255;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map") FLinearColor Color = FLinearColor(0.95f, 0.88f, 0.7f);
};

/**
 * What the map and the minimap show of a level. The picture comes from the topography of RTSUnitTemplate's minimap: play
 * the level once and type MMO.Map.Export, import the written file and set it as Picture. Without a picture the interface
 * takes the texture of an AMinimapActor in the level, if there is one, which is made anew at every start.
 */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOMap : public AInfo
{
	GENERATED_BODY()

public:
	AMMOMap();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map") FText DisplayName;
	/** Half the edge of the square it covers, around the actor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map", meta = (ClampMin = "100", Units = "cm")) float HalfSize = 20000.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map") TObjectPtr<UTexture2D> Picture;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Map") TArray<FMMOMapLabel> Labels;

	static const AMMOMap* Get(const UWorld* World);
	/** Picture and bounds of the level, whatever they come from. */
	static bool Find(const UWorld* World, UTexture*& OutPicture, FBox2D& OutBounds);
};
