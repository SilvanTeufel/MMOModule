// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "GameModes/MMOZoneGameMode.h"
#include "GameStates/MMOZoneGameState.h"
#include "PlayerState/MMOPlayerState.h"
#include "Controller/MMOPlayerController.h"
#include "Characters/MMOPlayerCharacter.h"
#include "UI/MMOHUD.h"
#include "Settings/MMOModuleSettings.h"
#include "Zone/MMOZoneSubsystem.h"
#include "MMOLog.h"

AMMOZoneGameMode::AMMOZoneGameMode()
{
	GameStateClass = AMMOZoneGameState::StaticClass();
	PlayerStateClass = AMMOPlayerState::StaticClass();
	PlayerControllerClass = AMMOPlayerController::StaticClass();
	DefaultPawnClass = AMMOPlayerCharacter::StaticClass();
	HUDClass = AMMOHUD::StaticClass();
}

void AMMOZoneGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();

	// The backend launches each process with -MMOZone/-MMOLayer. The settings values are the
	// editor/PIE fallback only.
	FString ZoneOverride;
	if (FParse::Value(FCommandLine::Get(), TEXT("MMOZone="), ZoneOverride) && !ZoneOverride.IsEmpty())
	{
		ZoneId = FName(*ZoneOverride);
	}
	else
	{
		ZoneId = Settings->DefaultZoneId;
	}

	int32 LayerOverride = 0;
	LayerIndex = FParse::Value(FCommandLine::Get(), TEXT("MMOLayer="), LayerOverride)
		? LayerOverride
		: Settings->DefaultLayerIndex;

	if (ZoneId.IsNone())
	{
		// Do not invent an id. A process that does not know which zone it is cannot write a
		// correct handoff ticket, and a wrong ticket sends players to the wrong world.
		UE_LOG(LogMMOZone, Warning,
			TEXT("No zone id: pass -MMOZone=<id> or set DefaultZoneId in Project Settings -> Plugins -> MMO Module. ")
			TEXT("Zone handoff will be unavailable in this process."));
	}

	UE_LOG(LogMMOZone, Log, TEXT("Zone '%s' layer %d on map '%s' (%s)"),
		*ZoneId.ToString(), LayerIndex, *MapName,
		IsRunningDedicatedServer() ? TEXT("dedicated server") : TEXT("non-dedicated"));
}

void AMMOZoneGameMode::BeginPlay()
{
	Super::BeginPlay();

	if (UMMOZoneSubsystem* Zone = GetWorld()->GetSubsystem<UMMOZoneSubsystem>())
	{
		Zone->InitializeZone(ZoneId, LayerIndex);
	}
}

void AMMOZoneGameMode::CheckWinLoseCondition(AUnitBase* /*DestroyedUnit*/)
{
	// Intentionally empty. A zone has no win condition; mobs die here constantly.
}
