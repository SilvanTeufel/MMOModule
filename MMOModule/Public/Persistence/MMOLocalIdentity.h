// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "MMOLocalIdentity.generated.h"

/**
 * Who a player is on servers without an online platform: a random secret, made at the first start and kept on the
 * player's own computer. Whoever has it plays that character, so it is never logged and never sent to other clients.
 * With Steam, EOS and the like the platform account counts instead.
 *
 * -MMOAccount=<anything> takes the place of the stored one, for tests.
 */
UCLASS()
class MMOMODULE_API UMMOLocalIdentity : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() FString Secret;

	/** The one for this process. Several clients on one computer get different ones, each time the same. */
	static FString Get(const UWorld& World);
};
