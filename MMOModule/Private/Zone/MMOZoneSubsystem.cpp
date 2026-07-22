// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Zone/MMOZoneSubsystem.h"
#include "Settings/MMOModuleSettings.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "MMOLog.h"

bool UMMOZoneSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	if (!Super::ShouldCreateSubsystem(Outer))
	{
		return false;
	}

	// Game worlds only. Editor preview and inactive worlds have no zone.
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UMMOZoneSubsystem::InitializeZone(FName InZoneId, int32 InLayerIndex)
{
	ZoneId = InZoneId;
	LayerIndex = InLayerIndex;
	bZoneResolved = false;

	if (ZoneId.IsNone())
	{
		return;
	}

	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();
	UDataTable* Directory = Settings->ZoneDirectory.LoadSynchronous();
	if (!Directory)
	{
		// Synchronous load is acceptable exactly here: InitGame, once, before any player
		// connects. It must never move into a per-frame or per-login path.
		UE_LOG(LogMMOZone, Warning,
			TEXT("Zone '%s': no ZoneDirectory set in Project Settings -> Plugins -> MMO Module. ")
			TEXT("Population caps and portal validation are unavailable."), *ZoneId.ToString());
		return;
	}

	if (const FMMOZoneRow* Row = Directory->FindRow<FMMOZoneRow>(ZoneId, TEXT("UMMOZoneSubsystem::InitializeZone"), /*bWarnIfRowMissing*/ false))
	{
		ZoneRow = *Row;
		bZoneResolved = true;

		UE_LOG(LogMMOZone, Log, TEXT("Zone '%s' layer %d resolved: '%s', %s:%d, caps %d/%d"),
			*ZoneId.ToString(), LayerIndex, *ZoneRow.DisplayName,
			*ZoneRow.Host, ZoneRow.BasePort + LayerIndex, ZoneRow.SoftCap, ZoneRow.HardCap);
	}
	else
	{
		UE_LOG(LogMMOZone, Warning, TEXT("Zone '%s' has no row in ZoneDirectory '%s'."),
			*ZoneId.ToString(), *Directory->GetName());
	}
}

bool UMMOZoneSubsystem::IsNeighborZone(FName TargetZoneId) const
{
	return bZoneResolved && ZoneRow.NeighborZones.Contains(TargetZoneId);
}
