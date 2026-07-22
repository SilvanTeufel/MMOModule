// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "GameStates/MMOZoneGameState.h"
#include "Net/UnrealNetwork.h"

AMMOZoneGameState::AMMOZoneGameState()
{
}

void AMMOZoneGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMMOZoneGameState, ZoneId);
	DOREPLIFETIME(AMMOZoneGameState, LayerIndex);
	DOREPLIFETIME(AMMOZoneGameState, ZoneDisplayName);
}
