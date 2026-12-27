// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Inventory/MMOInventoryComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Store/MMOVendor.h"
#include "Progression/MMOProgressionComponent.h"
#include "Components/WeaponComponent.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/Character.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/DataTable.h"
#include "Items/MMOEquipSounds.h"
#include "Misc/PackageName.h"
#include "Kismet/GameplayStatics.h"
#include "Settings/MMOModuleSettings.h"
#include "Sound/SoundBase.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

namespace
{
	/** Painted by the body material, in the order the material expects. */
	const EMMOEquipSlot GLookSlots[] = { EMMOEquipSlot::Helmet, EMMOEquipSlot::Chest, EMMOEquipSlot::Gloves, EMMOEquipSlot::Belt, EMMOEquipSlot::Legs, EMMOEquipSlot::Feet };
	static_assert(UE_ARRAY_COUNT(GLookSlots) * 2 == UMMOInventoryComponent::NumLookFloats);
	constexpr int32 GNumSlots = MMONumEquipSlots;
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
	if (Item.Consumable.IsValid()) { return false; }
	EnsureEquippedSized();
	const int32 Idx = (int32)Item.Slot;
	if (!EquippedIds.IsValidIndex(Idx))
	{
		return false;
	}

	if (Item.bMaterial) { return false; }

	// Level gate: refuse if the character is below the item's RequiredLevel. Persistence restores level
	// BEFORE re-equipping, so a legitimately-earned item still equips on load.
	if (GetNeededLevel(Item) > 1)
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

	if (const AMMOPlayerCharacter* P = Cast<AMMOPlayerCharacter>(GetOwner()); P && P->GetClasses() && !SuitsClass(Item))
	{
		UE_LOG(LogMMO, Log, TEXT("Equip '%s' refused: not for the class %s."), *Item.ItemId.ToString(), *P->GetClasses()->GetChosenClass().ToString());
		return false;
	}

	// Swap out whatever is in the slot first (its stats come off, it goes back to the bag if room).
	if (!EquippedIds[Idx].IsNone())
	{
		UnequipSlot(Item.Slot);
	}

	EquippedIds[Idx] = Item.ItemId;
	ApplyStats(Item, /*bAdd*/true);
	RefreshSetBonus();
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
	RefreshSetBonus();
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
	if (LookupItem(ItemId).Consumable.IsValid())
	{
		const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
		return Player && Player->GetSupplies()->Add(ItemId);
	}
	if (LookupItem(ItemId).bMaterial)
	{
		const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
		if (Player) { Player->GetProfessions()->AddMaterial(ItemId, 1); }
		return Player != nullptr;
	}
	if (GetBagCount() >= GetBagCapacity())
	{
		return false; // full
	}
	BagItemIds.Add(ItemId);
	OnBagChanged.Broadcast();
	return true;
}

bool UMMOInventoryComponent::Give(FName ItemId, int32 Count, FText& OutWhy)
{
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	const FMMOItemDef Item = LookupItem(ItemId);
	if (!Player || !Player->HasAuthority() || !Item.IsValid() || Count < 1) { return false; }
	if (Item.bMaterial)
	{
		// What is beyond the stack would be lost, and it may have been paid for.
		if (Player->GetProfessions()->GetMaterialCount(ItemId) + Count > UMMOProfessionComponent::MaxStack) { OutWhy = NSLOCTEXT("MMO", "BagFull", "Your bag is full"); return false; }
		Player->GetProfessions()->AddMaterial(ItemId, Count);
		return true;
	}
	if (Item.Consumable.IsValid())
	{
		if (Player->GetSupplies()->HasRoomFor(ItemId) && Player->GetSupplies()->GetCount(ItemId) + Count <= UMMOSupplyComponent::MaxCount) { return Player->GetSupplies()->Add(ItemId, Count); }
		OutWhy = NSLOCTEXT("MMO", "SuppliesFull", "There is no room left on the supply bar");
		return false;
	}
	if (GetBagCount() + Count > GetBagCapacity()) { OutWhy = NSLOCTEXT("MMO", "BagFull", "Your bag is full"); return false; }
	for (int32 i = 0; i < Count; ++i) { BagItemIds.Add(ItemId); }
	OnBagChanged.Broadcast();
	return true;
}

