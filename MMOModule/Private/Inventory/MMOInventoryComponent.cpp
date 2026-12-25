// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Inventory/MMOInventoryComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Store/MMOVendor.h"
#include "Progression/MMOProgressionComponent.h"
#include "Components/WeaponComponent.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

namespace
{
	const EMMOEquipSlot GVisualSlots[] = { EMMOEquipSlot::Helmet, EMMOEquipSlot::Chest, EMMOEquipSlot::Gloves };
	/** Painted by the body material, in the order the material expects. */
	const EMMOEquipSlot GLookSlots[] = { EMMOEquipSlot::Helmet, EMMOEquipSlot::Chest, EMMOEquipSlot::Gloves, EMMOEquipSlot::Belt };
	constexpr int32 GNumSlots = (int32)EMMOEquipSlot::Belt + 1;
}

UMMOInventoryComponent::UMMOInventoryComponent()
{
	// Ticks only while a look fades.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	SetIsReplicatedByDefault(true);
}

void UMMOInventoryComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOInventoryComponent, EquippedIds);                 // to everyone: others see gear
	DOREPLIFETIME_CONDITION(UMMOInventoryComponent, BagItemIds, COND_OwnerOnly); // private bag
}

void UMMOInventoryComponent::BeginPlay()
{
	Super::BeginPlay();
	EnsureEquippedSized();
	RebuildVisuals(); // in case gear was set up pre-play (and on the host)
}

void UMMOInventoryComponent::EnsureEquippedSized()
{
	if (EquippedIds.Num() < GNumSlots)
	{
		EquippedIds.SetNum(GNumSlots);
	}
}

USkeletalMeshComponent* UMMOInventoryComponent::GetCharacterMesh() const
{
	const ACharacter* Char = Cast<ACharacter>(GetOwner());
	return Char ? Char->GetMesh() : nullptr;
}

FMMOItemDef UMMOInventoryComponent::LookupItem(FName ItemId) const
{
	if (ItemTable && !ItemId.IsNone())
	{
		if (const FMMOItemDef* Row = ItemTable->FindRow<FMMOItemDef>(ItemId, TEXT("MMOInventory")))
		{
			FMMOItemDef Copy = *Row;
			if (Copy.ItemId.IsNone())
			{
				Copy.ItemId = ItemId; // rows keyed by name may not fill ItemId
			}
			return Copy;
		}
	}
	return FMMOItemDef();
}

bool UMMOInventoryComponent::IsSlotEquipped(EMMOEquipSlot Slot) const
{
	const int32 Idx = (int32)Slot;
	return EquippedIds.IsValidIndex(Idx) && !EquippedIds[Idx].IsNone();
}

FName UMMOInventoryComponent::GetEquippedId(EMMOEquipSlot Slot) const
{
	const int32 Idx = (int32)Slot;
	return EquippedIds.IsValidIndex(Idx) ? EquippedIds[Idx] : NAME_None;
}

int32 UMMOInventoryComponent::GetBagCapacity() const
{
	int32 Cap = BaseBagSlots;
	if (IsSlotEquipped(EMMOEquipSlot::Belt))
	{
		Cap += LookupItem(GetEquippedId(EMMOEquipSlot::Belt)).ExtraBagSlots;
	}
	return FMath::Max(0, Cap);
}

void UMMOInventoryComponent::ApplyStats(const FMMOItemDef& Item, bool bAdd)
{
	AMMOPlayerCharacter* P = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!P || !P->Attributes)
	{
		return;
	}
	const float Sign = bAdd ? 1.f : -1.f;

	// Fold into Default* so death-respawn + init (which re-apply Default*) keep the bonus (like the
	// progression component).
	P->DefaultMaxHealth = FMath::Max(1.f, P->DefaultMaxHealth + Sign * Item.BonusHealth);
	P->DefaultMaxMana = FMath::Max(0.f, P->DefaultMaxMana + Sign * Item.BonusMana);

	P->Attributes->SetAttributeMaxHealth(P->DefaultMaxHealth);
	P->Attributes->SetAttributeMaxMana(P->DefaultMaxMana);
	// Re-clamp current values (SetAttribute* clamps to the max), and top up on equip.
	P->Attributes->SetAttributeHealth(bAdd ? FMath::Min(P->DefaultMaxHealth, P->Attributes->GetHealth() + Item.BonusHealth) : P->Attributes->GetHealth());
	P->Attributes->SetAttributeMana(P->Attributes->GetMana());
}

