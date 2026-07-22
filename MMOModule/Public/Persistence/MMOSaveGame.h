// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Persistence/MMOCharacterState.h"
#include "MMOSaveGame.generated.h"

/**
 * The on-disk container for one persisted character (development / offline persistence).
 *
 * A thin USaveGame wrapper around FMMOCharacterState so UMMOSaveGamePersistence can round-trip it
 * through UGameplayStatics::SaveGameToSlot / LoadGameFromSlot. Production persistence serialises the
 * same FMMOCharacterState to the HTTP backend instead — the state struct is the shared contract, this
 * class is only the file sink.
 */
UCLASS()
class MMOMODULE_API UMMOSaveGame : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadWrite, Category = "MMO")
	FMMOCharacterState State;
};