bool UMMOInventoryComponent::TakeFromBag(int32 BagIndex, FName ItemId)
{
	if (!GetOwner()->HasAuthority() || !BagItemIds.IsValidIndex(BagIndex) || BagItemIds[BagIndex] != ItemId) { return false; }
	BagItemIds.RemoveAt(BagIndex);
	OnBagChanged.Broadcast();
	return true;
}

// ---- Sets ----

const FMMOItemSet* UMMOInventoryComponent::FindSet(FName SetId) const
{
	return SetTable && !SetId.IsNone() ? SetTable->FindRow<FMMOItemSet>(SetId, TEXT("MMOSets"), false) : nullptr;
}

int32 UMMOInventoryComponent::CountWorn(FName SetId) const
{
	int32 Num = 0;
	for (const FName Id : EquippedIds) { Num += !Id.IsNone() && !SetId.IsNone() && LookupItem(Id).SetId == SetId; }
	return Num;
}

void UMMOInventoryComponent::RefreshSetBonus()
{
	AMMOPlayerCharacter* P = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!P || !P->Attributes || !P->HasAuthority()) { return; }
	TSet<FName> Sets;
	for (const FName Id : EquippedIds) { if (const FName Set = Id.IsNone() ? NAME_None : LookupItem(Id).SetId; !Set.IsNone()) { Sets.Add(Set); } }
	float Health = 0.f, Mana = 0.f, Power = 0.f;
	for (const FName Id : Sets)
	{
		const FMMOItemSet* Set = FindSet(Id);
		const int32 Worn = Set ? CountWorn(Id) : 0;
		if (!Set) { continue; }
		for (const FMMOSetBonus& Bonus : Set->Bonuses)
		{
			if (Worn < Bonus.Pieces) { continue; }
			Health += Bonus.Health;
			Mana += Bonus.Mana;
			Power += Bonus.Power;
		}
	}
	SetPower = Power;
	if (Health == SetHealth && Mana == SetMana) { return; }
	FMMOItemDef Change;
	Change.BonusHealth = Health - SetHealth;
	Change.BonusMana = Mana - SetMana;
	SetHealth = Health;
	SetMana = Mana;
	ApplyStats(Change, true);
}

bool UMMOInventoryComponent::SuitsClass(const FMMOItemDef& Item) const
{
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	const UMMOClassComponent* Classes = Player ? Player->GetClasses() : nullptr;
	if (!Classes) { return true; }
	const FName Chosen = Classes->GetChosenClass();
	if (!Item.ForClass.IsNone() && !Chosen.IsNone() && Item.ForClass != Chosen) { return false; }
	return Item.Slot != EMMOEquipSlot::Weapon || Classes->AllowsWeapon(Item.WeaponStyle);
}

int32 UMMOInventoryComponent::GetNeededLevel(const FMMOItemDef& Item) const
{
	return !Item.SetId.IsNone() && UMMOModuleSettings::Get()->bTryOutSets ? 1 : Item.RequiredLevel;
}

void UMMOInventoryComponent::GiveClassSets(bool bOnlyLegsAndFeet)
{
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player || !Player->HasAuthority() || !ItemTable || !UMMOModuleSettings::Get()->bTryOutSets) { return; }
	const UMMOClassComponent* Classes = Player->GetClasses();
	const UMMOClassData* Class = Classes ? Classes->GetCurrentClass() : nullptr;
	const FName Mine = Classes && !Classes->GetChosenClass().IsNone() ? Classes->GetChosenClass() : Class ? Class->Id : NAME_None;
	int32 Num = 0;
	ItemTable->ForeachRow<FMMOItemDef>(TEXT("MMOSets"), [&](const FName& Id, const FMMOItemDef& Item)
	{
		if (bOnlyLegsAndFeet && Item.Slot != EMMOEquipSlot::Legs && Item.Slot != EMMOEquipSlot::Feet) { return; }
		if (Item.SetId.IsNone() || Item.ForClass != Mine || EquippedIds.Contains(Id) || BagItemIds.Contains(Id)) { return; }
		BagItemIds.Add(Id); // also beyond the size of the bag
		++Num;
	});
	OnBagChanged.Broadcast();
	UE_LOG(LogMMO, Log, TEXT("%d set pieces for the class %s to try out."), Num, *Mine.ToString());
}

