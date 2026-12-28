// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOHUD.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOSpells.h"
#include "Status/MMOStatusComponent.h"
#include "Components/WeaponComponent.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Guild/MMOGuildComponent.h"
#include "Quests/MMOContracts.h"
#include "Input/MMOControls.h"
#include "Instances/MMOArenaComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Party/MMOGroupFinder.h"
#include "Party/MMOPartyComponent.h"
#include "Instances/MMOArenaInstance.h"
#include "Instances/MMODungeonInstance.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Items/MMOItemTypes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Professions/MMOProfessionComponent.h"
#include "Progression/MMOProgressionComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Store/MMOVendor.h"
#include "Talents/MMOTalentComponent.h"
#include "Trade/MMOTradeComponent.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOLanguage.h"
#include "UI/MMOLook.h"
#include "UI/MMOIcons.h"
#include "UI/MMOPreviewStage.h"

using namespace MMOHUDText;

namespace
{
	const FLinearColor Soft(0.68f, 0.7f, 0.76f);
	const FLinearColor Green(0.04f, 0.2f, 0.07f);
	const FLinearColor Red(0.3f, 0.04f, 0.03f);
}

void AMMOHUD::BagGrid(const UMMOInventoryComponent& Bag, const TCHAR* Prefix, float X, float Y, float W, float H, const TCHAR* Materials, const TCHAR* Supplies)
{
	const TArray<FName> Ids = Bag.GetBagItemIds();
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	// Stacks come first, they are few.
	struct FStack { FString Box; FMMOSupply What; };
	TArray<FStack> Stacks;
	auto Add = [&Stacks](const TCHAR* Name, const TArray<FMMOSupply>& All) { for (int32 i = 0; Name && i < All.Num(); ++i) { Stacks.Add({ FString::Printf(TEXT("%s%d"), Name, i), All[i] }); } };
	if (Player) { Add(Materials, Player->GetProfessions()->GetMaterials()); Add(Supplies, Player->GetSupplies()->GetSupplies()); }
	const int32 Slots = FMath::Max3(1, Bag.GetBagCapacity(), Ids.Num()) + Stacks.Num();
	const float Gap = 5.f;
	int32 Columns = 6;
	float Size = 0.f;
	for (int32 Try = 6; Try <= 24; ++Try)
	{
		const int32 Rows = FMath::DivideAndRoundUp(Slots, Try);
		const float Fits = FMath::Min3((W + Gap) / Try - Gap, (H + Gap) / Rows - Gap, 64.f);
		if (Fits > Size) { Size = Fits; Columns = Try; }
	}
	X += (W - Columns * (Size + Gap) + Gap) * 0.5f;
	const int32 Level = Player && Player->GetProgression() ? Player->GetProgression()->Level : 1;
	for (int32 Cell = 0; Cell < Slots; ++Cell)
	{
		const float CX = X + (Cell % Columns) * (Size + Gap), CY = Y + (Cell / Columns) * (Size + Gap);
		if (Stacks.IsValidIndex(Cell))
		{
			const FMMOItemDef Stuff = Bag.GetItemDef(Stacks[Cell].What.ItemId);
			ItemSlot(Stacks[Cell].Box, CX, CY, Size, &Stuff, EMMOIcon::Count);
			Text(FString::FromInt(Stacks[Cell].What.Count), CX + Size - 4.f, CY + Size - 15.f, FMath::Min(10.f, Size * 0.24f), FLinearColor::White, 1.f, true);
			continue;
		}
		const int32 i = Cell - Stacks.Num();
		const FMMOItemDef Item = Ids.IsValidIndex(i) ? Bag.GetItemDef(Ids[i]) : FMMOItemDef();
		ItemSlot(FString::Printf(TEXT("%s%d"), Prefix, i), CX, CY, Size,
			Item.IsValid() ? &Item : nullptr, EMMOIcon::Count, Bag.GetNeededLevel(Item) <= Level && Suits(Item));
	}
}

// ---- Inventory --------------------------------------------------------------------------------

void AMMOHUD::DrawInventory(AMMOPlayerCharacter* Player)
{
	const UMMOInventoryComponent* Inv = Player->GetInventory();
	if (!Inv) { return; }
	const float W = 456.f, H = 792.f, X = ViewW - W - 20.f, Y = 14.f;
	Window(Say(NSLOCTEXT("MMOHUD", "Equipment", "Equipment")), EMMOIcon::Bag, X, Y, W, H, TEXT("close_inventory"));

	// The figure, turned by dragging.
	const float FigureW = 250.f, FigureH = FigureW * 900.f / 640.f, MidX = X + W * 0.5f, MidY = Y + 54.f + FigureH * 0.5f;
	if (!Preview && GetWorld())
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Preview = GetWorld()->SpawnActor<AMMOPreviewStage>(FVector(0.0, 0.0, -60000.0), FRotator::ZeroRotator, Params);
	}
	Box(TEXT("preview"), MidX - FigureW * 0.5f, MidY - FigureH * 0.5f, FigureW, FigureH, 0);
	if (Preview)
	{
		if (IsHovered(TEXT("preview")) && GetOwningPlayerController()->IsInputKeyDown(EKeys::LeftMouseButton)) { Preview->Turn((LastPointerX - Pointer.X) * 0.7f); }
		Preview->Show(*Player);
		if (FigureMaterial && Preview->GetPicture())
		{
			if (!Figure) { Figure = UMaterialInstanceDynamic::Create(FigureMaterial, this); }
			Figure->SetTextureParameterValue(TEXT("Figure"), Preview->GetPicture());
			Tile(Figure, MidX - FigureW * 0.5f, MidY - FigureH * 0.5f, FigureW, FigureH, FLinearColor::White, 0, 0);
		}
	}

	// Worn things in a circle around it, roughly where they belong.
	static const struct { EMMOEquipSlot Slot; EMMOIcon Symbol; float Angle; } Around[] =
	{
		{ EMMOEquipSlot::Helmet, EMMOIcon::Helm, -72.f }, { EMMOEquipSlot::Necklace, EMMOIcon::Necklace, -36.f },
		{ EMMOEquipSlot::Belt, EMMOIcon::Belt, 0.f }, { EMMOEquipSlot::Ring2, EMMOIcon::Ring, 36.f }, { EMMOEquipSlot::Feet, EMMOIcon::Boot, 72.f },
		{ EMMOEquipSlot::Legs, EMMOIcon::Trousers, 108.f }, { EMMOEquipSlot::Ring1, EMMOIcon::Ring, 144.f }, { EMMOEquipSlot::Weapon, EMMOIcon::Sword, 180.f },
		{ EMMOEquipSlot::Gloves, EMMOIcon::Gauntlet, 216.f }, { EMMOEquipSlot::Chest, EMMOIcon::Plate, 252.f },
	};
	const float Size = 62.f;
	for (const auto& Place : Around)
	{
		float Sin, Cos;
		FMath::SinCos(&Sin, &Cos, FMath::DegreesToRadians(Place.Angle));
		const float SX = MidX + 180.f * Cos - Size * 0.5f, SY = MidY + 156.f * Sin - Size * 0.5f;
		const FMMOItemDef Item = Inv->GetItemDef(Inv->GetEquippedId(Place.Slot));
		ItemSlot(FString::Printf(TEXT("equip_%d"), int32(Place.Slot)), SX, SY, Size, Item.IsValid() ? &Item : nullptr, Place.Symbol);
	}

	// Values in one line, then the bag.
	float RowY = Y + 58.f + FigureH;
	if (Player->Attributes)
	{
		float Damage, Interval, Range;
		Player->GetAttackStats(Damage, Interval, Range);
		const float Column = (W - 40.f) / 3.f;
		auto Value = [&](int32 i, EMMOIcon Symbol, const FLinearColor& Color, const FString& String)
		{
			const float VX = X + 20.f + i * Column;
			Icon(Symbol, VX, RowY, 22.f, Color);
			Text(String, VX + 27.f, RowY + 2.f, 10.5f, FLinearColor(0.92f, 0.92f, 0.95f), 0.f, true);
		};
		Value(0, EMMOIcon::Heart, FLinearColor(0.95f, 0.15f, 0.1f), FString::Printf(TEXT("%.0f"), Player->Attributes->GetMaxHealth()));
		Value(1, EMMOIcon::Drop, FLinearColor(0.2f, 0.45f, 1.f), FString::Printf(TEXT("%.0f"), Player->Attributes->GetMaxMana()));
		Value(2, EMMOIcon::Sword, FLinearColor(0.8f, 0.82f, 0.88f), FString::Printf(TEXT("%.1f / s"), Damage / FMath::Max(0.1f, Interval)));
	}
	RowY += 30.f;
	Heading(Say(NSLOCTEXT("MMOHUD", "BagNN", "Bag   {0} / {1}"), Inv->GetBagCount(), Inv->GetBagCapacity()), X + 14.f, RowY, W - 28.f);
	if (Player->GetWeaponComponent()) { Money(Player->GetWeaponComponent()->GetGold(), X + W - 24.f, RowY + 2.f, 12.f, 1.f); }
	RowY += 30.f;
	BagGrid(*Inv, TEXT("bag_"), X + 16.f, RowY, W - 32.f, Y + H - 16.f - RowY, TEXT("mat_"));
}

// ---- Store ------------------------------------------------------------------------------------

void AMMOHUD::DrawStore(AMMOPlayerCharacter* Player)
{
	const AMMOVendor* Vendor = Player->GetCurrentVendor();
	const UMMOInventoryComponent* Inv = Player->GetInventory();
	const UWeaponComponent* Wallet = Player->GetWeaponComponent();
	if (!Vendor || !Inv || !Wallet) { bStoreOpen = false; return; } // walked away

	const int32 Gold = Wallet->GetGold(), Level = Player->GetProgression() ? Player->GetProgression()->Level : 1;
	const float W = 456.f, H = 690.f, X = 20.f, Y = 112.f, Pad = 18.f;
	Window(Vendor->VendorName.ToString(), EMMOIcon::Coin, X, Y, W, H, TEXT("close_store"));
	Money(Gold, X + W - 54.f, Y + 18.f, 12.f, 1.f);

	Heading(Say(NSLOCTEXT("MMOHUD", "Buy", "Buy")), X + 14.f, Y + 54.f, W - 28.f);
	const int32 Columns = 6;
	const float Gap = 8.f, Size = (W - 2.f * Pad - (Columns - 1) * Gap) / Columns, RowH = Size + 24.f;
	int32 Cell = 0;
	auto Next = [&](float& OutX, float& OutY)
	{
		OutX = X + Pad + (Cell % Columns) * (Size + Gap);
		OutY = Y + 86.f + (Cell / Columns) * RowH;
		++Cell;
	};
	float CX, CY;
	const TArray<FName>& Sale = Vendor->GetItemsForSale();
	for (int32 i = 0; i < Sale.Num() && Cell < 3 * Columns; ++i)
	{
		const FMMOItemDef Item = Inv->GetItemDef(Sale[i]);
		if (!Item.IsValid()) { continue; }
		Next(CX, CY);
		ItemSlot(FString::Printf(TEXT("buy_%d"), i), CX, CY, Size, &Item, EMMOIcon::Count, Gold >= Item.Price && Level >= Item.RequiredLevel && Suits(Item));
		Money(FMath::Max(0, Item.Price), CX + Size * 0.5f, CY + Size + 3.f, 9.f, 0.5f, Gold >= Item.Price);
	}
	auto Potion = [&](int32 Which, int32 Price, int32 Have, const FLinearColor& Color)
	{
		if (Price <= 0) { return; }
		Next(CX, CY);
		const FString Name = FString::Printf(TEXT("buypotion_%d"), Which);
		Tile(SlotMaterial, CX, CY, Size, Size, FLinearColor(0.85f, 0.85f, 0.85f), (IsHovered(Name) ? 1 : 0) + 2 + (Gold >= Price ? 0 : 4));
		Box(Name, CX, CY, Size, Size);
		Icon(EMMOIcon::Potion, CX + 8.f, CY + 8.f, Size - 16.f, Color);
		Text(FString::FromInt(Have), CX + Size - 6.f, CY + Size - 18.f, 9.f, FLinearColor::White, 1.f, true);
		Money(Price, CX + Size * 0.5f, CY + Size + 3.f, 9.f, 0.5f, Gold >= Price);
	};
	Potion(0, Vendor->HealPotionPrice, Wallet->GetHealPotions(), FLinearColor(0.95f, 0.12f, 0.1f));
	Potion(1, Vendor->ManaPotionPrice, Wallet->GetManaPotions(), FLinearColor(0.15f, 0.35f, 1.f));

	const float SellY = Y + 90.f + FMath::Max(1, FMath::DivideAndRoundUp(Cell, Columns)) * RowH;
	Heading(Say(NSLOCTEXT("MMOHUD", "SellClick", "Sell   (click)")), X + 14.f, SellY, W - 28.f);
	BagGrid(*Inv, TEXT("sell_"), X + 16.f, SellY + 32.f, W - 32.f, Y + H - 16.f - SellY - 32.f, TEXT("matsell_"));
}

