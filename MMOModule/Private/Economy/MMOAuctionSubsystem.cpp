// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Economy/MMOAuctionSubsystem.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/WeaponComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "MMOLog.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "Persistence/MMOPersistenceProvider.h"
#include "Professions/MMOProfessionComponent.h"
#include "Settings/MMOModuleSettings.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "MMOAuction"

UMMOAuctionSubsystem* UMMOAuctionSubsystem::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UMMOAuctionSubsystem>() : nullptr;
}

void UMMOAuctionSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	if (!InWorld.IsGameWorld() || InWorld.GetNetMode() == NM_Client) { return; }
	InWorld.GetTimerManager().SetTimer(ExpireTimer, FTimerDelegate::CreateWeakLambda(this, [this]() { Expire(); }), 60.f, true);
	Provider = UMMOPersistenceComponent::MakeProvider(this);
	IMMOPersistenceProvider* Files = Cast<IMMOPersistenceProvider>(Provider);
	if (!Files || UMMOPersistenceComponent::AreSavesOff()) { bLoaded = true; return; }
	TWeakObjectPtr<UMMOAuctionSubsystem> Weak(this);
	Files->LoadAuctions(FOnMMOAuctionsLoaded::CreateLambda([Weak](bool bOk, const FMMOAuctionBook& Read)
	{
		UMMOAuctionSubsystem* Me = Weak.Get();
		if (!Me) { return; }
		// A book that cannot be read stays closed: opening an empty one would overwrite it.
		if (!bOk) { UE_LOG(LogMMO, Error, TEXT("Auction house: the book could not be read, it stays closed.")); return; }
		Me->Book = Read;
		Me->bLoaded = true;
		UE_LOG(LogMMO, Log, TEXT("Auction house: %d offers, %d letters."), Read.Offers.Num(), Read.Mail.Num());
		Me->Expire();
	}));
}

FGuid UMMOAuctionSubsystem::KeyOf(const AMMOPlayerCharacter& Who)
{
	const FGuid Id = Who.GetPersistence() ? Who.GetPersistence()->GetCharacterId() : FGuid();
	if (Id.IsValid()) { return Id; }
	return FGuid::NewDeterministicGuid(FString::Printf(TEXT("MMOPlayer:%d"), Who.GetPlayerState() ? Who.GetPlayerState()->GetPlayerId() : 0)); // nothing is saved then
}

void UMMOAuctionSubsystem::Save(AMMOPlayerCharacter* With)
{
	if (UMMOPersistenceComponent::AreSavesOff()) { return; }
	if (IMMOPersistenceProvider* Files = Cast<IMMOPersistenceProvider>(Provider)) { Files->SaveAuctions(Book); }
	if (With && With->GetPersistence()) { With->GetPersistence()->SaveNow(); } // both or a crash would copy the thing
}

bool UMMOAuctionSubsystem::Sell(AMMOPlayerCharacter& Who, EMMOAuctionSource Source, int32 BagIndex, FName ItemId, int32 Count, int32 Price, FText& OutWhy)
{
	if (!bLoaded) { OutWhy = LOCTEXT("Closed", "The auction house is closed"); return false; }
	const FGuid Key = KeyOf(Who);
	int32 Mine = 0;
	for (const FMMOAuction& Each : Book.Offers) { Mine += Each.Seller == Key; }
	if (Mine >= MaxOffers) { OutWhy = FText::Format(LOCTEXT("TooMany", "Not more than {0} offers at a time"), FText::AsNumber(MaxOffers)); return false; }
	if (Price < 1 || Price > MaxPrice || Count < 1) { OutWhy = LOCTEXT("NoPrice", "That is no price"); return false; }

	bool bTaken = false;
	switch (Source)
	{
	case EMMOAuctionSource::Bag:      Count = 1; bTaken = Who.GetInventory()->TakeFromBag(BagIndex, ItemId); break;
	case EMMOAuctionSource::Material: bTaken = Who.GetProfessions()->TakeMaterial(ItemId, Count); break;
	case EMMOAuctionSource::Supply:   bTaken = Who.GetSupplies()->Take(ItemId, Count); break;
	}
	if (!bTaken) { OutWhy = LOCTEXT("NotThere", "You do not have that any more"); return false; }

	FMMOAuction& New = Book.Offers.AddDefaulted_GetRef();
	New.Id = FGuid::NewGuid();
	New.Seller = Key;
	New.SellerName = Who.GetShownName();
	New.ItemId = ItemId;
	New.Count = Count;
	New.Price = Price;
	New.Ends = FDateTime::UtcNow() + FTimespan::FromHours(UMMOModuleSettings::Get()->AuctionHours);
	Save(&Who);
	UE_LOG(LogMMO, Log, TEXT("Auction: %s offers %d x %s for %d."), *New.SellerName, Count, *ItemId.ToString(), Price);
	return true;
}