int32 UMMOInventoryComponent::CountInBag(FName ItemId) const
{
	int32 N = 0;
	if (const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner()); Player && Player->GetProfessions()) { N = Player->GetProfessions()->GetMaterialCount(ItemId); }
	for (const FName& Id : BagItemIds) { if (Id == ItemId) { ++N; } }
	return N;
}

int32 UMMOInventoryComponent::RemoveFromBag(FName ItemId, int32 Count)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || ItemId.IsNone() || Count <= 0)
	{
		return 0;
	}
	if (LookupItem(ItemId).bMaterial)
	{
		UMMOProfessionComponent* Materials = Cast<AMMOPlayerCharacter>(GetOwner())->GetProfessions();
		const int32 Num = FMath::Min(Count, Materials->GetMaterialCount(ItemId));
		return Materials->TakeMaterial(ItemId, Num) ? Num : 0;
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
	RefreshSetBonus();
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

	if (Item.Consumable.IsValid() ? !Player->GetSupplies()->HasRoomFor(ItemId) : !Item.bMaterial && GetBagCount() >= GetBagCapacity())
	{
		Player->Client_Notice(Item.Consumable.IsValid() ? NSLOCTEXT("MMO", "SuppliesFull", "There is no room left on the supply bar") : NSLOCTEXT("MMO", "BagFull", "Your bag is full"));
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
		const FMMOItemDef Item = LookupItem(Row);
		const float Wt = Item.bMaterial || Item.bCrafted ? 0.f : RarityWeight(Item.Rarity);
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
			if (Roll <= 0.f && Weights[i] > 0.f)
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
	if (USkeletalMeshComponent* Body = GetCharacterMesh(); Body && DressedIds != EquippedIds)
	{
		if (bVisualsBuilt) { PlayChangeSound(*Body); }
		// Equipment changes rarely, so everything is taken off and put on again.
		for (USceneComponent* Old : VisualComps) { if (Old) { Old->DestroyComponent(); } }
		VisualComps.Reset();
		Dress(*Body, VisualComps);
		DressedIds = EquippedIds;
		if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner())) { Player->RefreshAppearance(); } // a helmet covers the hair
		PartsFade = bVisualsBuilt ? 0.f : 1.f;
		for (USceneComponent* Part : VisualComps)
		{
			if (UPrimitiveComponent* Mesh = Cast<UPrimitiveComponent>(Part)) { Mesh->SetOwnerNoSee(Body->bOwnerNoSee); Mesh->SetCustomPrimitiveDataFloat(7, PartsFade); }
			Part->SetVisibility(Body->IsVisible());
		}
	}
	bVisualsBuilt = true;
	if (bWeaponSlung) { bWeaponSlung = false; SetWeaponSlung(true); }
}

void UMMOInventoryComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	const bool bLooksDone = StepLooks(DeltaTime);
	if (PartsFade < 1.f)
	{
		PartsFade = FMath::Min(1.f, PartsFade + DeltaTime / FMath::Max(0.01f, LookFadeSeconds));
		for (USceneComponent* Part : VisualComps)
		{
			if (UPrimitiveComponent* Mesh = Cast<UPrimitiveComponent>(Part)) { Mesh->SetCustomPrimitiveDataFloat(7, PartsFade); }
		}
	}
	if (bLooksDone && PartsFade >= 1.f) { SetComponentTickEnabled(false); }
}

