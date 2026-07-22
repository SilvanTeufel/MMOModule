// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Persistence/MMOPersistenceProvider.h"
#include "MMOSaveGamePersistence.generated.h"

/**
 * Development / single-player persistence: character state in USaveGame files on disk.
 *
 * This is the "SaveGame for development" implementation IMMOPersistenceProvider was designed for.
 * LoadCharacter / SaveCharacter are the whole job here; the file I/O is synchronous but each call
 * still fires its callback (so callers are written the async way from day one and swapping in the
 * HTTP provider is a settings change, not a rewrite). One slot per character key.
 *
 * The cross-zone half of the interface (RequestHandoff / RedeemTicket / ReportPopulation) is a
 * multi-zone backend concern with no meaning for local files — those honestly report failure /
 * no-op rather than pretending, so a caller can detect that this provider is single-zone only.
 */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOSaveGamePersistence : public UObject, public IMMOPersistenceProvider
{
	GENERATED_BODY()

public:
	// IMMOPersistenceProvider
	virtual void LoadCharacter(const FMMOCharacterKey& Key, FOnMMOCharacterLoaded OnLoaded) override;
	virtual void SaveCharacter(const FMMOCharacterState& State, FOnMMOSaved OnSaved) override;
	virtual void RequestHandoff(const FMMOCharacterKey& Key, FName TargetZoneId, FOnMMOHandoffReady OnReady) override;
	virtual void RedeemTicket(const FGuid& Ticket, FOnMMOTicketRedeemed OnRedeemed) override;
	virtual void ReportPopulation(FName ZoneId, int32 LayerIndex, int32 PlayerCount) override;

	/** Deterministic slot name for a character key (stable across sessions so a save reloads). */
	static FString SlotNameFor(const FString& AccountId, const FGuid& CharacterId);
};