bool UMMOAuctionSubsystem::Buy(AMMOPlayerCharacter& Who, const FGuid& Id, int32 PriceSeen, FText& OutWhy)
{
	const int32 Index = Book.Offers.IndexOfByPredicate([&Id](const FMMOAuction& A) { return A.Id == Id; });
	if (!bLoaded || Index == INDEX_NONE || Book.Offers[Index].Price != PriceSeen) { OutWhy = LOCTEXT("Gone", "Somebody was faster"); return false; }
	const FMMOAuction Offer = Book.Offers[Index];
	UWeaponComponent* Wallet = Who.GetWeaponComponent();
	if (Offer.Seller == KeyOf(Who)) { OutWhy = LOCTEXT("Own", "That is your own offer"); return false; }
	if (!Wallet || Wallet->GetGold() < Offer.Price) { OutWhy = LOCTEXT("NoGold", "You do not have enough gold"); return false; }
	if (!Who.GetInventory()->Give(Offer.ItemId, Offer.Count, OutWhy)) { return false; }
	Wallet->AddGold(-Offer.Price);
	Book.Offers.RemoveAt(Index);
	const float Fee = FMath::Clamp(UMMOModuleSettings::Get()->AuctionFee, 0.f, 1.f);
	Book.Mail.Add({ Offer.Seller, EMMOMailReason::Sold, Offer.ItemId, Offer.Count, FMath::Max(1, FMath::FloorToInt32(Offer.Price * (1.f - Fee))) });
	Save(&Who);
	UE_LOG(LogMMO, Log, TEXT("Auction: %s buys %d x %s for %d from %s."), *Who.GetShownName(), Offer.Count, *Offer.ItemId.ToString(), Offer.Price, *Offer.SellerName);
	return true;
}

bool UMMOAuctionSubsystem::Withdraw(AMMOPlayerCharacter& Who, const FGuid& Id, FText& OutWhy)
{
	const FGuid Key = KeyOf(Who);
	const int32 Index = Book.Offers.IndexOfByPredicate([&](const FMMOAuction& A) { return A.Id == Id && A.Seller == Key; });
	if (Index == INDEX_NONE) { OutWhy = LOCTEXT("AlreadySold", "It has just been sold"); return false; }
	const FMMOAuction Offer = Book.Offers[Index];
	Book.Offers.RemoveAt(Index);
	Book.Mail.Add({ Key, EMMOMailReason::Withdrawn, Offer.ItemId, Offer.Count, 0 });
	Collect(Who, OutWhy);
	Save(&Who);
	return true;
}

int32 UMMOAuctionSubsystem::Collect(AMMOPlayerCharacter& Who, FText& OutWhy)
{
	const FGuid Key = KeyOf(Who);
	UWeaponComponent* Wallet = Who.GetWeaponComponent();
	int32 Taken = 0;
	for (int32 i = 0; i < Book.Mail.Num() && Wallet;)
	{
		const FMMOAuctionMail Letter = Book.Mail[i];
		if (Letter.Owner != Key || (Letter.Reason != EMMOMailReason::Sold && !Who.GetInventory()->Give(Letter.ItemId, Letter.Count, OutWhy))) { ++i; continue; }
		if (Letter.Gold > 0) { Wallet->AddGold(Letter.Gold); }
		Book.Mail.RemoveAt(i);
		++Taken;
	}
	if (Taken > 0) { Save(&Who); }
	return Taken;
}