bool UMMOInventoryComponent::EquipItem(const FMMOItemDef& Item)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !Item.IsValid())
	{
		return false;
	}
	EnsureEquippedSized();
	const int32 Idx = (int32)Item.Slot;
	if (!EquippedIds.IsValidIndex(Idx))
	{
		return false;
	}

	// Level gate: refuse if the character is below the item's RequiredLevel. Persistence restores level
	// BEFORE re-equipping, so a legitimately-earned item still equips on load.
	if (Item.RequiredLevel > 1)
	{
		const AMMOPlayerCharacter* P = Cast<AMMOPlayerCharacter>(GetOwner());
		const int32 Lvl = (P && P->GetProgression()) ? P->GetProgression()->Level : 1;
		if (Lvl < Item.RequiredLevel)
		{
			UE_LOG(LogMMO, Log, TEXT("Equip '%s' refused: needs level %d (have %d)."),
				*Item.ItemId.ToString(), Item.RequiredLevel, Lvl);
			return false;
		}
	}

	// Swap out whatever is in the slot first (its stats come off, it goes back to the bag if room).
	if (!EquippedIds[Idx].IsNone())
	{
		UnequipSlot(Item.Slot);
	}

	EquippedIds[Idx] = Item.ItemId;
	ApplyStats(Item, /*bAdd*/true);
	RebuildVisuals();
	UE_LOG(LogMMO, Log, TEXT("Equipped %s in slot %d (maxHP now %s)."), *Item.ItemId.ToString(), Idx,
		Cast<AMMOPlayerCharacter>(GetOwner()) && Cast<AMMOPlayerCharacter>(GetOwner())->Attributes
			? *FString::SanitizeFloat(Cast<AMMOPlayerCharacter>(GetOwner())->Attributes->GetMaxHealth()) : TEXT("?"));
	return true;
}

bool UMMOInventoryComponent::EquipItemById(FName ItemId)
{
	const FMMOItemDef Item = LookupItem(ItemId);
	return Item.IsValid() ? EquipItem(Item) : false;
}

bool UMMOInventoryComponent::UnequipSlot(EMMOEquipSlot Slot)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return false;
	}
	EnsureEquippedSized();
	const int32 Idx = (int32)Slot;
	if (!EquippedIds.IsValidIndex(Idx) || EquippedIds[Idx].IsNone())
	{
		return false;
	}

	const FName Id = EquippedIds[Idx];
	const FMMOItemDef Item = LookupItem(Id);

	// Put it back in the bag; if the bag is full, refuse (so the item isn't lost).
	if (GetBagCount() >= GetBagCapacity())
	{
		return false;
	}

	ApplyStats(Item, /*bAdd*/false);
	EquippedIds[Idx] = NAME_None;
	BagItemIds.Add(Id);
	RebuildVisuals();
	OnBagChanged.Broadcast();
	return true;
}

bool UMMOInventoryComponent::AddToBagById(FName ItemId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || ItemId.IsNone())
	{
		return false;
	}
	if (GetBagCount() >= GetBagCapacity())
	{
		return false; // full
	}
	BagItemIds.Add(ItemId);
	OnBagChanged.Broadcast();
	return true;
}

int32 UMMOInventoryComponent::CountInBag(FName ItemId) const
{
	int32 N = 0;
	for (const FName& Id : BagItemIds) { if (Id == ItemId) { ++N; } }
	return N;
}

