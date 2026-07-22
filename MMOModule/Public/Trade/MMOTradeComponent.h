// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOTradeComponent.generated.h"

class AMMOPlayerCharacter;

/**
 * Secure player-to-player trading. A request works like an invite (proximity + accept); once trading, each
 * side moves bag items and gold INTO an escrowed offer (items leave the bag immediately, so nothing can be
 * double-offered or sold mid-trade). Any change to an offer clears BOTH confirmations. When both sides have
 * confirmed, the server swaps the offers (items to the other's bag, gold both ways) and closes the trade.
 * Cancelling / walking away returns all escrowed items and gold to their owners.
 *
 * Server-authoritative; the offers + confirm flags replicate to everyone so both HUDs mirror the window.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOTradeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOTradeComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Trade")
	float TradeRange = 2000.f;

	// --- Server API ---
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") bool RequestTrade();
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") bool AcceptTrade();
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") void DeclineTrade();
	/** Move a bag item into the offer (escrow). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") void AddOfferItem(int32 BagIndex);
	/** Return an offered item to the bag. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") void RemoveOfferItem(int32 OfferIndex);
	/** Set the gold in the offer (clamped to what's affordable). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") void SetOfferGold(int32 Gold);
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") void ConfirmTrade();
	/** Cancel: return escrow to both sides and close. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Trade") void CancelTrade();

	UFUNCTION(Server, Reliable) void Server_RequestTrade();
	UFUNCTION(Server, Reliable) void Server_AcceptTrade();
	UFUNCTION(Server, Reliable) void Server_DeclineTrade();
	UFUNCTION(Server, Reliable) void Server_AddOfferItem(int32 BagIndex);
	UFUNCTION(Server, Reliable) void Server_RemoveOfferItem(int32 OfferIndex);
	UFUNCTION(Server, Reliable) void Server_SetOfferGold(int32 Gold);
	UFUNCTION(Server, Reliable) void Server_ConfirmTrade();
	UFUNCTION(Server, Reliable) void Server_CancelTrade();

	// --- Queries ---
	UFUNCTION(BlueprintPure, Category = "MMO|Trade") bool IsTrading() const { return Partner != nullptr; }
	UFUNCTION(BlueprintPure, Category = "MMO|Trade") AMMOPlayerCharacter* GetPartner() const { return Partner; }
	UFUNCTION(BlueprintPure, Category = "MMO|Trade") TArray<FName> GetOfferItems() const { return OfferItems; }
	UFUNCTION(BlueprintPure, Category = "MMO|Trade") int32 GetOfferGold() const { return OfferGold; }
	UFUNCTION(BlueprintPure, Category = "MMO|Trade") bool IsConfirmed() const { return bConfirmed; }
	UFUNCTION(BlueprintPure, Category = "MMO|Trade") bool HasPendingRequest() const { return !PendingTraderName.IsEmpty(); }
	UFUNCTION(BlueprintPure, Category = "MMO|Trade") FString GetPendingTraderName() const { return PendingTraderName; }

private:
	UPROPERTY(Replicated) TObjectPtr<AMMOPlayerCharacter> Partner;
	UPROPERTY(Replicated) TArray<FName> OfferItems; // escrowed (already out of the bag)
	UPROPERTY(Replicated) int32 OfferGold = 0;
	UPROPERTY(Replicated) bool bConfirmed = false;
	UPROPERTY(Replicated) FString PendingTraderName; // owner only

	TWeakObjectPtr<AMMOPlayerCharacter> PendingTrader;

	AMMOPlayerCharacter* GetPlayer() const;
	UMMOTradeComponent* PartnerTrade() const;
	void ClearMyConfirms();       // a change voids both confirmations
	void ReturnEscrowToOwner();   // put my escrowed items/gold back
	void CloseTrade();            // clear my side to idle
	void TryExecute();            // both confirmed -> swap
};