void UMMOInventoryComponent::PlayChangeSound(const USceneComponent& Where)
{
	// A whole set at once (loading, a preset) is one sound, not ten.
	EMMOEquipSound Kind = EMMOEquipSound::Remove;
	for (int32 i = 0; i < EquippedIds.Num(); ++i)
	{
		if (!EquippedIds[i].IsNone() && (!DressedIds.IsValidIndex(i) || DressedIds[i] != EquippedIds[i])) { Kind = LookupItem(EquippedIds[i]).GetEquipSound(); }
	}
	LastSound = Kind;
	const TSoftObjectPtr<UMMOEquipSounds>& Wanted = UMMOModuleSettings::Get()->EquipSounds;
	const UMMOEquipSounds* Set = FPackageName::DoesPackageExist(Wanted.GetLongPackageName()) ? Wanted.LoadSynchronous() : nullptr;
	if (!Set) { Set = LoadObject<UMMOEquipSounds>(nullptr, TEXT("/MMOModule/MMOModule/Audio/DA_MMO_EquipSounds_Free.DA_MMO_EquipSounds_Free")); } // an edition without the recorded ones
	const TObjectPtr<USoundBase>* Sound = Set ? Set->Sounds.Find(Kind) : nullptr;
	if (Sound && *Sound)
	{
		UGameplayStatics::PlaySoundAtLocation(this, *Sound, Where.GetComponentLocation() + FVector(0.0, 0.0, 100.0), 1.f, FMath::FRandRange(0.95f, 1.05f), 0.f, Set->Attenuation);
	}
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

static void PackLook(const FMMOItemLook& L, float Fade, float* Out)
{
	const auto Bits = [](float V, int32 Max) { return FMath::RoundToInt(FMath::Clamp(V, 0.f, 1.f) * Max); };
	// Whole numbers below 2^24 survive a float exactly.
	Out[0] = float(Bits(L.Color.R, 255) * 65536 + Bits(L.Color.G, 255) * 256 + Bits(L.Color.B, 255));
	Out[1] = float(int32(L.Pattern) + Bits(L.Metallic, 15) * 4 + Bits(L.Roughness, 15) * 64 + Bits(L.Glow, 15) * 1024 + Bits(Fade, 63) * 16384);
}

void UMMOInventoryComponent::GetLookData(float (&Out)[NumLookFloats]) const
{
	for (int32 i = 0; i < UE_ARRAY_COUNT(Looks); ++i) { PackLook(Looks[i].Look, Looks[i].Fade, &Out[i * 2]); }
}

void UMMOInventoryComponent::GetLookDataOf(const TArray<FName>& Ids, float (&Out)[NumLookFloats]) const
{
	for (float& Each : Out) { Each = 0.f; }
	for (const FName Id : Ids)
	{
		const FMMOItemDef Item = LookupItem(Id);
		for (int32 i = 0; i < UE_ARRAY_COUNT(GLookSlots); ++i)
		{
			if (Item.IsValid() && Item.Slot == GLookSlots[i] && Item.VisualMode == EMMOEquipVisualMode::Material) { PackLook(Item.Look, 1.f, &Out[i * 2]); }
		}
	}
}

bool UMMOInventoryComponent::HidesHair(const TArray<FName>& Ids) const
{
	return Ids.ContainsByPredicate([this](FName Id) { const FMMOItemDef Item = LookupItem(Id); return Item.IsValid() && Item.Slot == EMMOEquipSlot::Helmet && !Item.bShowsHair; });
}

void UMMOInventoryComponent::SetWeaponHidden(bool bHidden)
{
	for (USceneComponent* Part : VisualComps)
	{
		if (Part && Part->ComponentHasTag(TEXT("Weapon"))) { Part->SetHiddenInGame(bHidden); }
	}
}

void UMMOInventoryComponent::SetWeaponSlung(bool bSlung)
{
	if (bWeaponSlung == bSlung) { return; }
	bWeaponSlung = bSlung;
	USkeletalMeshComponent* Body = GetCharacterMesh();
	if (!bSlung || !Body || !Body->GetSkeletalMeshAsset())
	{
		for (const FHeldPart& Held : HeldParts)
		{
			if (!Held.Part.IsValid() || !Body) { continue; }
			Held.Part->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform, Held.Bone);
			Held.Part->SetRelativeTransform(Held.Offset);
		}
		HeldParts.Reset();
		return;
	}
	static const FName Back(TEXT("spine_05"));
	const FReferenceSkeleton& Skeleton = Body->GetSkeletalMeshAsset()->GetRefSkeleton();
	const int32 Bone = Skeleton.FindBoneIndex(Back);
	if (Bone == INDEX_NONE) { return; }
	FTransform Spine = FTransform::Identity;
	for (int32 i = Bone; i != INDEX_NONE; i = Skeleton.GetParentIndex(i)) { Spine = Spine * Skeleton.GetRefBonePose()[i]; }

	HeldParts.Reset();
	TMap<FName, FTransform> Moves; // what one hand holds stays together
	TArray<USceneComponent*> Parts;
	for (USceneComponent* Part : VisualComps) { if (Part && Part->ComponentHasTag(TEXT("Weapon"))) { Parts.Add(Part); } }
	auto Size = [](const USceneComponent* Part) { return Part->CalcBounds(FTransform(FQuat::Identity, FVector::ZeroVector, Part->GetRelativeScale3D())).BoxExtent.GetMax(); };
	Parts.Sort([&Size](const USceneComponent& A, const USceneComponent& B) { return Size(&A) > Size(&B); });
	for (USceneComponent* Part : Parts)
	{
		const FName Hand = Part->GetAttachSocketName();
		const FTransform Held = Part->GetRelativeTransform();
		HeldParts.Add({ Part, Hand, Held });
		if (!Moves.Contains(Hand))
		{
			// The long side goes across the back with the grip at the shoulder, the flat side lies on it.
			const FBoxSphereBounds Box = Part->CalcBounds(FTransform(FQuat::Identity, FVector::ZeroVector, Held.GetScale3D()));
			const FVector E = Box.BoxExtent;
			const int32 Thin = E.X <= E.Y && E.X <= E.Z ? 0 : E.Y <= E.Z ? 1 : 2;
			int32 Long = (Thin + 1) % 3;
			if (E[(Thin + 2) % 3] > E[Long]) { Long = (Thin + 2) % 3; }
			FVector LongAxis = FVector::ZeroVector, ThinAxis = FVector::ZeroVector;
			LongAxis[Long] = Box.Origin[Long] < 0.0 ? -1.0 : 1.0;
			ThinAxis[Thin] = 1.0;
			const double Side = Moves.IsEmpty() ? 1.0 : -1.0;
			const FVector Down = FVector(0.55 * Side, 0.0, -0.835);
			const FQuat Turn = FRotationMatrix::MakeFromXZ(Down, FVector(0.0, -1.0, 0.0)).ToQuat() * FRotationMatrix::MakeFromXZ(LongAxis, ThinAxis).ToQuat().Inverse();
			const FVector Middle(0.0, -17.0 - E[Thin] - 3.0 * Moves.Num(), FMath::Max(124.0, 96.0 + E[Long] * 0.835));
			Moves.Add(Hand, FTransform(Held.GetRotation(), Held.GetLocation()).Inverse() * FTransform(Turn, Middle - Turn.RotateVector(Box.Origin)) * Spine.Inverse());
		}
		Part->AttachToComponent(Body, FAttachmentTransformRules::KeepRelativeTransform, Back);
		Part->SetRelativeTransform(Held * Moves[Hand]);
	}
}