// ---- Tooltip ----------------------------------------------------------------------------------

bool AMMOHUD::Suits(const FMMOItemDef& Item) const
{
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	return Item.bMaterial || !Player || !Player->GetInventory() || Player->GetInventory()->SuitsClass(Item);
}

void AMMOHUD::DrawTooltip(AMMOPlayerCharacter* Player)
{
	struct FLine { FString String; FLinearColor Color; float Size = 10.f; };
	TArray<FLine> Lines;
	FString Title;
	FLinearColor TitleColor(1.f, 0.9f, 0.65f);
	FMMOItemDef Item;
	bool bStore = false;
	const bool bItem = ResolveBoxItem(HoveredBox, Player, Item, bStore);
	const FString Hovered = HoveredBox.ToString();
	const FLinearColor Good(0.45f, 0.9f, 0.45f), Bad(1.f, 0.3f, 0.2f), Gold(1.f, 0.82f, 0.35f);
	if (bItem)
	{
		const UMMOInventoryComponent& Inv = *Player->GetInventory();
		const int32 Level = Player->GetProgression() ? Player->GetProgression()->Level : 1;
		Title = Item.DisplayName.ToString();
		TitleColor = MMOGetRarityColor(Item.Rarity);
		Lines.Add({ FString::Printf(TEXT("%s  ·  %s"), *MMOGetRarityName(Item.Rarity).ToString(), *(Item.bMaterial ? Say(NSLOCTEXT("MMOHUD", "Material", "Material")) : Item.Consumable.IsValid() ? Say(NSLOCTEXT("MMOHUD", "Supplies", "Supplies")) : SlotLabel(Item.Slot))), Soft, 9.f });
		if (Item.Consumable.IsValid()) { for (const FText& Line : UMMOSupplyComponent::Describe(Item.Consumable)) { Lines.Add({ Line.ToString(), Good, 9.5f }); } }
		if (Item.Slot == EMMOEquipSlot::Weapon && !Item.bMaterial && !Item.Consumable.IsValid())
		{
			Lines.Add({ Say(NSLOCTEXT("MMOHUD", "NDamageEveryNS", "{0} damage every {1} s"), FString::Printf(TEXT("%.0f"), Item.WeaponDamage), FString::Printf(TEXT("%.1f"), Item.WeaponInterval)), FLinearColor::White });
			Lines.Add({ Item.WeaponRange > 400.f ? Say(NSLOCTEXT("MMOHUD", "RangeNM", "Range {0} m"), FString::Printf(TEXT("%.0f"), Item.WeaponRange / 100.f)) : (Say(NSLOCTEXT("MMOHUD", "Melee", "Melee"))), Soft });
		}
		if (Item.BonusHealth != 0.f) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "NHealth", "+{0} health"), FString::Printf(TEXT("%.0f"), Item.BonusHealth)), Good }); }
		if (Item.BonusMana != 0.f) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "NMana", "+{0} mana"), FString::Printf(TEXT("%.0f"), Item.BonusMana)), Good }); }
		if (Item.ExtraBagSlots != 0) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "NBagSlots", "+{0} bag slots"), Item.ExtraBagSlots), Good }); }
		if (Player->GetClasses() && !Suits(Item))
		{
			const UMMOClassSet* Set = Player->GetClasses()->ClassSet;
			const TObjectPtr<UMMOClassData>* Whose = Set ? Set->Classes.FindByPredicate([&Item](const TObjectPtr<UMMOClassData>& One) { return One && (Item.ForClass.IsNone() ? One->WeaponStyles.Contains(Item.WeaponStyle) : One->Id == Item.ForClass); }) : nullptr;
			Lines.Add({ Whose ? Say(NSLOCTEXT("MMOHUD", "OnlyForN", "Only for: {0}"), *(*Whose)->DisplayName.ToString()) : (Say(NSLOCTEXT("MMOHUD", "NotForYourClass", "Not for your class"))), Bad });
		}
		if (const int32 Needed = Inv.GetNeededLevel(Item); Needed > 1) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "RequiresLevelN", "Requires level {0}"), Needed), Level >= Needed ? Soft : Bad }); }
		if (const FMMOItemSet* Set = Inv.FindSet(Item.SetId))
		{
			const int32 Worn = Inv.CountWorn(Item.SetId);
			Lines.Add({ Say(NSLOCTEXT("MMOHUD", "SetNWornN", "Set: {0}  ({1} / 8)"), *Set->DisplayName.ToString(), Worn), Gold, 9.5f });
			for (const FMMOSetBonus& Bonus : Set->Bonuses)
			{
				FString What;
				auto And = [&What](const FString& More) { What += (What.IsEmpty() ? TEXT("") : TEXT(", ")) + More; };
				if (Bonus.Health > 0.f) { And(Say(NSLOCTEXT("MMOHUD", "NHealth", "+{0} health"), FString::Printf(TEXT("%.0f"), Bonus.Health))); }
				if (Bonus.Mana > 0.f) { And(Say(NSLOCTEXT("MMOHUD", "NMana", "+{0} mana"), FString::Printf(TEXT("%.0f"), Bonus.Mana))); }
				if (Bonus.Power > 0.f) { And(Say(NSLOCTEXT("MMOHUD", "NPower", "+{0}% damage and healing"), FString::Printf(TEXT("%.0f"), Bonus.Power * 100.f))); }
				Lines.Add({ Say(NSLOCTEXT("MMOHUD", "NPiecesN", "{0} pieces: {1}"), Bonus.Pieces, *What), Worn >= Bonus.Pieces ? Good : Soft, 9.f });
			}
		}
		const FMMOItemDef Worn = Inv.GetItemDef(Inv.GetEquippedId(Item.Slot));
		if (!Hovered.StartsWith(TEXT("equip_")) && Worn.IsValid() && !Item.bMaterial && !Item.Consumable.IsValid() && Worn.ItemId != Item.ItemId) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "Equipped", "Equipped: ")) + Worn.DisplayName.ToString(), MMOGetRarityColor(Worn.Rarity) * 0.8f, 9.f }); }
		if (bStore) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "PriceNGold", "Price: {0} gold"), FMath::Max(0, Item.Price)), Gold }); }
		else if (Hovered.StartsWith(TEXT("matsell_"))) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "SellEachForN", "Sell one for {0} gold, with Shift all of them"), FMath::Max(1, FMath::RoundToInt(Item.Price * Inv.SellPriceFraction))), Gold }); }
		else if (Hovered.StartsWith(TEXT("sell_"))) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "SellForNGold", "Sell for {0} gold"), Inv.GetSellValue(FCString::Atoi(*Hovered.RightChop(5)))), Gold }); }
		else if (Hovered.StartsWith(TEXT("bag_"))) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "ClickEquip", "Click: equip")), Soft, 9.f }); }
		else if (Hovered.StartsWith(TEXT("equip_"))) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "ClickTakeOff", "Click: take off")), Soft, 9.f }); }
	}
	else if (Hovered.StartsWith(TEXT("equip_"))) { Title = SlotLabel(EMMOEquipSlot(FCString::Atoi(*Hovered.RightChop(6)))); Lines.Add({ Say(NSLOCTEXT("MMOHUD", "NothingEquipped", "Nothing equipped")), Soft }); }
	else if (Hovered.StartsWith(TEXT("buypotion_"))) { Title = Hovered.EndsWith(TEXT("0")) ? Say(NSLOCTEXT("MMOHUD", "HealthPotion", "Health Potion")) : Say(NSLOCTEXT("MMOHUD", "ManaPotion", "Mana Potion")); Lines.Add({ Say(NSLOCTEXT("MMOHUD", "RestoresNItIsOnTheThirdBarMouseWheel", "Restores {0}%. It is on the third bar (mouse wheel)."), FString::Printf(TEXT("%.0f"), Player->GetSupplies()->PotionAmount * 100.f)), Good, 9.5f }); Lines.Add({ Say(NSLOCTEXT("MMOHUD", "ClickBuy", "Click: buy")), Soft, 9.f }); }
	else if (Hovered.StartsWith(TEXT("ability_")))
	{
		const int32 Slot = FCString::Atoi(*Hovered.RightChop(8));
		FMMOSlotInfo Info;
		if (!Player->GetSlotInfo(Slot, Info)) { return; }
		Title = Info.Name.ToString();
		TitleColor = FLinearColor(1.f, 0.85f, 0.5f);
		if (Info.Count >= 0)
		{
			for (const FText& Line : Player->GetSupplies()->DescribeSlot(Slot)) { Lines.Add({ Line.ToString(), Good, 9.5f }); }
			Lines.Add({ Info.Cooldown > 0.f ? Say(NSLOCTEXT("MMOHUD", "SupplyNNSCooldown", "Supply: {0}  ·  {1} s cooldown"), Info.Count, FString::Printf(TEXT("%.0f"), Info.Cooldown)) : Say(NSLOCTEXT("MMOHUD", "SupplyN", "Supply: {0}"), Info.Count), Soft, 9.f });
		}
		else
		{
		const FMMOSpell* Spell = Player->GetSpellInfo(Slot);
		const FText About = Spell ? Spell->Description : Player->GetAbilityInfo(Slot)->Description;
		if (!About.IsEmpty()) { Lines.Add({ About.ToString(), FLinearColor(0.88f, 0.88f, 0.92f), 9.5f }); }
		if (Spell) { for (const FText& Line : MMOSpells::Describe(*Player, *Spell)) { Lines.Add({ Line.ToString(), Good, 9.5f }); } }
		Lines.Add({ Say(NSLOCTEXT("MMOHUD", "NManaNNSCooldown", "{0} mana  ·  {1}  ·  {2} s cooldown"), FString::Printf(TEXT("%.0f"), Info.ManaCost), Info.CastTime > 0.f ? Say(NSLOCTEXT("MMOHUD", "NSCastTime", "{0} s cast time"), FString::Printf(TEXT("%.1f"), Info.CastTime)) : Say(NSLOCTEXT("MMOHUD", "Instant", "Instant")), FString::Printf(TEXT("%.1f"), Info.Cooldown)), Soft, 9.f });
		}
	}
	else if (Hovered.StartsWith(TEXT("status_")))
	{
		const FStatusTip* Tip = StatusTips.FindByPredicate([this](const FStatusTip& T) { return T.Name == HoveredBox; });
		const UMMOStatusComponent* Status = Tip ? UMMOStatusComponent::Find(Tip->Unit.Get()) : nullptr;
		if (!Status || !Status->GetShown().IsValidIndex(Tip->Index)) { return; }
		const FMMOStatusView& View = Status->GetShown()[Tip->Index];
		const FMMOStatusInfo& Info = MMOGetStatusInfo(View.Type);
		Title = Info.Name.ToString();
		TitleColor = Info.bHarmful ? Bad : Good;
		Lines.Add({ MMODescribeStatus({ View.Type, Status->GetRemaining(View), View.Magnitude * View.Stacks, 1 }).ToString(), FLinearColor::White });
	}
	else if (Hovered.StartsWith(TEXT("switch_bar_")))
	{
		Title = Say(NSLOCTEXT("MMOHUD", "SwitchBar", "Switch bar"));
		Lines.Add({ Say(NSLOCTEXT("MMOHUD", "MouseWheelOrN", "Mouse wheel or {0}"), *KeyOf(EMMOCommand::SwitchBar)), Soft, 9.f });
		Lines.Add({ Say(NSLOCTEXT("MMOHUD", "CtrlMouseWheelCameraCloserAndFurther", "Ctrl + mouse wheel: camera closer and further")), Soft, 9.f });
	}
	else if (Hovered.StartsWith(TEXT("tree_node_")) && Player->GetClasses())
	{
		FString ClassPart, TalentPart;
		Hovered.RightChop(10).Split(TEXT("_"), &ClassPart, &TalentPart);
		const int32 Class = FCString::Atoi(*ClassPart), Index = FCString::Atoi(*TalentPart);
		const UMMOClassComponent& Classes = *Player->GetClasses();
		const UMMOClassData* Data = Classes.GetClassData(Class);
		int32 Branch = 0;
		const FMMOClassTalent* Talent = Data ? Data->GetTalent(Index, &Branch) : nullptr;
		if (!Talent) { return; }
		const int32 Rank = Classes.GetRank(Class, Index);
		Title = Talent->DisplayName.ToString();
		TitleColor = Data->Branches[Branch].Color;
		Lines.Add({ Say(NSLOCTEXT("MMOHUD", "RankNOfN", "Rank {0} of {1}"), Rank, Talent->MaxRank), Soft, 9.f });
		if (Rank > 0) { Lines.Add({ Data->DescribeTalent(Index, Rank).ToString(), Good }); }
		if (Rank < Talent->MaxRank) { Lines.Add({ (Rank > 0 ? Say(NSLOCTEXT("MMOHUD", "NextRank", "Next rank  ")) : FString()) + Data->DescribeTalent(Index, Rank + 1).ToString(), FLinearColor::White }); }
		if (!Classes.IsOpen(Class, Index))
		{
			if (Classes.GetSpent(Class, Branch) < Talent->NeedsPoints) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "RequiresNPointsInN", "Requires {0} points in {1}"), Talent->NeedsPoints, *Data->Branches[Branch].DisplayName.ToString()), Bad, 9.f }); }
			TArray<FString> Before;
			for (const FName Id : Talent->Requires)
			{
				if (const FMMOClassTalent* T = Data->GetTalent(Data->FindTalent(Branch, Id))) { Before.Add(FString::Printf(TEXT("%s %d/%d"), *T->DisplayName.ToString(), Classes.GetRank(Class, Data->FindTalent(Branch, Id)), FMath::Clamp(Talent->RequiredRank, 1, T->MaxRank))); }
			}
			if (!Before.IsEmpty()) { Lines.Add({ Before.Num() > 1 ? Say(NSLOCTEXT("MMOHUD", "RequiresOneOf", "Requires one of these:")) : Say(NSLOCTEXT("MMOHUD", "RequiresThis", "Requires:")), Bad, 9.f }); }
			for (const FString& One : Before) { Lines.Add({ One, Bad, 9.f }); }
		}
		else if (Classes.CanInvest(Class, Index)) { Lines.Add({ Say(NSLOCTEXT("MMOHUD", "ClickSpendAPoint", "Click: spend a point")), Soft, 9.f }); }
	}
	else if (Hovered.StartsWith(TEXT("tree_page_")) && Player->GetClasses())
	{
		const UMMOClassData* Data = Player->GetClasses()->GetClassData(FCString::Atoi(*Hovered.RightChop(10)));
		Title = Data ? Data->DisplayName.ToString() : (Say(NSLOCTEXT("MMOHUD", "General", "General")));
		Lines.Add({ Data ? Data->Description.ToString() : (Say(NSLOCTEXT("MMOHUD", "AppliesToAllClasses", "Applies to all classes"))), Soft, 9.5f });
	}
	if (Title.IsEmpty()) { return; }

	const float IconSize = bItem ? 46.f : 0.f;
	float W = FMath::Max(190.f, TextWidth(Title, 12.f, true) + IconSize + 36.f), H = 40.f;
	for (const FLine& Line : Lines) { W = FMath::Max(W, TextWidth(Line.String, Line.Size) + 30.f); H += Line.Size * 1.85f; }
	H = FMath::Max(H, IconSize + 24.f) + (bItem ? 14.f : 0.f);
	float X = Pointer.X + 20.f, Y = Pointer.Y + 10.f;
	if (X + W > ViewW) { X = Pointer.X - W - 12.f; }
	Y = FMath::Min(Y, ViewH - H - 6.f);
	Tile(PanelMaterial, X, Y, W, H, FLinearColor::White, 1);
	if (bItem) { ItemSlot(FString(), X + W - IconSize - 12.f, Y + 12.f, IconSize, &Item, EMMOIcon::Count); }
	Text(Title, X + 14.f, Y + 10.f, 12.f, TitleColor, 0.f, true);
	float LineY = Y + 33.f;
	for (const FLine& Line : Lines)
	{
		if (bItem && LineY > Y + 48.f && LineY < Y + IconSize + 14.f) { LineY = FMath::Max(LineY, Y + 50.f); }
		Text(Line.String, X + 14.f, LineY, Line.Size, Line.Color);
		LineY += Line.Size * 1.85f;
	}
}