void UMMOAuctionSubsystem::Expire(float Hours)
{
	const FDateTime Now = FDateTime::UtcNow() + FTimespan::FromHours(Hours);
	const int32 Before = Book.Offers.Num();
	for (int32 i = Before - 1; i >= 0; --i)
	{
		const FMMOAuction& Offer = Book.Offers[i];
		if (Offer.Ends > Now) { continue; }
		Book.Mail.Add({ Offer.Seller, EMMOMailReason::Expired, Offer.ItemId, Offer.Count, 0 });
		Book.Offers.RemoveAt(i);
	}
	if (Book.Offers.Num() != Before) { Save(nullptr); }
}

void UMMOAuctionSubsystem::Read(const AMMOPlayerCharacter& Who, EMMOAuctionPage Page, int32 Index, TArray<FMMOAuctionView>& Out, int32& OutPages) const
{
	const FGuid Key = KeyOf(Who);
	TArray<const FMMOAuction*> Fits;
	for (const FMMOAuction& Offer : Book.Offers)
	{
		const FMMOItemDef Item = Who.GetInventory()->GetItemDef(Offer.ItemId);
		bool bFits = false;
		const bool bGear = Item.IsValid() && !Item.bMaterial && !Item.Consumable.IsValid();
		switch (Page)
		{
		case EMMOAuctionPage::All:       bFits = Item.IsValid(); break;
		case EMMOAuctionPage::Weapons:   bFits = bGear && Item.Slot == EMMOEquipSlot::Weapon; break;
		case EMMOAuctionPage::Armor:     bFits = bGear && (Item.Slot <= EMMOEquipSlot::Gloves || Item.Slot == EMMOEquipSlot::Belt || Item.Slot == EMMOEquipSlot::Legs || Item.Slot == EMMOEquipSlot::Feet); break;
		case EMMOAuctionPage::Jewelry:   bFits = bGear && Item.Slot >= EMMOEquipSlot::Necklace && Item.Slot <= EMMOEquipSlot::Ring2; break;
		case EMMOAuctionPage::Materials: bFits = Item.bMaterial; break;
		case EMMOAuctionPage::Supplies:  bFits = Item.Consumable.IsValid(); break;
		default:                         bFits = Offer.Seller == Key; break;
		}
		if (bFits) { Fits.Add(&Offer); }
	}
	// The same things together, the cheapest first.
	Fits.StableSort([](const FMMOAuction& A, const FMMOAuction& B)
	{
		return A.ItemId != B.ItemId ? A.ItemId.LexicalLess(B.ItemId) : int64(A.Price) * B.Count < int64(B.Price) * A.Count;
	});
	OutPages = FMath::Max(1, FMath::DivideAndRoundUp(Fits.Num(), PerPage));
	const FDateTime Now = FDateTime::UtcNow();
	for (int32 i = FMath::Clamp(Index, 0, OutPages - 1) * PerPage; i < Fits.Num() && Out.Num() < PerPage; ++i)
	{
		FMMOAuctionView& View = Out.AddDefaulted_GetRef();
		View.Id = Fits[i]->Id;
		View.Seller = Fits[i]->SellerName;
		View.ItemId = Fits[i]->ItemId;
		View.Count = Fits[i]->Count;
		View.Price = Fits[i]->Price;
		View.Hours = uint8(FMath::Clamp((Fits[i]->Ends - Now).GetTotalHours(), 0.0, 255.0));
		View.bMine = Fits[i]->Seller == Key;
	}
}

TArray<FMMOAuctionMail> UMMOAuctionSubsystem::GetMail(const AMMOPlayerCharacter& Who) const
{
	const FGuid Key = KeyOf(Who);
	return Book.Mail.FilterByPredicate([&Key](const FMMOAuctionMail& Letter) { return Letter.Owner == Key; });
}

#undef LOCTEXT_NAMESPACE
