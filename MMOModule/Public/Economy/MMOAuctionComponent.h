// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Economy/MMOAuctionTypes.h"
#include "MMOAuctionComponent.generated.h"

/** The counter of the auction house for one player. Every request needs an AMMOPortal of the kind Auction nearby. */
UCLASS(ClassGroup = (MMO))
class MMOMODULE_API UMMOAuctionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOAuctionComponent();

	UFUNCTION(Server, Reliable) void Server_Read(EMMOAuctionPage Page, int32 Index);
	UFUNCTION(Server, Reliable) void Server_Sell(EMMOAuctionSource Source, int32 BagIndex, FName ItemId, int32 Count, int32 Price);
	UFUNCTION(Server, Reliable) void Server_Buy(FGuid Id, int32 PriceSeen);
	UFUNCTION(Server, Reliable) void Server_Withdraw(FGuid Id);
	UFUNCTION(Server, Reliable) void Server_Collect();

	/** As last read. */
	const TArray<FMMOAuctionView>& GetOffers() const { return Offers; }
	const TArray<FMMOAuctionMail>& GetMail() const { return Mail; }
	int32 GetPages() const { return Pages; }
	/** Changes with every answer of the server. */
	int32 GetRevision() const { return Revision; }

private:
	TArray<FMMOAuctionView> Offers;
	TArray<FMMOAuctionMail> Mail;
	int32 Pages = 1, Revision = 0;
	EMMOAuctionPage LastPage = EMMOAuctionPage::All;
	int32 LastIndex = 0;
	double LastRead = -10.0;

	UFUNCTION(Client, Reliable) void Client_Page(const TArray<FMMOAuctionView>& InOffers, int32 InPages, const TArray<FMMOAuctionMail>& InMail);
	void Send();
	void Answer(bool bOk, const FText& Why);
	/** Null without a counter in reach. */
	class UMMOAuctionSubsystem* House() const;
	class AMMOPlayerCharacter* GetPlayer() const;
};
