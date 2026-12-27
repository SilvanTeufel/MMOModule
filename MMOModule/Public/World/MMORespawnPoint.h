// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MMORespawnPoint.generated.h"

class AMMOPlayerCharacter;

/**
 * Where the dead wake up again: beside the beds of a hospital, or a graveyard. Of all in the level those nearest to the
 * place of death count, and among them one that is free. A level without any uses its player starts. Dungeons and arenas
 * have rules of their own. The arrow is where the player looks.
 */
UCLASS(BlueprintType)
class MMOMODULE_API AMMORespawnPoint : public AActor
{
	GENERATED_BODY()

public:
	AMMORespawnPoint();

	/** Points with the same name belong together, and one of them is chosen. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO") FName Place = TEXT("Hospital");
	/** Not used while something else is wanted, a siege for example. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO") bool bEnabled = true;

	/** Server. Null if the level has none. */
	static const AMMORespawnPoint* Choose(const AMMOPlayerCharacter& Who);
	/** For the middle of a player who stands here. */
	FTransform GetStand() const;
};
