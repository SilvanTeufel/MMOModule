// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameStates/ResourceGameState.h"
#include "MMOZoneGameState.generated.h"

/**
 * Zone-wide state every client needs: which zone and layer they are actually in.
 *
 * Players in different layers of the same zone see the same map but never each other, so the
 * layer has to be visible client-side (party UI has to be able to say "your friend is on
 * layer 2, you cannot see them from here").
 */
UCLASS()
class MMOMODULE_API AMMOZoneGameState : public AResourceGameState
{
	GENERATED_BODY()

public:
	AMMOZoneGameState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO|Zone")
	FName ZoneId;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO|Zone")
	int32 LayerIndex = 0;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO|Zone")
	FString ZoneDisplayName;
};