// ---- Quests -----------------------------------------------------------------------------------

void AMMOHUD::DrawQuestLog(AMMOPlayerCharacter* Player)
{
	UMMOQuestComponent* Q = Player->GetQuests();
	const UMMOInventoryComponent* Inv = Player->GetInventory();
	if (!Q || !Inv) { return; }
	const float W = 456.f, H = 640.f, X = 20.f, Y = 112.f, RowX = X + 16.f, RowW = W - 32.f, Bottom = Y + H - 14.f;
	Window(Say(NSLOCTEXT("MMOHUD", "QuestLog", "Quest log")), EMMOIcon::Scroll, X, Y, W, H, TEXT("close_quests"));
	const AMMOVendor* Vendor = Player->GetCurrentVendor();

	Heading(Say(NSLOCTEXT("MMOHUD", "Active", "Active")), X + 14.f, Y + 54.f, W - 28.f);
	float RowY = Y + 84.f;
	if (Q->GetActiveQuestCount() == 0) { Text(Say(NSLOCTEXT("MMOHUD", "NoActiveQuests", "No active quests")), RowX + 8.f, RowY + 2.f, 10.f, Soft); RowY += 26.f; }
	for (int32 i = 0; i < Q->GetActiveQuestCount(); ++i)
	{
		const FMMOActiveQuest Quest = Q->GetActiveQuestAt(i);
		const FMMOQuestDef Def = Q->GetQuestDef(Quest.QuestId);
		const EMMOObjectiveType Type = Def.Objective.Type;
		const int32 Goal = Type == EMMOObjectiveType::TalkTo ? 1 : FMath::Max(1, Def.Objective.Count);
		const bool bDone = Quest.State == EMMOQuestState::Completed, bReady = Quest.State == EMMOQuestState::ReadyToTurnIn;
		const bool bChoose = bReady && Vendor && Def.RewardItemChoices.Num() > 0;
		const float RowH = bChoose ? 122.f : 56.f;
		if (RowY + RowH > Bottom) { break; }

		Tile(PanelMaterial, RowX, RowY, RowW, RowH, FLinearColor(0.85f, 0.9f, 1.f, 0.85f), 1);
		Icon(bDone ? EMMOIcon::Check : bReady ? EMMOIcon::Exclamation : Type == EMMOObjectiveType::Kill ? EMMOIcon::Skull : Type == EMMOObjectiveType::Collect ? EMMOIcon::Bag : EMMOIcon::Party,
			RowX + 9.f, RowY + 10.f, 34.f, bReady ? FLinearColor(1.f, 0.72f, 0.15f) : bDone ? FLinearColor(0.35f, 0.7f, 0.35f) : FLinearColor(0.6f, 0.7f, 0.9f));
		Text(Fit(Q->GetQuestTitle(Quest.QuestId).ToString(), 11.f, RowW - 170.f, true), RowX + 52.f, RowY + 6.f, 11.f, bDone ? Soft : FLinearColor(1.f, 0.92f, 0.75f), 0.f, true);
		const FString Verb = Type == EMMOObjectiveType::TalkTo ? Say(NSLOCTEXT("MMOHUD", "Visited", "Visited")) : Type == EMMOObjectiveType::Collect ? Say(NSLOCTEXT("MMOHUD", "Collected", "Collected")) : Say(NSLOCTEXT("MMOHUD", "Defeated", "Defeated"));
		if (bDone) { Text(Say(NSLOCTEXT("MMOHUD", "Done", "Done")), RowX + 52.f, RowY + 28.f, 9.f, FLinearColor(0.45f, 0.8f, 0.45f)); }
		else { Bar(RowX + 52.f, RowY + 29.f, 180.f, 16.f, float(Quest.Progress) / Goal, bReady ? FLinearColor(0.15f, 0.6f, 0.15f) : FLinearColor(0.75f, 0.5f, 0.1f), FString::Printf(TEXT("%s %d / %d"), *Verb, Quest.Progress, Goal)); }
		if (bReady && Vendor && !bChoose) { Button(Say(NSLOCTEXT("MMOHUD", "TurnIn", "Turn in")), RowX + RowW - 104.f, RowY + 14.f, 94.f, 28.f, TEXT("turnin_") + Quest.QuestId.ToString(), Green); }
		if (bChoose)
		{
			Text(Say(NSLOCTEXT("MMOHUD", "ChooseAReward", "Choose a reward:")), RowX + 52.f, RowY + 74.f, 9.5f, Soft);
			for (int32 c = 0; c < Def.RewardItemChoices.Num() && c < 4; ++c)
			{
				const FMMOItemDef Reward = Inv->GetItemDef(Def.RewardItemChoices[c]);
				ItemSlot(FString::Printf(TEXT("qc%d_%s"), c, *Quest.QuestId.ToString()), RowX + 180.f + c * 60.f, RowY + 60.f, 54.f, Reward.IsValid() ? &Reward : nullptr, EMMOIcon::Bag);
			}
		}
		RowY += RowH + 6.f;
	}

	if (!Vendor) { return; }
	RowY += 4.f;
	if (RowY + 60.f > Bottom) { return; }
	Heading(Say(NSLOCTEXT("MMOHUD", "OfferedByN", "Offered by {0}"), *Vendor->VendorName.ToString()), X + 14.f, RowY, W - 28.f);
	RowY += 30.f;
	for (const FName Id : Vendor->GetQuestsForOffer())
	{
		// Neither what is already taken nor what still needs another quest first.
		if (!Q->IsQuestAvailable(Id) || !Q->GetQuestDef(Id).IsValid()) { continue; }
		if (RowY + 38.f > Bottom) { break; }
		Tile(PanelMaterial, RowX, RowY, RowW, 38.f, FLinearColor(0.85f, 0.9f, 1.f, 0.85f), 1);
		Icon(EMMOIcon::Exclamation, RowX + 8.f, RowY + 6.f, 26.f, FLinearColor(1.f, 0.72f, 0.15f));
		Text(Fit(Q->GetQuestTitle(Id).ToString(), 10.5f, RowW - 160.f, true), RowX + 42.f, RowY + 10.f, 10.5f, FLinearColor(1.f, 0.92f, 0.75f), 0.f, true);
		Button(Say(NSLOCTEXT("MMOHUD", "Accept", "Accept")), RowX + RowW - 104.f, RowY + 6.f, 96.f, 26.f, TEXT("accept_") + Id.ToString(), Green);
		RowY += 42.f;
	}
}

// ---- Talents ----------------------------------------------------------------------------------