void UMMOInventoryComponent::DressIn(const TArray<FName>& Ids, USkeletalMeshComponent& Body, TArray<TObjectPtr<USceneComponent>>& Out) const
{
	AActor* Wearer = Body.GetOwner();
	bool bWeapon = false;
	auto Attach = [&](UPrimitiveComponent* Made, FName Bone, const FTransform& Offset)
	{
		if (bWeapon) { Made->ComponentTags.Add(TEXT("Weapon")); }
		Made->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Made->SetCanEverAffectNavigation(false);
		Made->SetReceivesDecals(false);
		Made->SetupAttachment(&Body, Bone);
		Made->SetRelativeTransform(Offset);
		Made->RegisterComponent();
		Out.Add(Made);
	};
	for (const FName Id : Ids)
	{
		const FMMOItemDef Item = LookupItem(Id);
		if (!Item.IsValid()) { continue; }
		bWeapon = Item.Slot == EMMOEquipSlot::Weapon;

		const FTransform Offset(Item.AttachOffsetRotation, Item.AttachOffsetLocation, Item.AttachScale);
		if (Item.VisualMode == EMMOEquipVisualMode::SkeletalMesh && Item.SkeletalMeshVisual)
		{
			USkeletalMeshComponent* Mesh = NewObject<USkeletalMeshComponent>(Wearer);
			Mesh->SetSkeletalMesh(Item.SkeletalMeshVisual);
			Attach(Mesh, Item.AttachSocket, FTransform::Identity);
			Mesh->SetLeaderPoseComponent(&Body); // deform with the body animation
		}
		else if (Item.VisualMode == EMMOEquipVisualMode::InstancedStaticMesh && Item.StaticMeshVisual)
		{
			UInstancedStaticMeshComponent* Mesh = NewObject<UInstancedStaticMeshComponent>(Wearer);
			Mesh->SetStaticMesh(Item.StaticMeshVisual);
			Attach(Mesh, Item.AttachSocket, FTransform::Identity);
			Mesh->AddInstance(Offset);
		}
		else if (Item.VisualMode == EMMOEquipVisualMode::StaticMesh && Item.StaticMeshVisual)
		{
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Wearer);
			Mesh->SetStaticMesh(Item.StaticMeshVisual);
			Attach(Mesh, Item.AttachSocket, Offset);
		}
		for (const FMMOItemPart& Part : Item.Parts)
		{
			if (!Part.Mesh) { continue; }
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(Wearer);
			Mesh->SetStaticMesh(Part.Mesh);
			Attach(Mesh, Part.Bone, Part.Offset);
			const float Look[] = { Item.Look.Color.R, Item.Look.Color.G, Item.Look.Color.B, Item.Look.Metallic, Item.Look.Roughness, Item.Look.Glow, float(Item.Look.Pattern), 1.f };
			for (int32 i = 0; i < UE_ARRAY_COUNT(Look); ++i) { Mesh->SetCustomPrimitiveDataFloat(i, Look[i]); }
		}
	}
}