int32 UMMOInventoryComponent::RemoveFromBag(FName ItemId, int32 Count)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || ItemId.IsNone() || Count <= 0)
	{
		return 0;
	}
	int32 Removed = 0;
	for (int32 i = BagItemIds.Num() - 1; i >= 0 && Removed < Count; --i)
	{
		if (BagItemIds[i] == ItemId)
		{
			BagItemIds.RemoveAt(i);
			++Removed;
		}
	}
	if (Removed > 0) { OnBagChanged.Broadcast(); }
	return Removed;
}

bool UMMOInventoryComponent::EquipFromBag(int32 BagIndex)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !BagItemIds.IsValidIndex(BagIndex))
	{
		return false;
	}
	const FName Id = BagItemIds[BagIndex];
	const FMMOItemDef Item = LookupItem(Id);
	if (!Item.IsValid())
	{
		return false;
	}
	// Remove from the bag first (so EquipItem's swap-out has room to return the old piece), then equip.
	BagItemIds.RemoveAt(BagIndex);
	if (!EquipItem(Item))
	{
		BagItemIds.Insert(Id, FMath::Min(BagIndex, BagItemIds.Num()));
		return false;
	}
	OnBagChanged.Broadcast();
	return true;
}

void UMMOInventoryComponent::RestoreState(const TArray<FName>& InEquipped, const TArray<FName>& InBag)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	EnsureEquippedSized();

	// Strip the current loadout's stat bonuses and clear the slots (do NOT push to the bag — we are
	// about to overwrite the bag wholesale).
	for (int32 i = 0; i < EquippedIds.Num(); ++i)
	{
		if (!EquippedIds[i].IsNone())
		{
			ApplyStats(LookupItem(EquippedIds[i]), /*bAdd*/false);
			EquippedIds[i] = NAME_None;
		}
	}
	BagItemIds.Reset();

	// Re-equip each saved id: EquipItem folds the stat bonus and (for visual slots) rebuilds the mesh.
	// The slots are empty now, so no swap-out pushes anything to the bag.
	for (const FName Id : InEquipped)
	{
		if (!Id.IsNone())
		{
			EquipItemById(Id);
		}
	}

	// Restore the bag verbatim (it fit when it was saved; the belt above has already widened capacity).
	for (const FName Id : InBag)
	{
		if (!Id.IsNone())
		{
			BagItemIds.Add(Id);
		}
	}

	RebuildVisuals();
	OnBagChanged.Broadcast();
	UE_LOG(LogMMO, Log, TEXT("Inventory restored: %d equipped, %d bag."), InEquipped.Num(), BagItemIds.Num());
}

bool UMMOInventoryComponent::BuyItem(FName ItemId)
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player || !Player->HasAuthority() || ItemId.IsNone())
	{
		return false;
	}

	// Must be standing at a vendor that actually sells this item.
	const AMMOVendor* Vendor = Player->GetCurrentVendor();
	if (!Vendor || !Vendor->GetItemsForSale().Contains(ItemId))
	{
		UE_LOG(LogMMO, Log, TEXT("Buy '%s' refused: no vendor in range or not sold here."), *ItemId.ToString());
		return false;
	}

	const FMMOItemDef Item = LookupItem(ItemId);
	if (!Item.IsValid())
	{
		return false;
	}

	if (GetBagCount() >= GetBagCapacity())
	{
		UE_LOG(LogMMO, Log, TEXT("Buy '%s' refused: bag full."), *ItemId.ToString());
		return false;
	}

	UWeaponComponent* Wallet = Player->GetWeaponComponent();
	if (!Wallet)
	{
		return false;
	}
	const int32 Price = FMath::Max(0, Item.Price);
	if (Wallet->GetGold() < Price)
	{
		UE_LOG(LogMMO, Log, TEXT("Buy '%s' refused: need %d gold, have %d."), *ItemId.ToString(), Price, Wallet->GetGold());
		return false;
	}

	// Spend then grant. AddToBagById can't fail here (capacity checked above), but guard + refund anyway.
	Wallet->AddGold(-Price);
	if (!AddToBagById(ItemId))
	{
		Wallet->AddGold(Price); // refund on the unexpected failure
		return false;
	}

	UE_LOG(LogMMO, Log, TEXT("Bought '%s' for %d gold (%d left, bag %d/%d)."),
		*ItemId.ToString(), Price, Wallet->GetGold(), GetBagCount(), GetBagCapacity());
	return true;
}

