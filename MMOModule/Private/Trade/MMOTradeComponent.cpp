// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Trade/MMOTradeComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Components/WeaponComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

UMMOTradeComponent::UMMOTradeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UMMOTradeComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOTradeComponent, Partner);
	DOREPLIFETIME(UMMOTradeComponent, OfferItems);
	DOREPLIFETIME(UMMOTradeComponent, OfferGold);
	DOREPLIFETIME(UMMOTradeComponent, bConfirmed);
	DOREPLIFETIME_CONDITION(UMMOTradeComponent, PendingTraderName, COND_OwnerOnly);
}

AMMOPlayerCharacter* UMMOTradeComponent::GetPlayer() const { return Cast<AMMOPlayerCharacter>(GetOwner()); }
UMMOTradeComponent* UMMOTradeComponent::PartnerTrade() const { return Partner ? Partner->GetTrade() : nullptr; }

void UMMOTradeComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	// Never lose escrowed items on logout/teardown.
	if (GetOwner() && GetOwner()->HasAuthority() && IsTrading())
	{
		CancelTrade();
	}
	Super::EndPlay(Reason);
}

bool UMMOTradeComponent::RequestTrade()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || IsTrading() || !GetWorld())
	{
		return false;
	}
	const FVector Origin = Me->GetActorLocation();
	float BestSq = TradeRange * TradeRange;
	AMMOPlayerCharacter* Best = nullptr;
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		AMMOPlayerCharacter* Other = *It;
		if (Other == Me || !Other->GetTrade() || Other->GetTrade()->IsTrading() || !Cast<APlayerController>(Other->GetController()))
		{
			continue;
		}
		const float DSq = FVector::DistSquared(Origin, Other->GetActorLocation());
		if (DSq <= BestSq) { BestSq = DSq; Best = Other; }
	}
	if (!Best)
	{
		return false;
	}
	UMMOTradeComponent* Their = Best->GetTrade();
	Their->PendingTrader = Me;
	const FString MyName = (Me->GetPlayerState() && !Me->GetPlayerState()->GetPlayerName().IsEmpty())
		? Me->GetPlayerState()->GetPlayerName() : Me->GetName();
	Their->PendingTraderName = MyName;
	UE_LOG(LogMMO, Log, TEXT("Trade: %s asked %s to trade."), *MyName, *Best->GetName());
	return true;
}

bool UMMOTradeComponent::AcceptTrade()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || PendingTraderName.IsEmpty() || IsTrading())
	{
		return false;
	}
	AMMOPlayerCharacter* Other = PendingTrader.Get();
	if (!Other || !Other->GetTrade() || Other->GetTrade()->IsTrading())
	{
		DeclineTrade();
		return false;
	}
	// Open a clean window on both sides.
	Partner = Other;
	OfferItems.Reset(); OfferGold = 0; bConfirmed = false;
	Other->GetTrade()->Partner = Me;
	Other->GetTrade()->OfferItems.Reset(); Other->GetTrade()->OfferGold = 0; Other->GetTrade()->bConfirmed = false;
	PendingTraderName.Reset();
	PendingTrader = nullptr;
	UE_LOG(LogMMO, Log, TEXT("Trade opened: %s <-> %s."), *Me->GetName(), *Other->GetName());
	return true;
}

void UMMOTradeComponent::DeclineTrade()
{
	if (GetPlayer() && GetPlayer()->HasAuthority())
	{
		PendingTraderName.Reset();
		PendingTrader = nullptr;
	}
}

void UMMOTradeComponent::ClearMyConfirms()
{
	bConfirmed = false;
	if (UMMOTradeComponent* PT = PartnerTrade()) { PT->bConfirmed = false; }
}

void UMMOTradeComponent::AddOfferItem(int32 BagIndex)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	UMMOInventoryComponent* Inv = Me ? Me->GetInventory() : nullptr;
	if (!Me || !Me->HasAuthority() || !IsTrading() || !Inv)
	{
		return;
	}
	const TArray<FName> Bag = Inv->GetBagItemIds();
	if (!Bag.IsValidIndex(BagIndex))
	{
		return;
	}
	const FName Id = Bag[BagIndex];
	if (Inv->RemoveFromBag(Id, 1) > 0) // escrow: take it out of the bag
	{
		OfferItems.Add(Id);
		ClearMyConfirms();
	}
}

void UMMOTradeComponent::RemoveOfferItem(int32 OfferIndex)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	UMMOInventoryComponent* Inv = Me ? Me->GetInventory() : nullptr;
	if (!Me || !Me->HasAuthority() || !OfferItems.IsValidIndex(OfferIndex) || !Inv)
	{
		return;
	}
	const FName Id = OfferItems[OfferIndex];
	OfferItems.RemoveAt(OfferIndex);
	Inv->AddToBagById(Id); // back to the bag
	ClearMyConfirms();
}

