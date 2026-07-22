// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Zone/MMOZoneTypes.h"
#include "MMOZoneSubsystem.generated.h"

/**
 * What this process knows about its own zone.
 *
 * Resolves the zone row from the directory, tracks population, and (from M7) heartbeats it to
 * the backend so a full zone gets another layer.
 */
UCLASS()
class MMOMODULE_API UMMOZoneSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

	/** Called by AMMOZoneGameMode::BeginPlay once the command line has been parsed. */
	void InitializeZone(FName InZoneId, int32 InLayerIndex);

	UFUNCTION(BlueprintPure, Category = "MMO|Zone")
	FName GetZoneId() const { return ZoneId; }

	UFUNCTION(BlueprintPure, Category = "MMO|Zone")
	int32 GetLayerIndex() const { return LayerIndex; }

	/** False until InitializeZone found a matching directory row. */
	UFUNCTION(BlueprintPure, Category = "MMO|Zone")
	bool IsZoneResolved() const { return bZoneResolved; }

	/** Only meaningful when IsZoneResolved(). */
	const FMMOZoneRow& GetZoneRow() const { return ZoneRow; }

	/** Whether ZoneId lists Target as a neighbour. Portals are validated against this. */
	UFUNCTION(BlueprintPure, Category = "MMO|Zone")
	bool IsNeighborZone(FName TargetZoneId) const;

private:
	FName ZoneId;
	int32 LayerIndex = 0;

	bool bZoneResolved = false;
	FMMOZoneRow ZoneRow;
};