void UMMOInventoryComponent::Server_EquipFromBag_Implementation(int32 BagIndex)
{
	EquipFromBag(BagIndex);
}

void UMMOInventoryComponent::Server_UnequipSlot_Implementation(EMMOEquipSlot Slot)
{
	UnequipSlot(Slot);
}

int32 UMMOInventoryComponent::GetSellValue(int32 BagIndex) const
{
	if (!BagItemIds.IsValidIndex(BagIndex))
	{
		return 0;
	}
	const FMMOItemDef Item = LookupItem(BagItemIds[BagIndex]);
	return FMath::Max(0, FMath::RoundToInt(FMath::Max(0, Item.Price) * SellPriceFraction));
}

bool UMMOInventoryComponent::SellBagItem(int32 BagIndex)
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player || !Player->HasAuthority() || !BagItemIds.IsValidIndex(BagIndex))
	{
		return false;
	}
	if (!Player->GetCurrentVendor())
	{
		UE_LOG(LogMMO, Log, TEXT("Sell refused: no vendor in range."));
		return false;
	}
	UWeaponComponent* Wallet = Player->GetWeaponComponent();
	if (!Wallet)
	{
		return false;
	}

	const FName Id = BagItemIds[BagIndex];
	const int32 Value = GetSellValue(BagIndex);
	BagItemIds.RemoveAt(BagIndex);
	OnBagChanged.Broadcast();
	Wallet->AddGold(Value);
	UE_LOG(LogMMO, Log, TEXT("Sold '%s' for %d gold (%d now, bag %d/%d)."),
		*Id.ToString(), Value, Wallet->GetGold(), GetBagCount(), GetBagCapacity());
	return true;
}

void UMMOInventoryComponent::Server_BuyItem_Implementation(FName ItemId)
{
	BuyItem(ItemId);
}

void UMMOInventoryComponent::Server_SellBagItem_Implementation(int32 BagIndex)
{
	SellBagItem(BagIndex);
}

bool UMMOInventoryComponent::BuyPotion(bool bHeal)
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player || !Player->HasAuthority())
	{
		return false;
	}
	const AMMOVendor* Vendor = Player->GetCurrentVendor();
	if (!Vendor)
	{
		return false;
	}
	const int32 Price = bHeal ? Vendor->HealPotionPrice : Vendor->ManaPotionPrice;
	if (Price <= 0)
	{
		return false; // this vendor doesn't sell that potion
	}
	UWeaponComponent* Wallet = Player->GetWeaponComponent();
	if (!Wallet || Wallet->GetGold() < Price)
	{
		UE_LOG(LogMMO, Log, TEXT("Buy %s potion refused: need %d gold, have %d."),
			bHeal ? TEXT("heal") : TEXT("mana"), Price, Wallet ? Wallet->GetGold() : 0);
		return false;
	}

	Wallet->AddGold(-Price);
	if (bHeal) { Wallet->AddHealPotions(1); } else { Wallet->AddManaPotions(1); }
	UE_LOG(LogMMO, Log, TEXT("Bought %s potion for %d gold (heal=%d mana=%d, %d gold left)."),
		bHeal ? TEXT("heal") : TEXT("mana"), Price, Wallet->GetHealPotions(), Wallet->GetManaPotions(), Wallet->GetGold());
	return true;
}

void UMMOInventoryComponent::Server_BuyPotion_Implementation(bool bHeal)
{
	BuyPotion(bHeal);
}

FName UMMOInventoryComponent::TryLootDrop()
{
	const FName Id = RollLootId();
	return (!Id.IsNone() && AddToBagById(Id)) ? Id : NAME_None;
}

