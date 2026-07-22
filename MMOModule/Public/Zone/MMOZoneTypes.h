// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MMOZoneTypes.generated.h"

/**
 * One zone in the world directory.
 *
 * A zone is one dedicated server process running one map. 10.000 players means ~40 of these,
 * each carrying only the 250-600 entities the Mass stack is known to handle. In development the
 * directory is this DataTable; in production the same rows come from the backend.
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOZoneRow : public FTableRowBase
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
	FName ZoneId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
	FString DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
	TSoftObjectPtr<UWorld> Map;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone|Network")
	FString Host = TEXT("127.0.0.1");

	/** Layer N listens on BasePort + N. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone|Network")
	int32 BasePort = 7777;

	/** Above this, the backend starts another layer of the same zone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone|Population")
	int32 SoftCap = 250;

	/** Above this, players queue. Never let a process exceed what its tick budget allows. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone|Population")
	int32 HardCap = 400;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone|Population")
	bool bAllowLayering = true;

	/** Zones reachable from here. Used to prewarm and to validate portal targets. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Zone")
	TArray<FName> NeighborZones;
};

/**
 * A one-shot, server-issued permit to enter a zone.
 *
 * The client never carries its own character state across a handoff — it carries only this.
 * Source zone writes the state through the persistence provider, then asks for a ticket; the
 * target zone redeems it in PreLogin and loads the state itself. An intercepted ticket is
 * worthless after its first redemption or its TTL, whichever comes first.
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOHandoffTicket
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	FGuid Ticket;

	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	FString AccountId;

	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	FGuid CharacterId;

	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	FName TargetZoneId;

	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	int32 TargetLayer = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	FString Host;

	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	int32 Port = 0;

	/** UTC. Short by design — a ticket is a door held open, not a key you keep. */
	UPROPERTY(BlueprintReadOnly, Category = "Zone")
	FDateTime ExpiresAtUtc = FDateTime(0);

	bool IsValid() const { return Ticket.IsValid() && !AccountId.IsEmpty(); }

	/** Travel URL for APlayerController::ClientTravel. */
	FString BuildTravelURL() const
	{
		return FString::Printf(TEXT("%s:%d?MMOTicket=%s"), *Host, Port, *Ticket.ToString(EGuidFormats::Digits));
	}
};