FName UMMOInventoryComponent::FindSimplestWeapon() const
{
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	return Player && Player->GetClasses() ? FindSimplestWeapon([Player](EMMOWeaponStyle Style) { return Player->GetClasses()->AllowsWeapon(Style); }) : FName();
}

TArray<FName> UMMOInventoryComponent::GetShowcase(const UMMOClassData& Class) const
{
	TMap<EMMOEquipSlot, TPair<int32, FName>> Best;
	if (ItemTable)
	{
		ItemTable->ForeachRow<FMMOItemDef>(TEXT("GetShowcase"), [&](const FName& Row, const FMMOItemDef& Item)
		{
			if (Item.SetId.IsNone() || Item.ForClass != Class.Id || Item.Slot == EMMOEquipSlot::Helmet) { return; }
			const TPair<int32, FName>* Old = Best.Find(Item.Slot);
			if (!Old || Item.RequiredLevel < Old->Key) { Best.Add(Item.Slot, { Item.RequiredLevel, Row }); }
		});
	}
	TArray<FName> Out;
	for (const auto& Each : Best) { Out.Add(Each.Value.Value); }
	if (!Best.Contains(EMMOEquipSlot::Weapon)) { Out.Add(FindSimplestWeapon([&Class](EMMOWeaponStyle Style) { return Class.WeaponStyles.Contains(Style); })); }
	return Out;
}

FName UMMOInventoryComponent::FindSimplestWeapon(TFunctionRef<bool(EMMOWeaponStyle)> Allows) const
{
	FName Best;
	int32 Least = MAX_int32;
	if (!ItemTable) { return Best; }
	ItemTable->ForeachRow<FMMOItemDef>(TEXT("FindSimplestWeapon"), [&](const FName& Row, const FMMOItemDef& Item)
	{
		const int32 Worth = Item.RequiredLevel * 100000 + int32(Item.Rarity) * 10000 + FMath::Min(9999, Item.Price);
		if (Item.Slot == EMMOEquipSlot::Weapon && !Item.Consumable.IsValid() && Item.RequiredLevel <= 1 && Worth < Least && Allows(Item.WeaponStyle)) { Best = Row; Least = Worth; }
	});
	return Best;
}

void UMMOInventoryComponent::GiveStartItems()
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || BagItemIds.Num() || EquippedIds.ContainsByPredicate([](FName Id) { return !Id.IsNone(); })) { return; }
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	const UMMOClassComponent* Classes = Player ? Player->GetClasses() : nullptr;
	if (Classes && Classes->GetClassData(Classes->FindClass(Classes->GetChosenClass()))) { EquipItemById(FindSimplestWeapon()); }
	for (const FName Id : StartItems)
	{
		const FMMOItemDef Item = LookupItem(Id);
		if (Item.IsValid() && Item.Slot == EMMOEquipSlot::Weapon && Classes && !Classes->AllowsWeapon(Item.WeaponStyle)) { continue; }
		if (Item.IsValid() && (IsSlotEquipped(Item.Slot) || !EquipItem(Item))) { AddToBagById(Id); }
	}
}