FName UMMOInventoryComponent::RollLootId()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !ItemTable)
	{
		return NAME_None;
	}
	if (FMath::FRand() > LootDropChance)
	{
		return NAME_None;
	}
	TArray<FName> Rows = ItemTable->GetRowNames();
	if (Rows.Num() == 0)
	{
		return NAME_None;
	}

	// Weight the pick by rarity so commons drop often and epics/legendaries are prizes.
	auto RarityWeight = [](EMMOItemRarity R) -> float
	{
		switch (R)
		{
		case EMMOItemRarity::Uncommon:  return 50.f;
		case EMMOItemRarity::Rare:      return 22.f;
		case EMMOItemRarity::Epic:      return 8.f;
		case EMMOItemRarity::Legendary: return 2.f;
		case EMMOItemRarity::Common:
		default:                        return 100.f;
		}
	};
	float Total = 0.f;
	TArray<float> Weights;
	Weights.Reserve(Rows.Num());
	for (const FName& Row : Rows)
	{
		const float Wt = RarityWeight(LookupItem(Row).Rarity);
		Weights.Add(Wt);
		Total += Wt;
	}
	FName Pick = Rows[0];
	if (Total > 0.f)
	{
		float Roll = FMath::FRand() * Total;
		for (int32 i = 0; i < Rows.Num(); ++i)
		{
			Roll -= Weights[i];
			if (Roll <= 0.f)
			{
				Pick = Rows[i];
				break;
			}
		}
	}
	return Pick;
}

void UMMOInventoryComponent::OnRep_Equipped()
{
	// Client mirror: only the visuals need rebuilding (stats/attributes replicate on their own).
	RebuildVisuals();
}

void UMMOInventoryComponent::RebuildVisuals()
{
	EnsureEquippedSized();
	if (GetNetMode() == NM_DedicatedServer)
	{
		return; // nobody looks
	}
	SetComponentTickEnabled(true);
	if (!bVisualsBuilt) { StepLooks(LookFadeSeconds * 2.f); } // seen for the first time: already dressed
	// Tear down all visual pieces, then rebuild from the current equipped ids (equip changes are rare,
	// so a full rebuild is simplest and avoids per-slot swap bookkeeping).
	for (EMMOEquipSlot S : GVisualSlots)
	{
		DetachVisual(S);
	}
	for (EMMOEquipSlot S : GVisualSlots)
	{
		const FName Id = EquippedIds[(int32)S];
		if (!Id.IsNone())
		{
			const FMMOItemDef Item = LookupItem(Id);
			if (Item.IsValid() && MMOIsVisualSlot(Item.Slot) && Item.VisualMode != EMMOEquipVisualMode::Material)
			{
				AttachVisual(Item);
			}
		}
	}
	bVisualsBuilt = true;
}

void UMMOInventoryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	if (StepLooks(DeltaTime)) { SetComponentTickEnabled(false); }
}

bool UMMOInventoryComponent::StepLooks(float DeltaTime)
{
	const float Step = DeltaTime / FMath::Max(0.01f, LookFadeSeconds);
	bool bDone = true;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Looks); ++i)
	{
		FLookState& State = Looks[i];
		const FName Wanted = GetEquippedId(GLookSlots[i]);
		if (State.Item != Wanted)
		{
			State.Fade = FMath::Max(0.f, State.Fade - 2.f * Step);
			if (State.Fade <= 0.f)
			{
				State.Item = Wanted;
				State.Look = LookupItem(Wanted).Look;
			}
		}
		const bool bPainted = !State.Item.IsNone() && LookupItem(State.Item).VisualMode == EMMOEquipVisualMode::Material;
		if (State.Item == Wanted) { State.Fade = bPainted ? FMath::Min(1.f, State.Fade + Step) : 0.f; }
		bDone &= State.Item == Wanted && (!bPainted || State.Fade >= 1.f);
	}

	if (USkeletalMeshComponent* Mesh = GetCharacterMesh())
	{
		float Data[NumLookFloats];
		GetLookData(Data);
		for (int32 i = 0; i < NumLookFloats; ++i) { Mesh->SetCustomPrimitiveDataFloat(FirstLookIndex + i, Data[i]); }
	}
	return bDone;
}