void AMMOHUD::DrawTalents(AMMOPlayerCharacter* Player)
{
	const UMMOTalentComponent* T = Player->GetTalents();
	const UMMOClassComponent* Classes = Player->GetClasses();
	if (!T) { return; }
	const int32 NumClasses = Classes ? Classes->NumClasses() : 0;
	const int32 Current = NumClasses ? Classes->GetCurrentIndex() : 0;
	// Who has chosen a class has no use for the trees of the others.
	const bool bFixed = NumClasses && Classes->FindClass(Classes->GetChosenClass()) != INDEX_NONE;
	const int32 Page = bFixed && TalentPage != NumClasses ? Current : TalentPage >= 0 && TalentPage <= NumClasses ? TalentPage : Current >= 0 ? Current : NumClasses;
	const bool bGeneral = Page >= NumClasses;
	const float W = 1180.f, H = 774.f, X = (ViewW - W) * 0.5f, Y = FMath::Max(8.f, (ViewH - H) * 0.35f);
	Window(Say(NSLOCTEXT("MMOHUD", "Talents", "Talents")), EMMOIcon::Star, X, Y, W, H, TEXT("close_talents"));
	const int32 Free = bGeneral ? T->GetAvailablePoints() : Classes->GetFreePoints(Page);
	Text(Say(NSLOCTEXT("MMOHUD", "NPointsAvailable", "{0} points available"), Free), X + W - 56.f, Y + 19.f, 11.f, Free > 0 ? FLinearColor(0.5f, 1.f, 0.5f) : Soft, 1.f, true);

	const float TabW = (W - 32.f) / (bFixed ? 4 : NumClasses + 1);
	for (int32 i = 0, Tab = 0; i <= NumClasses; ++i)
	{
		if (bFixed && i != Current && i != NumClasses) { continue; }
		const UMMOClassData* Data = i < NumClasses ? Classes->GetClassData(i) : nullptr;
		const FString Name = FString::Printf(TEXT("tree_page_%d"), i);
		const float TabX = X + 16.f + Tab++ * TabW;
		const FLinearColor Color = Data ? Data->Color : FLinearColor(0.8f, 0.6f, 1.f);
		Tile(ButtonMaterial, TabX + 2.f, Y + 52.f, TabW - 4.f, 40.f, i == Page ? Color * 0.55f : FLinearColor(0.14f, 0.14f, 0.18f), IsHovered(Name) ? 1 : 0);
		Icon(Data ? EMMOIcon(Data->Symbol) : EMMOIcon::Star, TabX + 9.f, Y + 57.f, 30.f, Color, i != Page && !IsHovered(Name));
		Text(Fit(Data ? Data->DisplayName.ToString() : (Say(NSLOCTEXT("MMOHUD", "General", "General"))), 10.f, TabW - 50.f, true), TabX + 44.f, Y + 63.f, 10.f, i == Page ? FLinearColor::White : Soft, 0.f, true);
		if (i == Current && NumClasses) { Icon(EMMOIcon::Dot, TabX + TabW - 20.f, Y + 50.f, 16.f, Green); }
		Box(Name, TabX, Y + 52.f, TabW, 40.f);
	}
	if (bGeneral) { DrawGeneralTalents(Player, X + (W - 560.f) * 0.5f, Y + 48.f, 560.f); }
	else { DrawClassTree(Player, Page, X + 16.f, Y + 102.f, W - 32.f, H - 118.f); }
}

void AMMOHUD::DrawClassTree(AMMOPlayerCharacter* Player, int32 Class, float X, float Y, float W, float H)
{
	const UMMOClassComponent& Classes = *Player->GetClasses();
	const UMMOClassData* Data = Classes.GetClassData(Class);
	if (!Data || Data->Branches.IsEmpty()) { return; }

	// The five spells of the class, so that it is clear what the talents change.
	const float SpellW = W / FMath::Max(1, Data->Spells.Num());
	for (int32 i = 0; i < Data->Spells.Num(); ++i)
	{
		const FMMOSpell& Spell = Data->Spells[i];
		Tile(SlotMaterial, X + i * SpellW, Y, 40.f, 40.f, Data->Color * 0.7f, 2);
		AbilityIcon(Spell.Icon, Spell.Symbol, X + i * SpellW + 5.f, Y + 5.f, 30.f, Spell.Color);
		Text(Fit(Spell.DisplayName.ToString(), 9.5f, SpellW - 52.f, true), X + i * SpellW + 46.f, Y + 12.f, 9.5f, FLinearColor(0.9f, 0.88f, 0.82f), 0.f, true);
	}

	const float Top = Y + 50.f, ColumnW = W / Data->Branches.Num(), ColumnH = H - 88.f, NodeSize = 50.f;
	int32 Index = 0;
	for (int32 b = 0; b < Data->Branches.Num(); ++b)
	{
		const FMMOClassBranch& Branch = Data->Branches[b];
		const int32 Spent = Classes.GetSpent(Class, b);
		const float CX = X + b * ColumnW;
		Tile(PanelMaterial, CX + 3.f, Top, ColumnW - 6.f, ColumnH, FMath::Lerp(FLinearColor(1.f, 1.f, 1.f, 0.9f), Branch.Color, 0.25f), 1);
		Icon(EMMOIcon(Branch.Symbol), CX + 14.f, Top + 10.f, 34.f, Branch.Color);
		Text(Branch.DisplayName.ToString(), CX + 56.f, Top + 9.f, 13.f, Branch.Color, 0.f, true);
		Text(Fit(Branch.Description.ToString(), 8.5f, ColumnW - 72.f), CX + 56.f, Top + 31.f, 8.5f, Soft);
		const bool bActive = Classes.GetMainBranch(Class) == b;
		if (bActive) { Text(Say(NSLOCTEXT("MMOHUD", "Active", "Active")), CX + ColumnW * 0.5f, Top + ColumnH - 29.f, 11.f, Branch.Color, 0.5f, true); }
		else { Button(Say(NSLOCTEXT("MMOHUD", "ChooseSubclass", "Choose subclass")), CX + 40.f, Top + ColumnH - 35.f, ColumnW - 80.f, 27.f, FString::Printf(TEXT("tree_branch_%d_%d"), Class, b), Green); }
		Text(FString::FromInt(Spent), CX + ColumnW - 18.f, Top + 9.f, 13.f, Spent > 0 ? FLinearColor::White : Soft, 1.f, true);

		// Rows from the top down, up to four places in each; Place counts half places.
		int32 Rows = 1;
		for (const FMMOClassTalent& Talent : Branch.Talents) { Rows = FMath::Max(Rows, Talent.Place.Y + 1); }
		const float RowH = (ColumnH - 100.f) / Rows, CellW = (ColumnW - 20.f) / 4.f;
		auto SeatOf = [&](const FMMOClassTalent& Talent) { return FVector2D(CX + 10.f + CellW * (0.5f + 0.5f * Talent.Place.X), Top + 58.f + RowH * Talent.Place.Y + (RowH - NodeSize - 18.f) * 0.5f); };

		// The ways through the tree, the walked ones last so that they lie on top.
		const float Pulse = 0.75f + 0.25f * FMath::Sin(float(GetWorld()->GetRealTimeSeconds()) * 3.f);
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (int32 t = 0; t < Branch.Talents.Num(); ++t)
			{
				const FMMOClassTalent& Talent = Branch.Talents[t];
				for (const FName Before : Talent.Requires)
				{
					const int32 From = Data->FindTalent(b, Before);
					const FMMOClassTalent* Source = Data->GetTalent(From);
					const bool bWalked = Classes.LeadsTo(Class, From, Talent);
					if (!Source || bWalked != (Pass == 1)) { continue; }
					const bool bTaken = Classes.GetRank(Class, Index + t) > 0;
					const FVector2D A = SeatOf(*Source) + FVector2D(0.f, NodeSize * 0.5f), B = SeatOf(Talent) + FVector2D(0.f, NodeSize * 0.5f);
					const FLinearColor Color = bWalked ? Branch.Color * (bTaken ? 1.15f : 0.8f * Pulse) : FLinearColor(0.13f, 0.13f, 0.15f);
					DrawLine(A.X * UnitScale, A.Y * UnitScale, B.X * UnitScale, B.Y * UnitScale, FLinearColor(0.f, 0.f, 0.f, 0.8f), (bWalked ? 8.f : 6.f) * UnitScale);
					DrawLine(A.X * UnitScale, A.Y * UnitScale, B.X * UnitScale, B.Y * UnitScale, FLinearColor(Color.R, Color.G, Color.B, 1.f), (bWalked ? 4.5f : 2.5f) * UnitScale);
				}
			}
		}
		for (int32 t = 0; t < Branch.Talents.Num(); ++t, ++Index)
		{
			const FMMOClassTalent& Talent = Branch.Talents[t];
			const int32 Rank = Classes.GetRank(Class, Index);
			const bool bOpen = Classes.IsOpen(Class, Index), bCan = Classes.CanInvest(Class, Index);
			const FVector2D Seat = SeatOf(Talent);
			const float NX = Seat.X - NodeSize * 0.5f, NY = Seat.Y;
			const FString Name = FString::Printf(TEXT("tree_node_%d_%d"), Class, Index);
			if (bCan && Rank == 0) { Tile(SlotMaterial, NX - 3.f, NY - 3.f, NodeSize + 6.f, NodeSize + 6.f, Branch.Color * Pulse, 1); } // can be taken now
			Tile(SlotMaterial, NX, NY, NodeSize, NodeSize, Rank > 0 || bCan ? Branch.Color : FLinearColor(0.25f, 0.25f, 0.28f), (IsHovered(Name) ? 1 : 0) + (Rank > 0 ? 2 : 0) + (bOpen ? 0 : 4));
			Icon(EMMOIcon(Talent.Symbol), NX + 6.f, NY + 6.f, NodeSize - 12.f, Branch.Color, !bOpen);
			Text(FString::Printf(TEXT("%d/%d"), Rank, Talent.MaxRank), NX + NodeSize - 3.f, NY + NodeSize - 14.f, 9.f, Rank == Talent.MaxRank ? FLinearColor(1.f, 0.8f, 0.3f) : Rank > 0 ? FLinearColor(0.5f, 1.f, 0.5f) : Soft, 1.f, true);
			const FString Label = Fit(Talent.DisplayName.ToString(), 8.5f, CellW - 2.f, true);
			const float LabelW = TextWidth(Label, 8.5f, true) + 6.f;
			DrawRect(FLinearColor(0.008f, 0.009f, 0.013f, 1.f), (Seat.X - LabelW * 0.5f) * UnitScale, (NY + NodeSize + 1.f) * UnitScale, LabelW * UnitScale, 14.f * UnitScale); // the lines pass behind the name
			Text(Label, Seat.X, NY + NodeSize + 2.f, 8.5f, Rank > 0 ? FLinearColor(0.6f, 1.f, 0.6f) : bOpen ? FLinearColor(1.f, 0.93f, 0.8f) : Soft, 0.5f, true);
			Box(Name, Seat.X - CellW * 0.5f + 2.f, NY - 2.f, CellW - 4.f, NodeSize + 18.f);
		}
	}
	Button(Say(NSLOCTEXT("MMOHUD", "ResetPoints", "Reset points")), X + 4.f, Y + H - 32.f, 190.f, 28.f, FString::Printf(TEXT("tree_reset_%d"), Class), Red);
	Text(Say(NSLOCTEXT("MMOHUD", "TreeHint2", "Follow the lines: {0} points in a talent open those below it. Each subclass remembers its points."), FMMOClassTalent().RequiredRank), X + W - 6.f, Y + H - 26.f, 9.f, Soft, 1.f);
}

namespace
{
	FString Clock(float Seconds) { return FString::Printf(TEXT("%d:%02d"), int32(Seconds) / 60, int32(Seconds) % 60); }
}

