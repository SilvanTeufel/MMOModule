// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Persistence/MMOPersistenceProvider.h"
#include "MMOSaveGamePersistence.generated.h"

/**
 * Character states in files on the server, one per character, with backups.
 *
 * Writing happens on another thread, one after the other, so a save never costs a frame and a load always sees the
 * save before it. A file is written next to the old one and then takes its place: a crash in the middle leaves the
 * old state. Every file carries a checksum. If it does not match, the newest intact backup is loaded instead.
 *
 * Good for one server process per zone. Several processes that share characters, or a web shop, want a database: that
 * is another IMMOPersistenceProvider. The cross-zone half of the interface (RequestHandoff, RedeemTicket,
 * ReportPopulation) has no meaning for local files and honestly reports failure.
 *
 * On the server's console: MMO.Save.Backups <slot>, MMO.Save.Restore <slot> <number>.
 */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOSaveGamePersistence : public UObject, public IMMOPersistenceProvider
{
	GENERATED_BODY()

public:
	// IMMOPersistenceProvider
	virtual void LoadCharacter(const FMMOCharacterKey& Key, FOnMMOCharacterLoaded OnLoaded) override;
	virtual void SaveCharacter(const FMMOCharacterState& State, FOnMMOSaved OnSaved) override;
	virtual void LoadRoster(const FMMOCharacterKey& Account, FOnMMORosterLoaded OnLoaded) override;
	virtual void SaveRoster(const FMMOCharacterKey& Account, const FMMORoster& Roster) override;
	virtual void LoadAuctions(FOnMMOAuctionsLoaded OnLoaded) override;
	virtual void SaveAuctions(const FMMOAuctionBook& Book) override;
	virtual void RequestHandoff(const FMMOCharacterKey& Key, FName TargetZoneId, FOnMMOHandoffReady OnReady) override;
	virtual void RedeemTicket(const FGuid& Ticket, FOnMMOTicketRedeemed OnRedeemed) override;
	virtual void ReportPopulation(FName ZoneId, int32 LayerIndex, int32 PlayerCount) override;

	/** Deterministic slot name for a character key (stable across sessions so a save reloads). */
	static FString SlotNameFor(const FString& AccountId, const FGuid& CharacterId);

	static FString FileOf(const FString& Slot);
	/** Newest first. */
	static TArray<FString> FindBackups(const FString& Slot);
	/** Puts a backup in the place of the current file, which becomes a backup itself. The character must not be online. */
	static bool RestoreBackup(const FString& Slot, const FString& File);
	/** Files written before the checksum moved to the end. Must run before a map opens: RTSUnitTemplate reads every .sav then. */
	static void ConvertOldFiles();
	/** Waits until everything is on disk. */
	static void Flush();
};
