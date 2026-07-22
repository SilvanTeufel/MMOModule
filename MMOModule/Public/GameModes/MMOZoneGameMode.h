// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameModes/ResourceGameMode.h"
#include "MMOZoneGameMode.generated.h"

class AUnitBase;

/**
 * The game mode for one zone process.
 *
 * Inherits AResourceGameMode (-> ARTSGameModeBase -> AGameModeBase) for PostLogin,
 * HandleSeamlessTravelPlayer and the team/resource plumbing.
 *
 * M0 scope: boot an empty zone, resolve which zone/layer this process serves, refuse to
 * silently pretend. Ticket redemption in PreLogin lands in M4.
 */
UCLASS()
class MMOMODULE_API AMMOZoneGameMode : public AResourceGameMode
{
	GENERATED_BODY()

public:
	AMMOZoneGameMode();

	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void BeginPlay() override;

	/**
	 * An MMO zone never ends. ARTSGameModeBase's win/lose machinery would otherwise be driven
	 * by every unit death in the zone.
	 */
	virtual void CheckWinLoseCondition(AUnitBase* DestroyedUnit = nullptr) override;

	/** Which zone this process serves. -MMOZone=<id> overrides the settings default. */
	UPROPERTY(BlueprintReadOnly, Category = "MMO|Zone")
	FName ZoneId;

	/** -MMOLayer=<n>. Layer N of a zone is a separate process for the same map. */
	UPROPERTY(BlueprintReadOnly, Category = "MMO|Zone")
	int32 LayerIndex = 0;
};
