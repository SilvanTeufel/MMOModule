// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Economy/MMOAuctionComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Economy/MMOAuctionSubsystem.h"
#include "Instances/MMOPortal.h"

UMMOAuctionComponent::UMMOAuctionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true); // for the requests
}

AMMOPlayerCharacter* UMMOAuctionComponent::GetPlayer() const { return Cast<AMMOPlayerCharacter>(GetOwner()); }

UMMOAuctionSubsystem* UMMOAuctionComponent::House() const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	return Player && Player->HasAuthority() && !Player->IsMMODead() && AMMOPortal::FindNear(*Player, EMMOPortalKind::Auction, 200.f) ? UMMOAuctionSubsystem::Get(this) : nullptr;
}

void UMMOAuctionComponent::Send()
{
	const UMMOAuctionSubsystem* All = House();
	if (!All) { return; }
	TArray<FMMOAuctionView> Out;
	int32 Num = 1;
	All->Read(*GetPlayer(), LastPage, LastIndex, Out, Num);
	TArray<FMMOAuctionMail> Letters = All->GetMail(*GetPlayer());
	if (Letters.Num() > 24) { Letters.SetNum(24); }
	Client_Page(Out, Num, Letters);
}

void UMMOAuctionComponent::Answer(bool bOk, const FText& Why)
{
	if (!Why.IsEmpty()) { GetPlayer()->Client_Notice(Why); }
	Send();
}

void UMMOAuctionComponent::Client_Page_Implementation(const TArray<FMMOAuctionView>& InOffers, int32 InPages, const TArray<FMMOAuctionMail>& InMail)
{
	Offers = InOffers;
	Pages = InPages;
	Mail = InMail;
	++Revision;
}

void UMMOAuctionComponent::Server_Read_Implementation(EMMOAuctionPage Page, int32 Index)
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Page == LastPage && Index == LastIndex && Now - LastRead < 0.5) { return; }
	LastRead = Now;
	LastPage = Page < EMMOAuctionPage::Count ? Page : EMMOAuctionPage::All;
	LastIndex = FMath::Max(0, Index);
	Send();
}

void UMMOAuctionComponent::Server_Sell_Implementation(EMMOAuctionSource Source, int32 BagIndex, FName ItemId, int32 Count, int32 Price)
{
	FText Why;
	if (UMMOAuctionSubsystem* All = House()) { const bool bOk = All->Sell(*GetPlayer(), Source, BagIndex, ItemId, Count, Price, Why); Answer(bOk, Why); }
}

void UMMOAuctionComponent::Server_Buy_Implementation(FGuid Id, int32 PriceSeen)
{
	FText Why;
	if (UMMOAuctionSubsystem* All = House()) { const bool bOk = All->Buy(*GetPlayer(), Id, PriceSeen, Why); Answer(bOk, Why); }
}

void UMMOAuctionComponent::Server_Withdraw_Implementation(FGuid Id)
{
	FText Why;
	if (UMMOAuctionSubsystem* All = House()) { const bool bOk = All->Withdraw(*GetPlayer(), Id, Why); Answer(bOk, Why); }
}

void UMMOAuctionComponent::Server_Collect_Implementation()
{
	FText Why;
	if (UMMOAuctionSubsystem* All = House()) { const int32 Taken = All->Collect(*GetPlayer(), Why); Answer(Taken > 0, Why); }
}