void UMMOInventoryComponent::GetLookData(float (&Out)[NumLookFloats]) const
{
	for (int32 i = 0; i < UE_ARRAY_COUNT(Looks); ++i)
	{
		const FMMOItemLook& L = Looks[i].Look;
		auto Bits = [](float V, int32 Max) { return FMath::RoundToInt(FMath::Clamp(V, 0.f, 1.f) * Max); };
		// Whole numbers below 2^24 survive a float exactly.
		Out[i * 2] = float(Bits(L.Color.R, 255) * 65536 + Bits(L.Color.G, 255) * 256 + Bits(L.Color.B, 255));
		Out[i * 2 + 1] = float(int32(L.Pattern) + Bits(L.Metallic, 15) * 4 + Bits(L.Roughness, 15) * 64
			+ Bits(L.Glow, 15) * 1024 + Bits(Looks[i].Fade, 63) * 16384);
	}
}

void UMMOInventoryComponent::AttachVisual(const FMMOItemDef& Item)
{
	USkeletalMeshComponent* Mesh = GetCharacterMesh();
	if (!Mesh)
	{
		return;
	}
	DetachVisual(Item.Slot);

	const FAttachmentTransformRules Rules(EAttachmentRule::SnapToTarget, EAttachmentRule::SnapToTarget, EAttachmentRule::KeepWorld, false);
	USceneComponent* Made = nullptr;

	if (Item.VisualMode == EMMOEquipVisualMode::SkeletalMesh && Item.SkeletalMeshVisual)
	{
		USkeletalMeshComponent* SK = NewObject<USkeletalMeshComponent>(GetOwner());
		SK->SetSkeletalMesh(Item.SkeletalMeshVisual);
		SK->SetupAttachment(Mesh, Item.AttachSocket);
		SK->RegisterComponent();
		SK->AttachToComponent(Mesh, Rules, Item.AttachSocket);
		SK->SetLeaderPoseComponent(Mesh); // deform with the body animation
		Made = SK;
	}
	else if (Item.VisualMode == EMMOEquipVisualMode::InstancedStaticMesh && Item.StaticMeshVisual)
	{
		UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(GetOwner());
		ISM->SetStaticMesh(Item.StaticMeshVisual);
		ISM->SetupAttachment(Mesh, Item.AttachSocket);
		ISM->RegisterComponent();
		ISM->AttachToComponent(Mesh, Rules, Item.AttachSocket);
		// The ISM component rides the bone (attachment); the single instance sits at the item's offset.
		ISM->AddInstance(FTransform(Item.AttachOffsetRotation, Item.AttachOffsetLocation, Item.AttachScale));
		Made = ISM;
	}
	else if (Item.StaticMeshVisual)
	{
		UStaticMeshComponent* SM = NewObject<UStaticMeshComponent>(GetOwner());
		SM->SetStaticMesh(Item.StaticMeshVisual);
		SM->SetupAttachment(Mesh, Item.AttachSocket);
		SM->RegisterComponent();
		SM->AttachToComponent(Mesh, Rules, Item.AttachSocket);
		SM->SetRelativeTransform(FTransform(Item.AttachOffsetRotation, Item.AttachOffsetLocation, Item.AttachScale));
		Made = SM;
	}

	if (Made)
	{
		VisualComps.Add(Item.Slot, Made);
	}
}

void UMMOInventoryComponent::DetachVisual(EMMOEquipSlot Slot)
{
	if (TObjectPtr<USceneComponent>* Found = VisualComps.Find(Slot))
	{
		if (*Found)
		{
			(*Found)->DestroyComponent();
		}
		VisualComps.Remove(Slot);
	}
}
