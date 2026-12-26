// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Core/MMOTypes.h"
#include "Zone/MMOZoneTypes.h"
#include "MMOPersistenceProvider.generated.h"

struct FMMOCharacterState;
struct FMMORoster;
struct FMMOAuctionBook;

DECLARE_DELEGATE_TwoParams(FOnMMOCharacterLoaded, bool /*bSuccess*/, const FMMOCharacterState& /*State*/);
DECLARE_DELEGATE_OneParam(FOnMMORosterLoaded, const FMMORoster& /*Empty if there is none*/);
DECLARE_DELEGATE_TwoParams(FOnMMOAuctionsLoaded, bool /*bSuccess*/, const FMMOAuctionBook& /*Book*/);
DECLARE_DELEGATE_OneParam(FOnMMOSaved, bool /*bSuccess*/);
DECLARE_DELEGATE_TwoParams(FOnMMOHandoffReady, bool /*bSuccess*/, const FMMOHandoffTicket& /*Ticket*/);
DECLARE_DELEGATE_ThreeParams(FOnMMOTicketRedeemed, bool /*bSuccess*/, const FMMOCharacterKey& /*Key*/, const FMMOCharacterState& /*State*/);

UINTERFACE(MinimalAPI, meta = (CannotImplementInterfaceInBlueprint))
class UMMOPersistenceProvider : public UInterface
{
	GENERATED_BODY()
};

/**
 * Where persistent character state lives.
 *
 * Two implementations are planned: UMMOSaveGamePersistence (development, files) and
 * UMMOHttpPersistence (production, backend). Selected via UMMOModuleSettings.
 *
 * EVERY call is async with a callback. A zone server must never block its tick on I/O — 250
 * players sharing one game thread means one synchronous database round-trip is a visible hitch
 * for everyone in the zone.
 */
class MMOMODULE_API IMMOPersistenceProvider
{
	GENERATED_BODY()

public:
	virtual void LoadCharacter(const FMMOCharacterKey& Key, FOnMMOCharacterLoaded OnLoaded) = 0;

	virtual void SaveCharacter(const FMMOCharacterState& State, FOnMMOSaved OnSaved) = 0;

	/** The characters of an account. The key is the account with its first character. Without these two everybody has one character. */
	virtual void LoadRoster(const FMMOCharacterKey& Account, FOnMMORosterLoaded OnLoaded);
	virtual void SaveRoster(const FMMOCharacterKey& Account, const FMMORoster& Roster) {}

	/** The book of the auction house. bSuccess is true for "there is none yet" and false for "it cannot be read". */
	virtual void LoadAuctions(FOnMMOAuctionsLoaded OnLoaded);
	virtual void SaveAuctions(const FMMOAuctionBook& Book) {}

	/** Source zone: persist first, then ask for the permit. Never hand state to the client. */
	virtual void RequestHandoff(const FMMOCharacterKey& Key, FName TargetZoneId, FOnMMOHandoffReady OnReady) = 0;

	/**
	 * Target zone, called from PreLogin so a bad ticket is refused before a PlayerController
	 * exists. One-shot: redeeming consumes it.
	 */
	virtual void RedeemTicket(const FGuid& Ticket, FOnMMOTicketRedeemed OnRedeemed) = 0;

	/** Heartbeat so the backend knows when to spin up another layer. */
	virtual void ReportPopulation(FName ZoneId, int32 LayerIndex, int32 PlayerCount) = 0;
};