void AMMOHUD::DrawArena(AMMOPlayerCharacter* Player)
{
	const UMMOArenaComponent* Arena = Player->GetArena();
	if (!Arena || Player->GetInstance() || !AMMOPortal::FindNear(*Player, EMMOPortalKind::Arena, 200.f)) { bArenaOpen = false; return; }
	const float W = 660.f, H = 372.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.35f, CardW = (W - 56.f) / 3.f;
	Window(Say(NSLOCTEXT("MMOHUD", "Arena", "Arena")), EMMOIcon::Duel, X, Y, W, H, TEXT("close_arena"));
	for (int32 Size = 1; Size <= UMMOArenaComponent::MaxTeamSize; ++Size)
	{
		const FMMOArenaRecord& Record = Arena->GetRecord(Size);
		const float CX = X + 16.f + (Size - 1) * (CardW + 12.f), Middle = CX + CardW * 0.5f;
		const bool bQueued = Arena->GetQueuedSize() == Size;
		Tile(PanelMaterial, CX, Y + 58.f, CardW, 218.f, bQueued ? FLinearColor(1.f, 0.85f, 0.55f) : FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
		for (int32 i = 0; i < Size; ++i) { Icon(EMMOIcon::Fist, Middle - Size * 17.f + i * 34.f, Y + 70.f, 32.f, FLinearColor(1.f, 0.7f, 0.35f)); }
		Text(Say(NSLOCTEXT("MMOHUD", "NVersusN", "{0} versus {1}"), Size, Size), Middle, Y + 108.f, 15.f, FLinearColor(1.f, 0.92f, 0.75f), 0.5f, true);
		Text(Say(NSLOCTEXT("MMOHUD", "RatingN", "Rating {0}"), Record.Rating), Middle, Y + 142.f, 12.f, FLinearColor(0.65f, 0.85f, 1.f), 0.5f, true);
		Text(Say(NSLOCTEXT("MMOHUD", "NWinsNLosses", "{0} wins  ·  {1} losses"), Record.Wins, Record.Losses), Middle, Y + 168.f, 9.f, Soft, 0.5f);
		if (bQueued)
		{
			Text(Say(NSLOCTEXT("MMOHUD", "LookingForOpponentsN", "Looking for opponents  {0}"), *Clock(Arena->GetQueuedSeconds())), Middle, Y + 200.f, 10.f, FLinearColor(1.f, 0.85f, 0.45f), 0.5f, true);
			Button(Say(NSLOCTEXT("MMOHUD", "LeaveQueue", "Leave queue")), CX + 16.f, Y + 230.f, CardW - 32.f, 34.f, TEXT("arena_leave"), Red);
		}
		else { Button(Say(NSLOCTEXT("MMOHUD", "JoinQueue", "Join queue")), CX + 16.f, Y + 230.f, CardW - 32.f, 34.f, FString::Printf(TEXT("arena_join_%d"), Size), Green); }
	}
	Text(Say(NSLOCTEXT("MMOHUD", "ThePartyLeaderSignsUpTheWholePartyMissingPla", "The party leader signs up the whole party. Missing players are added.")), X + 20.f, Y + 288.f, 9.f, Soft);
	Button(Say(NSLOCTEXT("MMOHUD", "PracticeFight", "Practice fight")), X + 16.f, Y + H - 52.f, 190.f, 34.f, TEXT("arena_join_0"));
	Text(Say(NSLOCTEXT("MMOHUD", "AloneAgainstAComputerOpponentUnrated", "Alone against a computer opponent, unrated")), X + 220.f, Y + H - 43.f, 9.f, Soft);
}

void AMMOHUD::DrawContracts(AMMOPlayerCharacter* Player)
{
	UMMOContractSubsystem* Contracts = UMMOContractSubsystem::Get(this);
	UMMOQuestComponent* Quests = Player->GetQuests();
	const AMMOVendor* Board = Player->GetCurrentVendor();
	if (!Contracts || !Quests || !Player->GetProgression() || !Board || !Board->bContractBoard) { bContractsOpen = false; return; }
	const TArray<FMMOContract>& All = Contracts->GetAll();
	const int32 Mine = Player->GetProgression()->Level, Pages = FMath::Max(1, FMath::DivideAndRoundUp(All.Num(), ContractsPerPage));
	ContractPage = FMath::Clamp(ContractPage, 0, Pages - 1);
	const float RowH = 62.f, W = 760.f, H = 112.f + ContractsPerPage * RowH, X = (ViewW - W) * 0.5f, Y = FMath::Max(10.f, (ViewH - H) * 0.3f), RX = X + 16.f, RW = W - 32.f;
	Window(Say(NSLOCTEXT("MMOHUD", "GuildContracts", "Guild contracts")), EMMOIcon::Scroll, X, Y, W, H, TEXT("close_contracts"));
	int32 Taken = 0;
	for (int32 i = 0; i < Quests->GetActiveQuestCount(); ++i) { Taken += UMMOContractSubsystem::IsContract(Quests->GetActiveQuestAt(i).QuestId) ? 1 : 0; }
	Text(Say(NSLOCTEXT("MMOHUD", "YourLevelNNOfNAccepted", "Your level {0}   ·   {1} of {2} accepted"), Mine, Taken, UMMOContractSubsystem::MaxActive), X + W - 56.f, Y + 19.f, 10.f, Soft, 1.f);

	if (All.IsEmpty()) { Text(Say(NSLOCTEXT("MMOHUD", "ThereIsNothingToDoInThisArea", "There is nothing to do in this area.")), X + W * 0.5f, Y + 160.f, 11.f, Soft, 0.5f); }
	for (int32 i = 0; i < ContractsPerPage && ContractPage * ContractsPerPage + i < All.Num(); ++i)
	{
		const FMMOContract& One = All[ContractPage * ContractsPerPage + i];
		const FMMOQuestDef Def = Quests->GetQuestDef(One.Id);
		const EMMOQuestRank Rank = UMMOContractSubsystem::RankOf(Def.Level);
		const FLinearColor Color = UMMOContractSubsystem::RankColor(Rank);
		const bool bHas = Quests->HasQuest(One.Id), bReady = Quests->GetQuestState(One.Id) == EMMOQuestState::ReadyToTurnIn, bTooHigh = Mine + UMMOContractSubsystem::LevelsAbove < Def.Level;
		const float RY = Y + 56.f + i * RowH;
		Tile(PanelMaterial, RX, RY, RW, RowH - 6.f, bReady ? FLinearColor(1.f, 0.85f, 0.55f) : FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
		Tile(SlotMaterial, RX + 8.f, RY + 6.f, 44.f, 44.f, Color, 2);
		Text(UMMOContractSubsystem::RankName(Rank), RX + 30.f, RY + 13.f, 18.f, Color, 0.5f, true);
		Text(Fit(One.Mob.ToString(), 11.5f, 250.f, true), RX + 64.f, RY + 7.f, 11.5f, bTooHigh ? Soft : FLinearColor(1.f, 0.92f, 0.75f), 0.f, true);
		Text(Fit(One.Area.ToString(), 9.5f, 250.f), RX + 64.f, RY + 30.f, 9.5f, Soft);
		// Green is easy, yellow fits, red is dangerous.
		const int32 Above = Def.Level - Mine;
		Text(One.MinLevel == One.MaxLevel ? Say(NSLOCTEXT("MMOHUD", "LevelN", "Level {0}"), One.MinLevel) : Say(NSLOCTEXT("MMOHUD", "LevelNN", "Level {0}–{1}"), One.MinLevel, One.MaxLevel), RX + 330.f, RY + 8.f, 10.5f,
			Above > 1 ? FLinearColor(1.f, 0.35f, 0.25f) : Above >= -2 ? FLinearColor(1.f, 0.85f, 0.35f) : FLinearColor(0.45f, 0.85f, 0.45f), 0.f, true);
		Text(Say(NSLOCTEXT("MMOHUD", "DefeatN", "Defeat {0}"), Def.Objective.Count), RX + 330.f, RY + 30.f, 9.5f, Soft);
		Icon(EMMOIcon::Coin, RX + 452.f, RY + 6.f, 20.f, FLinearColor(1.f, 0.82f, 0.3f));
		Text(FString::FromInt(Def.RewardGold), RX + 476.f, RY + 8.f, 10.f, FLinearColor(1.f, 0.85f, 0.45f), 0.f, true);
		Icon(EMMOIcon::Star, RX + 452.f, RY + 28.f, 20.f, FLinearColor(0.65f, 0.55f, 1.f));
		Text(Say(NSLOCTEXT("MMOHUD", "NXP", "{0} XP"), Def.RewardXP), RX + 476.f, RY + 30.f, 10.f, FLinearColor(0.75f, 0.7f, 1.f), 0.f, true);
		const float BX = RX + RW - 162.f;
		if (bReady) { Button(Say(NSLOCTEXT("MMOHUD", "TurnIn", "Turn in")), BX, RY + 12.f, 150.f, 32.f, TEXT("turnin_") + One.Id.ToString(), Green); }
		else if (bHas) { Bar(BX, RY + 18.f, 150.f, 20.f, float(Quests->GetQuestProgress(One.Id)) / FMath::Max(1, Def.Objective.Count), FLinearColor(0.75f, 0.5f, 0.1f), FString::Printf(TEXT("%d / %d"), Quests->GetQuestProgress(One.Id), Def.Objective.Count)); }
		else if (bTooHigh) { Text(Say(NSLOCTEXT("MMOHUD", "FromLevelN", "from level {0}"), Def.Level - UMMOContractSubsystem::LevelsAbove), BX + 75.f, RY + 19.f, 10.f, FLinearColor(1.f, 0.4f, 0.3f), 0.5f, true); }
		else if (Taken >= UMMOContractSubsystem::MaxActive) { Text(Say(NSLOCTEXT("MMOHUD", "EnoughAccepted", "enough accepted")), BX + 75.f, RY + 19.f, 9.5f, Soft, 0.5f); }
		else { Button(Say(NSLOCTEXT("MMOHUD", "Accept", "Accept")), BX, RY + 12.f, 150.f, 32.f, TEXT("accept_") + One.Id.ToString(), Green); }
	}
	const float BY = Y + H - 46.f;
	Text(Say(NSLOCTEXT("MMOHUD", "OnlyEnemiesFromTheNamedAreaCountTheRankDepen", "Only enemies from the named area count. The rank depends on their level.")), RX + 4.f, BY + 8.f, 9.f, Soft);
	if (ContractPage > 0) { Button(TEXT("<"), X + W - 190.f, BY, 44.f, 30.f, TEXT("contracts_back")); }
	Text(FString::Printf(TEXT("%d / %d"), ContractPage + 1, Pages), X + W - 108.f, BY + 7.f, 10.f, Soft, 0.5f, true);
	if (ContractPage + 1 < Pages) { Button(TEXT(">"), X + W - 66.f, BY, 44.f, 30.f, TEXT("contracts_next")); }
}

void AMMOHUD::DrawGroups(AMMOPlayerCharacter* Player)
{
	UMMOGroupFinderComponent* Finder = Player->GetGroupFinder();
	const UMMOClassComponent* Classes = Player->GetClasses();
	const UMMOPartyComponent* Party = Player->GetParty();
	if (!Finder || !Classes || !Party || Player->GetInstance() || !AMMOPortal::FindNear(*Player, EMMOPortalKind::GroupBoard, 200.f)) { bGroupsOpen = false; return; }
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now - GroupsRead > 1.0) { GroupsRead = Now; Finder->Server_Read(); }

	const TArray<TPair<FName, FText>> Goals = UMMOGroupFinderComponent::GetGoals(GetWorld());
	GroupGoal = FMath::Clamp(GroupGoal, 0, Goals.Num() - 1);
	const FName Goal = Goals[GroupGoal].Key;
	const float W = 780.f, H = 500.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.35f, Left = 196.f;
	Window(Say(NSLOCTEXT("MMOHUD", "GroupFinder", "Group finder")), EMMOIcon::Party, X, Y, W, H, TEXT("close_groups"));

	// What for, on the left.
	for (int32 i = 0; i < Goals.Num(); ++i)
	{
		Button(Fit(Goals[i].Value.ToString(), 10.f, Left - 20.f, true), X + 16.f, Y + 56.f + i * 40.f, Left, 34.f, FString::Printf(TEXT("group_goal_%d"), i),
			i == GroupGoal ? FLinearColor(0.32f, 0.2f, 0.05f, 1.f) : FLinearColor(0.05f, 0.11f, 0.2f, 1.f));
	}

	// Who is looking, on the right. "Everything" shows all of them.
	const float RX = X + Left + 32.f, RW = W - Left - 48.f, RowH = 54.f;
	const int32 Fits = 6;
	int32 Row = 0, More = 0;
	for (const FMMOGroupEntry& Entry : Finder->GetEntries())
	{
		if (Goal != UMMOGroupFinderComponent::Anything && Entry.Goal != Goal && Entry.Goal != UMMOGroupFinderComponent::Anything) { continue; }
		if (Row >= Fits) { ++More; continue; }
		const float RY = Y + 56.f + Row++ * RowH;
		const bool bMine = Player->GetPlayerState() && Entry.Id == Player->GetPlayerState()->GetPlayerId();
		Tile(PanelMaterial, RX, RY, RW, RowH - 6.f, bMine ? FLinearColor(1.f, 0.85f, 0.55f) : FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
		const TPair<FName, FText>* What = Goals.FindByPredicate([&Entry](const auto& G) { return G.Key == Entry.Goal; });
		Text(Fit(Say(NSLOCTEXT("MMOHUD", "NLevelN", "{0}  (level {1})"), *Entry.Leader, Entry.Level), 10.5f, 190.f, true), RX + 12.f, RY + 8.f, 10.5f, FLinearColor(1.f, 0.92f, 0.75f), 0.f, true);
		Text(What ? What->Value.ToString() : Entry.Goal.ToString(), RX + 12.f, RY + 27.f, 9.f, Soft);
		for (int32 i = 0; i < UMMOPartyComponent::MaxMembers; ++i)
		{
			const float IX = RX + 214.f + i * 36.f;
			const UMMOClassData* Class = Entry.Classes.IsValidIndex(i) ? Classes->GetClassData(Entry.Classes[i] == 255 ? INDEX_NONE : Entry.Classes[i]) : nullptr;
			Tile(SlotMaterial, IX, RY + 8.f, 32.f, 32.f, FLinearColor(0.4f, 0.32f, 0.2f), 2);
			if (Entry.Classes.IsValidIndex(i)) { Icon(Class ? EMMOIcon(Class->Symbol) : EMMOIcon::Person, IX + 4.f, RY + 12.f, 24.f, Class ? Class->Color : Soft); }
		}
		if (!bMine && !Party->IsInParty()) { Button(Say(NSLOCTEXT("MMOHUD", "Join", "Join")), RX + RW - 114.f, RY + 9.f, 102.f, 30.f, FString::Printf(TEXT("group_join_%d"), Entry.Id), Green); }
	}
	if (Row == 0) { Text(Say(NSLOCTEXT("MMOHUD", "NoNoteHangsHereYetBeTheFirst", "No note hangs here yet. Be the first!")), RX + RW * 0.5f, Y + 150.f, 11.f, Soft, 0.5f); }
	if (More > 0) { Text(Say(NSLOCTEXT("MMOHUD", "AndNMore", "and {0} more"), More), RX + RW * 0.5f, Y + 56.f + Fits * RowH, 9.f, Soft, 0.5f); }

	const float BY = Y + H - 82.f;
	if (!Finder->GetOffer().IsNone()) { Button(Say(NSLOCTEXT("MMOHUD", "TakeDownNote", "Take down note")), RX, BY, 170.f, 34.f, TEXT("group_withdraw"), Red); }
	else if (!Party->IsInParty() || Party->IsLeader())
	{
		if (!Party->IsInParty()) { Button(Say(NSLOCTEXT("MMOHUD", "QuickSearch", "Quick search")), RX, BY, 170.f, 34.f, TEXT("group_search"), Green); }
		Button(Say(NSLOCTEXT("MMOHUD", "PutUpNote", "Put up note")), RX + (Party->IsInParty() ? 0.f : 182.f), BY, 170.f, 34.f, TEXT("group_offer"));
	}
	const FString Roles[] = { Say(NSLOCTEXT("MMOHUD", "Fighter", "Fighter")), Say(NSLOCTEXT("MMOHUD", "Protector", "Protector")), Say(NSLOCTEXT("MMOHUD", "Healer", "Healer")) };
	Text(Say(NSLOCTEXT("MMOHUD", "YourRoleN", "Your role: {0}"), Roles[int32(UMMOGroupFinderComponent::GetRole(Classes->GetCurrentClass()))]), RX, Y + H - 42.f, 9.f, FLinearColor(0.65f, 0.85f, 1.f));
	Text(Say(NSLOCTEXT("MMOHUD", "TheNoteStaysUntilFiveHaveGatheredYouCanKeepP", "The note stays until five have gathered; you can keep playing.")), RX, Y + H - 26.f, 9.f, Soft);
}

void AMMOHUD::DrawInstance(AMMOPlayerCharacter* Player)
{
	const float Middle = ViewW * 0.5f;
	if (const UMMOGroupFinderComponent* Finder = Player->GetGroupFinder(); Finder && !Finder->GetOffer().IsNone() && !bGroupsOpen && !Player->GetInstance())
	{
		Icon(EMMOIcon::Party, 24.f, 142.f, 22.f, FLinearColor(1.f, 0.8f, 0.4f));
		const FString Line = Say(NSLOCTEXT("MMOHUD", "LookingForPlayers", "Looking for players"));
		Text(Line, 50.f, 146.f, 9.f, FLinearColor(1.f, 0.88f, 0.6f), 0.f, true);
		IconButton(EMMOIcon::Close, 58.f + TextWidth(Line, 9.f, true), 141.f, 24.f, TEXT("group_withdraw"), FLinearColor(0.35f, 0.05f, 0.04f));
	}
	const UMMOArenaComponent* Record = Player->GetArena();
	if (Record && Record->GetQueuedSize() > 0 && !bArenaOpen)
	{
		const FString Line = Say(NSLOCTEXT("MMOHUD", "ArenaNVNLookingForOpponentsN", "Arena {0}v{1}: looking for opponents  {2}"), Record->GetQueuedSize(), Record->GetQueuedSize(), *Clock(Record->GetQueuedSeconds()));
		const float W = TextWidth(Line, 10.f, true) + 88.f;
		Tile(PanelMaterial, Middle - W * 0.5f, 14.f, W, 32.f, FLinearColor(1.f, 1.f, 1.f, 0.85f), 1);
		Icon(EMMOIcon::Duel, Middle - W * 0.5f + 8.f, 18.f, 24.f, FLinearColor(1.f, 0.7f, 0.35f));
		Text(Line, Middle - W * 0.5f + 38.f, 21.f, 10.f, FLinearColor(1.f, 0.9f, 0.7f), 0.f, true);
		IconButton(EMMOIcon::Close, Middle + W * 0.5f - 32.f, 17.f, 26.f, TEXT("arena_leave"), FLinearColor(0.35f, 0.05f, 0.04f));
	}

	if (const AMMODungeonInstance* Dungeon = Cast<AMMODungeonInstance>(Player->GetInstance()))
	{
		const float W = 250.f, X = ViewW - W - 20.f, Y = 236.f;
		Tile(PanelMaterial, X, Y, W, 72.f, FLinearColor(1.f, 1.f, 1.f, 0.88f), 1);
		Icon(EMMOIcon::Skull, X + 10.f, Y + 14.f, 42.f, Dungeon->IsWon() ? FLinearColor(0.4f, 0.9f, 0.4f) : FLinearColor(1.f, 0.5f, 0.3f));
		Text(Fit(Dungeon->DisplayName.ToString(), 12.f, W - 74.f, true), X + 62.f, Y + 11.f, 12.f, FLinearColor(1.f, 0.88f, 0.6f), 0.f, true);
		Text(Dungeon->IsWon() ? (Say(NSLOCTEXT("MMOHUD", "DoneBackThroughThePortal", "Done! Back through the portal"))) : Dungeon->GetGroupsLeft() > 0 ? Say(NSLOCTEXT("MMOHUD", "GroupsNBoss", "Groups: {0}   ·   Boss"), Dungeon->GetGroupsLeft()) : (Say(NSLOCTEXT("MMOHUD", "DefeatTheBoss", "Defeat the boss"))),
			X + 62.f, Y + 37.f, 9.5f, FLinearColor(0.88f, 0.88f, 0.92f));
	}
	else if (const AMMOArenaInstance* Arena = Cast<AMMOArenaInstance>(Player->GetInstance()))
	{
		const EMMOArenaPhase Phase = Arena->GetPhase();
		const float Left = Arena->GetSecondsLeft();
		Tile(PanelMaterial, Middle - 60.f, 12.f, 120.f, 44.f, FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
		Text(Phase == EMMOArenaPhase::Fight ? Clock(Left) : (Say(NSLOCTEXT("MMOHUD", "Arena", "Arena"))), Middle, 20.f, 15.f, FLinearColor(1.f, 0.88f, 0.6f), 0.5f, true);
		float Rows[2] = { 62.f, 62.f };
		for (const AMMOPlayerCharacter* Member : Arena->GetMembers())
		{
			if (!Member || !Member->Attributes) { continue; }
			const int32 Side = Member->GetInstanceTeam() == Player->GetInstanceTeam() ? 0 : 1;
			const float X = Side == 0 ? Middle - 270.f : Middle + 70.f, W = 200.f;
			Text(Fit(UnitLabel(Member), 9.f, W, true), Side == 0 ? X + W : X, Rows[Side] - 44.f, 9.f, Side == 0 ? FLinearColor(0.7f, 1.f, 0.75f) : FLinearColor(1.f, 0.65f, 0.55f), Side == 0 ? 1.f : 0.f, true);
			Bar(X, Rows[Side] - 27.f, W, 13.f, Member->IsMMODead() ? 0.f : Member->Attributes->GetHealth() / FMath::Max(1.f, Member->Attributes->GetMaxHealth()), Side == 0 ? FLinearColor(0.1f, 0.6f, 0.15f) : FLinearColor(0.7f, 0.08f, 0.05f));
			Rows[Side] += 34.f;
		}
		if (Phase == EMMOArenaPhase::Countdown) { Text(FString::Printf(TEXT("%d"), FMath::CeilToInt(Left)), Middle, ViewH * 0.24f, 54.f, FLinearColor(1.f, 0.85f, 0.4f), 0.5f, true); }
		else if (Phase == EMMOArenaPhase::Over)
		{
			const bool bDraw = Arena->GetWinner() < 0, bWon = Arena->GetWinner() == Player->GetInstanceTeam();
			Text(bDraw ? Say(NSLOCTEXT("MMOHUD", "Draw", "Draw")) : bWon ? Say(NSLOCTEXT("MMOHUD", "Victory", "Victory")) : Say(NSLOCTEXT("MMOHUD", "Defeat", "Defeat")), Middle, ViewH * 0.24f, 40.f, bDraw ? Soft : bWon ? FLinearColor(0.5f, 1.f, 0.5f) : FLinearColor(1.f, 0.35f, 0.25f), 0.5f, true);
			if (!Arena->IsPractice() && Record) { Text(Say(NSLOCTEXT("MMOHUD", "RatingN2", "Rating {0}"), FString::Printf(TEXT("%+d"), Record->GetLastChange())), Middle, ViewH * 0.24f + 66.f, 15.f, FLinearColor(0.65f, 0.85f, 1.f), 0.5f, true); }
		}
	}
}

float AMMOHUD::DrawStatuses(const AUnitBase* Unit, float X, float Y, float Size, float Align, bool bTime, int32 Wanted, int32 PerRow)
{
	const UMMOStatusComponent* Status = UMMOStatusComponent::Find(Unit);
	if (!Status) { return 0.f; }
	TArray<int32, TInlineAllocator<16>> Which;
	for (int32 i = 0; i < Status->GetShown().Num(); ++i)
	{
		if (Wanted < 0 || MMOGetStatusInfo(Status->GetShown()[i].Type).bHarmful == (Wanted == 1)) { Which.Add(i); }
	}
	if (Which.IsEmpty()) { return 0.f; }
	const float Step = Size + 4.f, RowH = Size + (bTime ? 14.f : 4.f);
	for (int32 n = 0; n < Which.Num(); ++n)
	{
		const FMMOStatusView& View = Status->GetShown()[Which[n]];
		const FMMOStatusInfo& Info = MMOGetStatusInfo(View.Type);
		const int32 Row = n / PerRow, InRow = FMath::Min(PerRow, Which.Num() - Row * PerRow);
		const float PX = X + (n % PerRow) * Step - (InRow * Step - 4.f) * Align, PY = Y + Row * RowH, Left = Status->GetRemaining(View);
		// About to end: it breathes.
		const float Fade = Left < 5.f && View.Duration > 8.f ? 0.65f + 0.35f * FMath::Sin(GetWorld()->GetTimeSeconds() * 7.f) : 1.f;
		Tile(SlotMaterial, PX, PY, Size, Size, (Info.bHarmful ? FLinearColor(0.75f, 0.12f, 0.08f) : FLinearColor(0.15f, 0.6f, 0.25f)) * Fade, 2);
		Icon(EMMOIcon(Info.Symbol), PX + 3.f, PY + 3.f, Size - 6.f, Info.Color * Fade);
		if (View.Duration > 0.f) { Tile(CooldownMaterial, PX + 2.f, PY + 2.f, Size - 4.f, Size - 4.f, FLinearColor(0.f, 0.f, 0.f, 0.55f), FMath::RoundToInt((1.f - Left / View.Duration) * 1000.f)); }
		if (View.Stacks > 1) { Text(FString::FromInt(View.Stacks), PX + Size - 2.f, PY + Size - 14.f, 9.f, FLinearColor::White, 1.f, true); }
		if (!bTime) { continue; }
		Text(MMOFormatSeconds(Left).ToString(), PX + Size * 0.5f, PY + Size - 1.f, 8.f, FLinearColor(0.9f, 0.9f, 0.9f), 0.5f, true);
		const FString Name = FString::Printf(TEXT("status_%d_%d"), Unit->GetUniqueID(), Which[n]);
		Box(Name, PX, PY, Size, Size);
		StatusTips.Add({ FName(Name), Unit, Which[n] });
	}
	return ((Which.Num() - 1) / PerRow + 1) * RowH;
}

void AMMOHUD::DrawGeneralTalents(AMMOPlayerCharacter* Player, float X, float Y, float W)
{
	const UMMOTalentComponent* T = Player->GetTalents();
	const int32 Num = int32(EMMOTalent::Count);
	const float RowH = 62.f;
	static const EMMOIcon Symbols[] = { EMMOIcon::Heart, EMMOIcon::Drop, EMMOIcon::Sword, EMMOIcon::Hourglass, EMMOIcon::Heal, EMMOIcon::Star };
	float RowY = Y + 56.f;
	for (int32 i = 0; i < Num; ++i, RowY += RowH)
	{
		const EMMOTalent Talent = EMMOTalent(i);
		const int32 Rank = T->GetRank(Talent);
		Tile(PanelMaterial, X + 14.f, RowY, W - 28.f, RowH - 6.f, FLinearColor(0.9f, 0.85f, 1.f, 0.85f), 1);
		Tile(SlotMaterial, X + 21.f, RowY + 6.f, 44.f, 44.f, Rank > 0 ? FLinearColor(0.64f, 0.21f, 0.93f) : FLinearColor(0.3f, 0.3f, 0.32f), 2);
		Icon(Symbols[FMath::Min(i, int32(UE_ARRAY_COUNT(Symbols)) - 1)], X + 27.f, RowY + 12.f, 32.f, FLinearColor(0.8f, 0.6f, 1.f), Rank == 0);
		Text(MMOGetTalentName(Talent).ToString(), X + 76.f, RowY + 6.f, 11.f, FLinearColor(1.f, 0.92f, 0.78f), 0.f, true);
		Text(Fit(MMOGetTalentDesc(Talent).ToString(), 9.f, 280.f), X + 76.f, RowY + 27.f, 9.f, Soft);
		for (int32 r = 0; r < T->MaxRankPerTalent; ++r) { Icon(EMMOIcon::Dot, X + W - 72.f - (T->MaxRankPerTalent - r) * 16.f, RowY + 20.f, 16.f, r < Rank ? FLinearColor(0.75f, 0.4f, 1.f) : FLinearColor(0.12f, 0.12f, 0.15f)); }
		if (T->CanInvest(Talent)) { IconButton(EMMOIcon::Plus, X + W - 58.f, RowY + 12.f, 32.f, FString::Printf(TEXT("talent_%d"), i), Green); }
	}
	Button(Say(NSLOCTEXT("MMOHUD", "ResetPoints", "Reset points")), X + 16.f, RowY + 2.f, 190.f, 30.f, TEXT("talent_reset"), Red);
	RowY += 42.f;
	Heading(Say(NSLOCTEXT("MMOHUD", "SavedBuilds", "Saved builds")), X + 14.f, RowY, W - 28.f);
	RowY += 30.f;
	for (int32 s = 0; s < T->NumSpecSlots; ++s, RowY += 32.f)
	{
		const bool bSet = T->IsSpecSlotSet(s);
		Text(Say(NSLOCTEXT("MMOHUD", "BuildNN", "Build {0}{1}"), s + 1, bSet ? FString() : Say(NSLOCTEXT("MMOHUD", "Empty", "  (empty)"))), X + 24.f, RowY + 4.f, 10.f, bSet ? FLinearColor::White : Soft);
		Button(Say(NSLOCTEXT("MMOHUD", "Save", "Save")), X + W - 224.f, RowY, 100.f, 26.f, FString::Printf(TEXT("spec_save_%d"), s));
		if (bSet) { Button(Say(NSLOCTEXT("MMOHUD", "Apply", "Apply")), X + W - 118.f, RowY, 100.f, 26.f, FString::Printf(TEXT("spec_apply_%d"), s), Green); }
	}
}

// ---- Achievements -----------------------------------------------------------------------------

void AMMOHUD::DrawAchievements(AMMOPlayerCharacter* Player)
{
	const UMMOAchievementComponent* A = Player->GetAchievements();
	if (!A) { return; }
	const int32 Num = int32(EMMOAchievement::Count);
	const float W = 540.f, RowH = 60.f, H = 100.f + Num * RowH, X = (ViewW - W) * 0.5f, Y = FMath::Max(14.f, (ViewH - H) * 0.35f);
	Window(Say(NSLOCTEXT("MMOHUD", "AchievementsAndTitles", "Achievements and titles")), EMMOIcon::Trophy, X, Y, W, H, TEXT("close_achievements"));
	Text(Say(NSLOCTEXT("MMOHUD", "DefeatedNQuestsNDuelsN", "Defeated {0}     Quests {1}     Duels {2}"), A->GetTotalKills(), A->GetQuestsCompleted(), A->GetDuelsWon()), X + 20.f, Y + 56.f, 10.f, Soft, 0.f, true);
	float RowY = Y + 82.f;
	for (int32 i = 0; i < Num; ++i, RowY += RowH)
	{
		const EMMOAchievement Which = EMMOAchievement(i);
		const bool bHave = A->IsUnlocked(Which);
		FText Name, Desc, Title;
		MMOGetAchievementInfo(Which, Name, Desc, Title);
		Tile(PanelMaterial, X + 14.f, RowY, W - 28.f, RowH - 6.f, bHave ? FLinearColor(1.f, 0.95f, 0.8f) : FLinearColor(0.7f, 0.7f, 0.75f, 0.7f), 1);
		Icon(bHave ? EMMOIcon::Trophy : EMMOIcon::Lock, X + 25.f, RowY + 9.f, 36.f, bHave ? FLinearColor(1.f, 0.7f, 0.2f) : FLinearColor(0.4f, 0.4f, 0.45f), !bHave);
		Text(Name.ToString(), X + 74.f, RowY + 7.f, 11.f, bHave ? FLinearColor(1.f, 0.88f, 0.55f) : Soft, 0.f, true);
		Text(Desc.ToString(), X + 74.f, RowY + 28.f, 9.f, Soft);
		if (bHave) { Button(Say(NSLOCTEXT("MMOHUD", "WearTitle", "Wear title")), X + W - 136.f, RowY + 12.f, 110.f, 28.f, FString::Printf(TEXT("title_%d"), i)); }
	}
}

// ---- Guild ------------------------------------------------------------------------------------

void AMMOHUD::DrawGuild(AMMOPlayerCharacter* Player)
{
	const UMMOGuildComponent* G = Player->GetGuild();
	if (!G) { return; }
	const float W = 480.f, H = 380.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.35f;
	auto RankName = [](EMMOGuildRank R) { return R == EMMOGuildRank::Leader ? Say(NSLOCTEXT("MMOHUD", "Leader", "Leader")) : R == EMMOGuildRank::Officer ? Say(NSLOCTEXT("MMOHUD", "Officer", "Officer")) : Say(NSLOCTEXT("MMOHUD", "Member", "Member")); };
	Window(G->IsInGuild() ? G->GetGuildName() : (Say(NSLOCTEXT("MMOHUD", "Guild", "Guild"))), EMMOIcon::Shield, X, Y, W, H, TEXT("close_guild"));
	if (!G->IsInGuild())
	{
		Icon(EMMOIcon::Shield, X + W * 0.5f - 50.f, Y + 90.f, 100.f, FLinearColor(0.5f, 0.55f, 0.7f));
		Text(Say(NSLOCTEXT("MMOHUD", "YouAreNotInAGuild", "You are not in a guild.")), X + W * 0.5f, Y + 208.f, 12.f, Soft, 0.5f);
		Button(Say(NSLOCTEXT("MMOHUD", "FoundAGuild", "Found a guild")), X + W * 0.5f - 100.f, Y + 244.f, 200.f, 36.f, TEXT("guild_create"), Green);
		return;
	}
	Heading(Say(NSLOCTEXT("MMOHUD", "MembersYourRankN", "Members   (your rank: {0})"), RankName(G->GetRank())), X + 14.f, Y + 54.f, W - 28.f);
	float RowY = Y + 86.f;
	for (const AMMOPlayerCharacter* Member : G->GetGuildMembers())
	{
		if (!Member || !Member->GetGuild() || RowY > Y + H - 90.f) { continue; }
		const EMMOGuildRank Rank = Member->GetGuild()->GetRank();
		Icon(Rank == EMMOGuildRank::Leader ? EMMOIcon::Trophy : Rank == EMMOGuildRank::Officer ? EMMOIcon::Star : EMMOIcon::Dot, X + 24.f, RowY, 22.f, FLinearColor(1.f, 0.72f, 0.3f));
		Text(UnitLabel(Member), X + 56.f, RowY + 1.f, 11.f, FLinearColor::White, 0.f, true);
		Text(RankName(Rank), X + W - 26.f, RowY + 2.f, 9.5f, Soft, 1.f);
		RowY += 27.f;
	}
	float BX = X + 16.f;
	const float BY = Y + H - 48.f;
	auto Add = [&](const FString& Label, const TCHAR* Name, const FLinearColor& Color) { Button(Label, BX, BY, 140.f, 32.f, Name, Color); BX += 148.f; };
	if (G->GetRank() != EMMOGuildRank::Member) { Add(Say(NSLOCTEXT("MMOHUD", "Invite", "Invite")), TEXT("guild_invite"), Green); }
	if (G->GetRank() == EMMOGuildRank::Leader) { Add(Say(NSLOCTEXT("MMOHUD", "Promote", "Promote")), TEXT("guild_promote"), FLinearColor(0.05f, 0.11f, 0.2f)); }
	Add(Say(NSLOCTEXT("MMOHUD", "Leave", "Leave")), TEXT("guild_leave"), Red);
}

// ---- Trade ------------------------------------------------------------------------------------

void AMMOHUD::DrawTrade(AMMOPlayerCharacter* Player)
{
	const UMMOTradeComponent* T = Player->GetTrade();
	const UMMOInventoryComponent* Inv = Player->GetInventory();
	if (!T || !Inv || !T->IsTrading()) { return; }
	const UMMOTradeComponent* Other = T->GetPartner() ? T->GetPartner()->GetTrade() : nullptr;
	const float W = 640.f, H = 640.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.3f, Half = W * 0.5f - 22.f;
	Window(Say(NSLOCTEXT("MMOHUD", "TradeWithN", "Trade with {0}"), *UnitLabel(T->GetPartner())), EMMOIcon::Trade, X, Y, W, H, TEXT("trade_cancel"));

	auto Offer = [&](float OX, const FString& Title, const UMMOTradeComponent* From, const TCHAR* Prefix)
	{
		Heading(Title, OX, Y + 54.f, Half);
		if (!From) { return; }
		const TArray<FName> Ids = From->GetOfferItems();
		const float Size = (Half - 3.f * 6.f) / 4.f;
		for (int32 i = 0; i < FMath::Max(4, Ids.Num()) && i < 8; ++i)
		{
			const FMMOItemDef Item = Ids.IsValidIndex(i) ? Inv->GetItemDef(Ids[i]) : FMMOItemDef();
			ItemSlot(FString::Printf(TEXT("%s%d"), Prefix, i), OX + (i % 4) * (Size + 6.f), Y + 86.f + (i / 4) * (Size + 6.f), Size, Item.IsValid() ? &Item : nullptr, EMMOIcon::Count);
		}
		Money(From->GetOfferGold(), OX + 4.f, Y + 250.f, 12.f);
		if (From->IsConfirmed())
		{
			Icon(EMMOIcon::Check, OX + Half - 112.f, Y + 247.f, 24.f, FLinearColor(0.3f, 0.9f, 0.35f));
			Text(Say(NSLOCTEXT("MMOHUD", "Confirmed", "Confirmed")), OX + Half, Y + 250.f, 10.f, FLinearColor(0.45f, 1.f, 0.5f), 1.f, true);
		}
	};
	Offer(X + 16.f, Say(NSLOCTEXT("MMOHUD", "YourOffer", "Your offer")), T, TEXT("trade_remove_"));
	Offer(X + W * 0.5f + 6.f, Say(NSLOCTEXT("MMOHUD", "NSOffer", "{0}'s offer"), *UnitLabel(T->GetPartner())), Other, TEXT("trade_other_"));
	IconButton(EMMOIcon::Minus, X + 130.f, Y + 246.f, 26.f, TEXT("trade_gold_minus"), FLinearColor(0.05f, 0.11f, 0.2f));
	IconButton(EMMOIcon::Plus, X + 160.f, Y + 246.f, 26.f, TEXT("trade_gold_plus"), FLinearColor(0.05f, 0.11f, 0.2f));

	Heading(Say(NSLOCTEXT("MMOHUD", "YourBagClickToOffer", "Your bag   (click to offer)")), X + 14.f, Y + 282.f, W - 28.f);
	BagGrid(*Inv, TEXT("trade_add_"), X + 22.f, Y + 314.f, W - 44.f, H - 314.f - 60.f);
	Button(Say(NSLOCTEXT("MMOHUD", "Confirm", "Confirm")), X + W - 340.f, Y + H - 46.f, 156.f, 32.f, TEXT("trade_confirm"), Green);
	Button(Say(NSLOCTEXT("MMOHUD", "Cancel", "Cancel")), X + W - 176.f, Y + H - 46.f, 156.f, 32.f, TEXT("trade_cancel"), Red);
}

// ---- Menu -------------------------------------------------------------------------------------

void AMMOHUD::DrawMenu()
{
	static const TPair<EMMOCommand, EMMOIcon> Entries[] = { { EMMOCommand::Inventory, EMMOIcon::Bag }, { EMMOCommand::QuestLog, EMMOIcon::Scroll },
		{ EMMOCommand::Talents, EMMOIcon::Star }, { EMMOCommand::Achievements, EMMOIcon::Trophy }, { EMMOCommand::Guild, EMMOIcon::Shield }, { EMMOCommand::Store, EMMOIcon::Coin },
		{ EMMOCommand::PartyInvite, EMMOIcon::Party }, { EMMOCommand::PartyLeave, EMMOIcon::Quit }, { EMMOCommand::PartyAccept, EMMOIcon::Check },
		{ EMMOCommand::Trade, EMMOIcon::Trade }, { EMMOCommand::Duel, EMMOIcon::Duel }, { EMMOCommand::ViewMode, EMMOIcon::Eye } };
	const float BW = 250.f, BH = 40.f, Gap = 8.f;
	const int32 Rows = (UE_ARRAY_COUNT(Entries) + 1) / 2;
	const float W = 2.f * BW + Gap + 36.f, H = 62.f + (Rows + 6) * (BH + Gap) + 22.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.38f;
	Window(Say(NSLOCTEXT("MMOHUD", "Menu", "Menu")), EMMOIcon::Gear, X, Y, W, H, TEXT("menu_toggle"));
	float RowY = Y + 60.f;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Entries); ++i)
	{
		const float BX = X + 18.f + (i % 2) * (BW + Gap);
		const FString Name = FString::Printf(TEXT("cmd_%d"), int32(Entries[i].Key));
		Tile(ButtonMaterial, BX, RowY, BW, BH, FLinearColor(0.05f, 0.11f, 0.2f), IsHovered(Name) ? 1 : 0);
		Box(Name, BX, RowY, BW, BH);
		Icon(Entries[i].Value, BX + 10.f, RowY + 6.f, 28.f, FLinearColor(1.f, 0.74f, 0.36f));
		Text(FMMOControls::Info(Entries[i].Key).Label.ToString(), BX + 48.f, RowY + 10.f, 11.f, FLinearColor(1.f, 0.94f, 0.82f), 0.f, true);
		Text(KeyOf(Entries[i].Key), BX + BW - 14.f, RowY + 12.f, 9.f, Soft, 1.f, true);
		if (i % 2) { RowY += BH + Gap; }
	}
	RowY += Gap;
	const float Wide = W - 36.f;
	Button(Say(NSLOCTEXT("MMOHUD", "Characters", "Characters")), X + 18.f, RowY, Wide, BH, TEXT("chars_toggle"), Green); RowY += BH + Gap;
	Button(Say(NSLOCTEXT("MMOHUD", "Controls", "Controls")), X + 18.f, RowY, Wide, BH, TEXT("menu_controls")); RowY += BH + Gap;
	Button(Say(NSLOCTEXT("MMOHUD", "LanguageN", "Language: {0}"), FMMOLanguage::GetLabel()), X + 18.f, RowY, Wide, BH, TEXT("menu_language")); RowY += BH + Gap;
	Button(Say(NSLOCTEXT("MMOHUD", "LookN", "Look: {0}"), UMMOLookComponent::GetLabel().ToString()), X + 18.f, RowY, Wide, BH, TEXT("menu_look")); RowY += BH + Gap;
	Button(Say(NSLOCTEXT("MMOHUD", "Continue", "Continue")), X + 18.f, RowY, Wide, BH, TEXT("menu_toggle")); RowY += BH + Gap;
	Button(Say(NSLOCTEXT("MMOHUD", "QuitGame", "Quit game")), X + 18.f, RowY, Wide, BH, TEXT("menu_quit"), Red);
}

void AMMOHUD::DrawControls()
{
	const AMMOPlayerController* PC = GetMMOController();
	const FMMOControls& Controls = FMMOControls::Get();
	if (!PC) { return; }
	constexpr int32 Num = int32(EMMOCommand::Count), Columns = 3, Rows = (Num + Columns - 1) / Columns;
	const float RowH = 38.f, ColW = 336.f, W = Columns * ColW + 24.f, H = 92.f + Rows * RowH + 150.f, X = (ViewW - W) * 0.5f, Y = FMath::Max(10.f, (ViewH - H) * 0.38f);
	const EMMOCommand Waiting = PC->GetWaitingCommand();
	Window(Say(NSLOCTEXT("MMOHUD", "Controls", "Controls")), EMMOIcon::Gear, X, Y, W, H, TEXT("menu_back"));
	Text(Waiting != EMMOCommand::Count ? Say(NSLOCTEXT("MMOHUD", "PressTheNewKeyNowEscCancels", "Press the new key now  (Esc cancels)")) : Say(NSLOCTEXT("MMOHUD", "ClickAKeyToRebindIt", "Click a key to rebind it")),
		X + 22.f, Y + 56.f, 10.5f, Waiting != EMMOCommand::Count ? FLinearColor(1.f, 0.8f, 0.3f) : Soft);
	for (int32 i = 0; i < Num; ++i)
	{
		const EMMOCommand Command = EMMOCommand(i);
		const float CX = X + 22.f + (i / Rows) * ColW, CY = Y + 84.f + (i % Rows) * RowH;
		Text(FMMOControls::Info(Command).Label.ToString(), CX, CY + 6.f, 10.f);
		const bool bWaiting = Command == Waiting;
		Button(bWaiting ? FString(TEXT("…")) : KeyOf(Command), CX + 168.f, CY, 142.f, RowH - 7.f, FString::Printf(TEXT("bind_%d"), i),
			bWaiting ? FLinearColor(0.45f, 0.28f, 0.02f) : !Controls.GetKey(Command).IsValid() ? Red : FLinearColor(0.05f, 0.11f, 0.2f));
	}
	float RowY = Y + 92.f + Rows * RowH;
	Heading(Say(NSLOCTEXT("MMOHUD", "Mouse", "Mouse")), X + 14.f, RowY, W - 28.f);
	RowY += 32.f;
	auto Check = [&](bool bOn, const FString& Label, float CX, const TCHAR* Name)
	{
		IconButton(bOn ? EMMOIcon::Check : EMMOIcon::Count, CX, RowY, 28.f, Name, bOn ? Green : FLinearColor(0.05f, 0.11f, 0.2f));
		Text(Label, CX + 38.f, RowY + 5.f, 10.f);
	};
	Check(Controls.bInvertX, Say(NSLOCTEXT("MMOHUD", "InvertLeftRight", "invert left/right")), X + 22.f, TEXT("ctl_invertx"));
	Check(Controls.bInvertY, Say(NSLOCTEXT("MMOHUD", "InvertUpDown", "invert up/down")), X + 250.f, TEXT("ctl_inverty"));
	Text(Say(NSLOCTEXT("MMOHUD", "SpeedN", "Speed  {0}"), FString::Printf(TEXT("%.1f"), Controls.Sensitivity)), X + 480.f, RowY + 5.f, 10.f);
	IconButton(EMMOIcon::Minus, X + 570.f, RowY, 28.f, TEXT("ctl_slower"), FLinearColor(0.05f, 0.11f, 0.2f));
	IconButton(EMMOIcon::Plus, X + 604.f, RowY, 28.f, TEXT("ctl_faster"), FLinearColor(0.05f, 0.11f, 0.2f));
	Text(Say(NSLOCTEXT("MMOHUD", "HoldLeftTurnCameraHoldRightSteerCharacterBot", "Hold left: turn camera     Hold right: steer character     Both: run")), X + W - 22.f, RowY + 6.f, 8.5f, Soft, 1.f);
	RowY += 44.f;
	Button(Say(NSLOCTEXT("MMOHUD", "Back", "Back")), X + 18.f, RowY, 220.f, 34.f, TEXT("menu_back"), Green);
	Button(Say(NSLOCTEXT("MMOHUD", "ResetEverything", "Reset everything")), X + W - 238.f, RowY, 220.f, 34.f, TEXT("ctl_reset"), Red);
}