void UMMOTradeComponent::SetOfferGold(int32 Gold)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	UWeaponComponent* Wallet = Me ? Me->GetWeaponComponent() : nullptr;
	if (!Me || !Me->HasAuthority() || !IsTrading() || !Wallet)
	{
		return;
	}
	const int32 Available = Wallet->GetGold() + OfferGold; // wallet + already-escrowed
	const int32 NewGold = FMath::Clamp(Gold, 0, Available);
	const int32 Delta = NewGold - OfferGold;
	Wallet->AddGold(-Delta); // move the difference into/out of escrow
	OfferGold = NewGold;
	ClearMyConfirms();
}

void UMMOTradeComponent::ConfirmTrade()
{
	if (GetPlayer() && GetPlayer()->HasAuthority() && IsTrading())
	{
		bConfirmed = true;
		TryExecute();
	}
}

void UMMOTradeComponent::ReturnEscrowToOwner()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me) { return; }
	if (UMMOInventoryComponent* Inv = Me->GetInventory())
	{
		for (const FName Id : OfferItems) { Inv->AddToBagById(Id); }
	}
	if (UWeaponComponent* Wallet = Me->GetWeaponComponent())
	{
		Wallet->AddGold(OfferGold);
	}
	OfferItems.Reset();
	OfferGold = 0;
}

void UMMOTradeComponent::CloseTrade()
{
	Partner = nullptr;
	OfferItems.Reset();
	OfferGold = 0;
	bConfirmed = false;
}

void UMMOTradeComponent::CancelTrade()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority())
	{
		return;
	}
	UMMOTradeComponent* PT = PartnerTrade();
	ReturnEscrowToOwner();
	if (PT) { PT->ReturnEscrowToOwner(); PT->CloseTrade(); }
	CloseTrade();
	UE_LOG(LogMMO, Log, TEXT("Trade cancelled by %s."), *Me->GetName());
}

void UMMOTradeComponent::TryExecute()
{
	UMMOTradeComponent* PT = PartnerTrade();
	if (!PT || !bConfirmed || !PT->bConfirmed)
	{
		return; // wait for both
	}
	AMMOPlayerCharacter* Me = GetPlayer();
	AMMOPlayerCharacter* Them = Partner;
	UMMOInventoryComponent* MyInv = Me ? Me->GetInventory() : nullptr;
	UMMOInventoryComponent* TheirInv = Them ? Them->GetInventory() : nullptr;
	UWeaponComponent* MyWallet = Me ? Me->GetWeaponComponent() : nullptr;
	UWeaponComponent* TheirWallet = Them ? Them->GetWeaponComponent() : nullptr;
	if (!MyInv || !TheirInv || !MyWallet || !TheirWallet)
	{
		CancelTrade();
		return;
	}
	// Each side must have room for the items coming in (escrowed items already left both bags).
	if (TheirInv->GetBagCount() + OfferItems.Num() > TheirInv->GetBagCapacity()
		|| MyInv->GetBagCount() + PT->OfferItems.Num() > MyInv->GetBagCapacity())
	{
		UE_LOG(LogMMO, Log, TEXT("Trade aborted: not enough bag space — returning escrow."));
		CancelTrade();
		return;
	}
	// Swap items (escrow -> the other's bag) and gold (already out of both wallets).
	for (const FName Id : OfferItems) { TheirInv->AddToBagById(Id); }
	for (const FName Id : PT->OfferItems) { MyInv->AddToBagById(Id); }
	TheirWallet->AddGold(OfferGold);
	MyWallet->AddGold(PT->OfferGold);
	UE_LOG(LogMMO, Log, TEXT("Trade complete: %s gave %d items/%d gold, %s gave %d items/%d gold."),
		*Me->GetName(), OfferItems.Num(), OfferGold, *Them->GetName(), PT->OfferItems.Num(), PT->OfferGold);

	// Escrow is delivered (do NOT return it) — just close both sides.
	OfferItems.Reset(); OfferGold = 0;
	PT->OfferItems.Reset(); PT->OfferGold = 0;
	PT->CloseTrade();
	CloseTrade();
}

void UMMOTradeComponent::Server_RequestTrade_Implementation() { RequestTrade(); }
void UMMOTradeComponent::Server_AcceptTrade_Implementation() { AcceptTrade(); }
void UMMOTradeComponent::Server_DeclineTrade_Implementation() { DeclineTrade(); }
void UMMOTradeComponent::Server_AddOfferItem_Implementation(int32 BagIndex) { AddOfferItem(BagIndex); }
void UMMOTradeComponent::Server_RemoveOfferItem_Implementation(int32 OfferIndex) { RemoveOfferItem(OfferIndex); }
void UMMOTradeComponent::Server_SetOfferGold_Implementation(int32 Gold) { SetOfferGold(Gold); }
void UMMOTradeComponent::Server_ConfirmTrade_Implementation() { ConfirmTrade(); }
void UMMOTradeComponent::Server_CancelTrade_Implementation() { CancelTrade(); }
