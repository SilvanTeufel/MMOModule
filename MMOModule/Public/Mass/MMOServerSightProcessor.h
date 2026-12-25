// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "MMOServerSightProcessor.generated.h"

/**
 * Sight counts for a dedicated MMO zone.
 *
 * The host's UUnitSightProcessor compares every unit with every other one and then sends one signal per
 * hostile pair, five times a second. The signals only drive fog of war for a local player, and a dedicated
 * server has none, but with 1000 units they cost more than everything else together. This processor writes
 * the same per-team counts into FMassSightFragment (target acquisition reads them), looks for neighbours
 * through a grid, and sends nothing.
 *
 * It takes the host processor out of the running only on a dedicated server with an AMMOZoneGameMode. In
 * every other world it switches itself off, so RTS maps, listen servers and clients are unaffected.
 */
UCLASS()
class MMOMODULE_API UMMOServerSightProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UMMOServerSightProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	bool TakeOver(UWorld& World);

	FMassEntityQuery UnitQuery;
	FMassEntityQuery AreaQuery;
	double NextRunTime = 0.0;
	bool bDecided = false;
};
