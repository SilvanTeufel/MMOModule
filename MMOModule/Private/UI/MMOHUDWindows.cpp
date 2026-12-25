// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOHUD.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/WeaponComponent.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Guild/MMOGuildComponent.h"
#include "Input/MMOControls.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Items/MMOItemTypes.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Progression/MMOProgressionComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Store/MMOVendor.h"
#include "Talents/MMOTalentComponent.h"
#include "Trade/MMOTradeComponent.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOIcons.h"
#include "UI/MMOPreviewStage.h"

using namespace MMOHUDText;

namespace
{
	const FLinearColor Soft(0.68f, 0.7f, 0.76f);
	const FLinearColor Green(0.04f, 0.2f, 0.07f);
	const FLinearColor Red(0.3f, 0.04f, 0.03f);
}

void AMMOHUD::BagGrid(const UMMOInventoryComponent& Bag, const TCHAR* Prefix, float X, float Y, float W, float H)
{
	const TArray<FName> Ids = Bag.GetBagItemIds();
	const int32 Slots = FMath::Max3(1, Bag.GetBagCapacity(), Ids.Num());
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
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	const int32 Level = Player && Player->GetProgression() ? Player->GetProgression()->Level : 1;
	for (int32 i = 0; i < Slots; ++i)
	{
		const FMMOItemDef Item = Ids.IsValidIndex(i) ? Bag.GetItemDef(Ids[i]) : FMMOItemDef();
		ItemSlot(FString::Printf(TEXT("%s%d"), Prefix, i), X + (i % Columns) * (Size + Gap), Y + (i / Columns) * (Size + Gap), Size,
			Item.IsValid() ? &Item : nullptr, EMMOIcon::Count, Item.RequiredLevel <= Level);
	}
}

// ---- Inventory --------------------------------------------------------------------------------

void AMMOHUD::DrawInventory(AMMOPlayerCharacter* Player)
{
	const UMMOInventoryComponent* Inv = Player->GetInventory();
	if (!Inv) { return; }
	const float W = 456.f, H = 792.f, X = ViewW - W - 20.f, Y = 14.f;
	Window(TEXT("Ausrüstung"), EMMOIcon::Bag, X, Y, W, H, TEXT("close_inventory"));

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
		{ EMMOEquipSlot::Helmet, EMMOIcon::Helm, -67.5f }, { EMMOEquipSlot::Necklace, EMMOIcon::Necklace, -22.5f },
		{ EMMOEquipSlot::Belt, EMMOIcon::Belt, 22.5f }, { EMMOEquipSlot::Ring2, EMMOIcon::Ring, 67.5f },
		{ EMMOEquipSlot::Ring1, EMMOIcon::Ring, 112.5f }, { EMMOEquipSlot::Weapon, EMMOIcon::Sword, 157.5f },
		{ EMMOEquipSlot::Gloves, EMMOIcon::Gauntlet, 202.5f }, { EMMOEquipSlot::Chest, EMMOIcon::Plate, 247.5f },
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
	Heading(FString::Printf(TEXT("Tasche   %d / %d"), Inv->GetBagCount(), Inv->GetBagCapacity()), X + 14.f, RowY, W - 28.f);
	if (Player->GetWeaponComponent()) { Money(Player->GetWeaponComponent()->GetGold(), X + W - 24.f, RowY + 2.f, 12.f, 1.f); }
	RowY += 30.f;
	BagGrid(*Inv, TEXT("bag_"), X + 16.f, RowY, W - 32.f, Y + H - 16.f - RowY);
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

	Heading(TEXT("Kaufen"), X + 14.f, Y + 54.f, W - 28.f);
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
		ItemSlot(FString::Printf(TEXT("buy_%d"), i), CX, CY, Size, &Item, EMMOIcon::Count, Gold >= Item.Price && Level >= Item.RequiredLevel);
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
	Heading(TEXT("Verkaufen   (anklicken)"), X + 14.f, SellY, W - 28.f);
	BagGrid(*Inv, TEXT("sell_"), X + 16.f, SellY + 32.f, W - 32.f, Y + H - 16.f - SellY - 32.f);
}

// ---- Tooltip ----------------------------------------------------------------------------------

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
		Lines.Add({ FString::Printf(TEXT("%s  ·  %s"), *MMOGetRarityName(Item.Rarity).ToString(), SlotLabel(Item.Slot)), Soft, 9.f });
		if (Item.Slot == EMMOEquipSlot::Weapon)
		{
			Lines.Add({ FString::Printf(TEXT("%.0f Schaden alle %.1f s"), Item.WeaponDamage, Item.WeaponInterval), FLinearColor::White });
			Lines.Add({ Item.WeaponRange > 400.f ? FString::Printf(TEXT("Reichweite %.0f m"), Item.WeaponRange / 100.f) : FString(TEXT("Nahkampf")), Soft });
		}
		if (Item.BonusHealth != 0.f) { Lines.Add({ FString::Printf(TEXT("+%.0f Leben"), Item.BonusHealth), Good }); }
		if (Item.BonusMana != 0.f) { Lines.Add({ FString::Printf(TEXT("+%.0f Mana"), Item.BonusMana), Good }); }
		if (Item.ExtraBagSlots != 0) { Lines.Add({ FString::Printf(TEXT("+%d Taschenplätze"), Item.ExtraBagSlots), Good }); }
		if (Item.RequiredLevel > 1) { Lines.Add({ FString::Printf(TEXT("Benötigt Stufe %d"), Item.RequiredLevel), Level >= Item.RequiredLevel ? Soft : Bad }); }
		const FMMOItemDef Worn = Inv.GetItemDef(Inv.GetEquippedId(Item.Slot));
		if (!Hovered.StartsWith(TEXT("equip_")) && Worn.IsValid() && Worn.ItemId != Item.ItemId) { Lines.Add({ TEXT("Angelegt: ") + Worn.DisplayName.ToString(), MMOGetRarityColor(Worn.Rarity) * 0.8f, 9.f }); }
		if (bStore) { Lines.Add({ FString::Printf(TEXT("Preis: %d Gold"), FMath::Max(0, Item.Price)), Gold }); }
		else if (Hovered.StartsWith(TEXT("sell_"))) { Lines.Add({ FString::Printf(TEXT("Verkaufen für %d Gold"), Inv.GetSellValue(FCString::Atoi(*Hovered.RightChop(5)))), Gold }); }
		else if (Hovered.StartsWith(TEXT("bag_"))) { Lines.Add({ TEXT("Klick: anlegen"), Soft, 9.f }); }
		else if (Hovered.StartsWith(TEXT("equip_"))) { Lines.Add({ TEXT("Klick: ablegen"), Soft, 9.f }); }
	}
	else if (Hovered.StartsWith(TEXT("equip_"))) { Title = SlotLabel(EMMOEquipSlot(FCString::Atoi(*Hovered.RightChop(6)))); Lines.Add({ TEXT("Nichts angelegt"), Soft }); }
	else if (Hovered.StartsWith(TEXT("buypotion_"))) { Title = Hovered.EndsWith(TEXT("0")) ? TEXT("Heiltrank") : TEXT("Manatrank"); Lines.Add({ TEXT("Klick: kaufen"), Soft, 9.f }); }
	else if (Hovered.StartsWith(TEXT("ability_")))
	{
		const UMMOGameplayAbility* Info = Player->GetAbilityInfo(FCString::Atoi(*Hovered.RightChop(8)));
		if (!Info) { return; }
		Title = Info->DisplayName.ToString();
		TitleColor = FLinearColor(1.f, 0.85f, 0.5f);
		if (!Info->Description.IsEmpty()) { Lines.Add({ Info->Description.ToString(), FLinearColor(0.88f, 0.88f, 0.92f), 9.5f }); }
		Lines.Add({ FString::Printf(TEXT("%.0f Mana  ·  %s  ·  %.1f s Abklingzeit"), Info->ManaCost, Info->CastTime > 0.f ? *FString::Printf(TEXT("%.1f s Zauberzeit"), Info->CastTime) : TEXT("Sofort"), Info->CooldownSeconds), Soft, 9.f });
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
	Window(TEXT("Questlog"), EMMOIcon::Scroll, X, Y, W, H, TEXT("close_quests"));
	const AMMOVendor* Vendor = Player->GetCurrentVendor();

	Heading(TEXT("Aktiv"), X + 14.f, Y + 54.f, W - 28.f);
	float RowY = Y + 84.f;
	if (Q->GetActiveQuestCount() == 0) { Text(TEXT("Keine aktiven Quests"), RowX + 8.f, RowY + 2.f, 10.f, Soft); RowY += 26.f; }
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
		const TCHAR* Verb = Type == EMMOObjectiveType::TalkTo ? TEXT("Aufgesucht") : Type == EMMOObjectiveType::Collect ? TEXT("Gesammelt") : TEXT("Erlegt");
		if (bDone) { Text(TEXT("Erledigt"), RowX + 52.f, RowY + 28.f, 9.f, FLinearColor(0.45f, 0.8f, 0.45f)); }
		else { Bar(RowX + 52.f, RowY + 29.f, 180.f, 16.f, float(Quest.Progress) / Goal, bReady ? FLinearColor(0.15f, 0.6f, 0.15f) : FLinearColor(0.75f, 0.5f, 0.1f), FString::Printf(TEXT("%s %d / %d"), Verb, Quest.Progress, Goal)); }
		if (bReady && Vendor && !bChoose) { Button(TEXT("Abgeben"), RowX + RowW - 104.f, RowY + 14.f, 94.f, 28.f, TEXT("turnin_") + Quest.QuestId.ToString(), Green); }
		if (bChoose)
		{
			Text(TEXT("Belohnung wählen:"), RowX + 52.f, RowY + 74.f, 9.5f, Soft);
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
	Heading(FString::Printf(TEXT("Angeboten von %s"), *Vendor->VendorName.ToString()), X + 14.f, RowY, W - 28.f);
	RowY += 30.f;
	for (const FName Id : Vendor->GetQuestsForOffer())
	{
		// Neither what is already taken nor what still needs another quest first.
		if (!Q->IsQuestAvailable(Id) || !Q->GetQuestDef(Id).IsValid()) { continue; }
		if (RowY + 38.f > Bottom) { break; }
		Tile(PanelMaterial, RowX, RowY, RowW, 38.f, FLinearColor(0.85f, 0.9f, 1.f, 0.85f), 1);
		Icon(EMMOIcon::Exclamation, RowX + 8.f, RowY + 6.f, 26.f, FLinearColor(1.f, 0.72f, 0.15f));
		Text(Fit(Q->GetQuestTitle(Id).ToString(), 10.5f, RowW - 160.f, true), RowX + 42.f, RowY + 10.f, 10.5f, FLinearColor(1.f, 0.92f, 0.75f), 0.f, true);
		Button(TEXT("Annehmen"), RowX + RowW - 104.f, RowY + 6.f, 96.f, 26.f, TEXT("accept_") + Id.ToString(), Green);
		RowY += 42.f;
	}
}

// ---- Talents ----------------------------------------------------------------------------------

void AMMOHUD::DrawTalents(AMMOPlayerCharacter* Player)
{
	const UMMOTalentComponent* T = Player->GetTalents();
	if (!T) { return; }
	const int32 Num = int32(EMMOTalent::Count);
	const float W = 520.f, RowH = 62.f, H = 62.f + Num * RowH + 62.f + 30.f + T->NumSpecSlots * 32.f, X = (ViewW - W) * 0.5f, Y = FMath::Max(14.f, (ViewH - H) * 0.35f);
	Window(TEXT("Talente"), EMMOIcon::Star, X, Y, W, H, TEXT("close_talents"));
	Text(FString::Printf(TEXT("%d Punkte frei"), T->GetAvailablePoints()), X + W - 56.f, Y + 19.f, 11.f, T->GetAvailablePoints() > 0 ? FLinearColor(0.5f, 1.f, 0.5f) : Soft, 1.f, true);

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
	Button(TEXT("Punkte zurücksetzen"), X + 16.f, RowY + 2.f, 190.f, 30.f, TEXT("talent_reset"), Red);
	RowY += 42.f;
	Heading(TEXT("Gespeicherte Verteilungen"), X + 14.f, RowY, W - 28.f);
	RowY += 30.f;
	for (int32 s = 0; s < T->NumSpecSlots; ++s, RowY += 32.f)
	{
		const bool bSet = T->IsSpecSlotSet(s);
		Text(FString::Printf(TEXT("Verteilung %d%s"), s + 1, bSet ? TEXT("") : TEXT("  (leer)")), X + 24.f, RowY + 4.f, 10.f, bSet ? FLinearColor::White : Soft);
		Button(TEXT("Speichern"), X + W - 224.f, RowY, 100.f, 26.f, FString::Printf(TEXT("spec_save_%d"), s));
		if (bSet) { Button(TEXT("Anwenden"), X + W - 118.f, RowY, 100.f, 26.f, FString::Printf(TEXT("spec_apply_%d"), s), Green); }
	}
}

// ---- Achievements -----------------------------------------------------------------------------

void AMMOHUD::DrawAchievements(AMMOPlayerCharacter* Player)
{
	const UMMOAchievementComponent* A = Player->GetAchievements();
	if (!A) { return; }
	const int32 Num = int32(EMMOAchievement::Count);
	const float W = 540.f, RowH = 60.f, H = 100.f + Num * RowH, X = (ViewW - W) * 0.5f, Y = FMath::Max(14.f, (ViewH - H) * 0.35f);
	Window(TEXT("Erfolge und Titel"), EMMOIcon::Trophy, X, Y, W, H, TEXT("close_achievements"));
	Text(FString::Printf(TEXT("Erlegt %d     Quests %d     Duelle %d"), A->GetTotalKills(), A->GetQuestsCompleted(), A->GetDuelsWon()), X + 20.f, Y + 56.f, 10.f, Soft, 0.f, true);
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
		if (bHave) { Button(TEXT("Titel tragen"), X + W - 136.f, RowY + 12.f, 110.f, 28.f, FString::Printf(TEXT("title_%d"), i)); }
	}
}

// ---- Guild ------------------------------------------------------------------------------------

void AMMOHUD::DrawGuild(AMMOPlayerCharacter* Player)
{
	const UMMOGuildComponent* G = Player->GetGuild();
	if (!G) { return; }
	const float W = 480.f, H = 380.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.35f;
	auto RankName = [](EMMOGuildRank R) { return R == EMMOGuildRank::Leader ? TEXT("Anführer") : R == EMMOGuildRank::Officer ? TEXT("Offizier") : TEXT("Mitglied"); };
	Window(G->IsInGuild() ? G->GetGuildName() : FString(TEXT("Gilde")), EMMOIcon::Shield, X, Y, W, H, TEXT("close_guild"));
	if (!G->IsInGuild())
	{
		Icon(EMMOIcon::Shield, X + W * 0.5f - 50.f, Y + 90.f, 100.f, FLinearColor(0.5f, 0.55f, 0.7f));
		Text(TEXT("Du bist in keiner Gilde."), X + W * 0.5f, Y + 208.f, 12.f, Soft, 0.5f);
		Button(TEXT("Gilde gründen"), X + W * 0.5f - 100.f, Y + 244.f, 200.f, 36.f, TEXT("guild_create"), Green);
		return;
	}
	Heading(FString::Printf(TEXT("Mitglieder   (dein Rang: %s)"), RankName(G->GetRank())), X + 14.f, Y + 54.f, W - 28.f);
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
	auto Add = [&](const TCHAR* Label, const TCHAR* Name, const FLinearColor& Color) { Button(Label, BX, BY, 140.f, 32.f, Name, Color); BX += 148.f; };
	if (G->GetRank() != EMMOGuildRank::Member) { Add(TEXT("Einladen"), TEXT("guild_invite"), Green); }
	if (G->GetRank() == EMMOGuildRank::Leader) { Add(TEXT("Befördern"), TEXT("guild_promote"), FLinearColor(0.05f, 0.11f, 0.2f)); }
	Add(TEXT("Verlassen"), TEXT("guild_leave"), Red);
}

// ---- Trade ------------------------------------------------------------------------------------

void AMMOHUD::DrawTrade(AMMOPlayerCharacter* Player)
{
	const UMMOTradeComponent* T = Player->GetTrade();
	const UMMOInventoryComponent* Inv = Player->GetInventory();
	if (!T || !Inv || !T->IsTrading()) { return; }
	const UMMOTradeComponent* Other = T->GetPartner() ? T->GetPartner()->GetTrade() : nullptr;
	const float W = 640.f, H = 640.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.3f, Half = W * 0.5f - 22.f;
	Window(FString::Printf(TEXT("Handel mit %s"), *UnitLabel(T->GetPartner())), EMMOIcon::Trade, X, Y, W, H, TEXT("trade_cancel"));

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
			Text(TEXT("Bestätigt"), OX + Half, Y + 250.f, 10.f, FLinearColor(0.45f, 1.f, 0.5f), 1.f, true);
		}
	};
	Offer(X + 16.f, TEXT("Dein Angebot"), T, TEXT("trade_remove_"));
	Offer(X + W * 0.5f + 6.f, FString::Printf(TEXT("Angebot von %s"), *UnitLabel(T->GetPartner())), Other, TEXT("trade_other_"));
	IconButton(EMMOIcon::Minus, X + 130.f, Y + 246.f, 26.f, TEXT("trade_gold_minus"), FLinearColor(0.05f, 0.11f, 0.2f));
	IconButton(EMMOIcon::Plus, X + 160.f, Y + 246.f, 26.f, TEXT("trade_gold_plus"), FLinearColor(0.05f, 0.11f, 0.2f));

	Heading(TEXT("Deine Tasche   (anklicken zum Anbieten)"), X + 14.f, Y + 282.f, W - 28.f);
	BagGrid(*Inv, TEXT("trade_add_"), X + 22.f, Y + 314.f, W - 44.f, H - 314.f - 60.f);
	Button(TEXT("Bestätigen"), X + W - 340.f, Y + H - 46.f, 156.f, 32.f, TEXT("trade_confirm"), Green);
	Button(TEXT("Abbrechen"), X + W - 176.f, Y + H - 46.f, 156.f, 32.f, TEXT("trade_cancel"), Red);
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
	const float W = 2.f * BW + Gap + 36.f, H = 62.f + (Rows + 3) * (BH + Gap) + 22.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.38f;
	Window(TEXT("Menü"), EMMOIcon::Gear, X, Y, W, H, TEXT("menu_toggle"));
	float RowY = Y + 60.f;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Entries); ++i)
	{
		const float BX = X + 18.f + (i % 2) * (BW + Gap);
		const FString Name = FString::Printf(TEXT("cmd_%d"), int32(Entries[i].Key));
		Tile(ButtonMaterial, BX, RowY, BW, BH, FLinearColor(0.05f, 0.11f, 0.2f), IsHovered(Name) ? 1 : 0);
		Box(Name, BX, RowY, BW, BH);
		Icon(Entries[i].Value, BX + 10.f, RowY + 6.f, 28.f, FLinearColor(1.f, 0.74f, 0.36f));
		Text(FMMOControls::Info(Entries[i].Key).Label, BX + 48.f, RowY + 10.f, 11.f, FLinearColor(1.f, 0.94f, 0.82f), 0.f, true);
		Text(KeyOf(Entries[i].Key), BX + BW - 14.f, RowY + 12.f, 9.f, Soft, 1.f, true);
		if (i % 2) { RowY += BH + Gap; }
	}
	RowY += Gap;
	const float Wide = W - 36.f;
	Button(TEXT("Steuerung"), X + 18.f, RowY, Wide, BH, TEXT("menu_controls"), Green); RowY += BH + Gap;
	Button(TEXT("Weiterspielen"), X + 18.f, RowY, Wide, BH, TEXT("menu_toggle")); RowY += BH + Gap;
	Button(TEXT("Spiel verlassen"), X + 18.f, RowY, Wide, BH, TEXT("menu_quit"), Red);
}

void AMMOHUD::DrawControls()
{
	const AMMOPlayerController* PC = GetMMOController();
	const FMMOControls& Controls = FMMOControls::Get();
	if (!PC) { return; }
	constexpr int32 Num = int32(EMMOCommand::Count), Columns = 3, Rows = (Num + Columns - 1) / Columns;
	const float RowH = 38.f, ColW = 336.f, W = Columns * ColW + 24.f, H = 92.f + Rows * RowH + 150.f, X = (ViewW - W) * 0.5f, Y = FMath::Max(10.f, (ViewH - H) * 0.38f);
	const EMMOCommand Waiting = PC->GetWaitingCommand();
	Window(TEXT("Steuerung"), EMMOIcon::Gear, X, Y, W, H, TEXT("menu_back"));
	Text(Waiting != EMMOCommand::Count ? TEXT("Jetzt die neue Taste drücken  (Esc bricht ab)") : TEXT("Taste anklicken, um sie neu zu belegen"),
		X + 22.f, Y + 56.f, 10.5f, Waiting != EMMOCommand::Count ? FLinearColor(1.f, 0.8f, 0.3f) : Soft);
	for (int32 i = 0; i < Num; ++i)
	{
		const EMMOCommand Command = EMMOCommand(i);
		const float CX = X + 22.f + (i / Rows) * ColW, CY = Y + 84.f + (i % Rows) * RowH;
		Text(FMMOControls::Info(Command).Label, CX, CY + 6.f, 10.f);
		const bool bWaiting = Command == Waiting;
		Button(bWaiting ? FString(TEXT("…")) : KeyOf(Command), CX + 168.f, CY, 142.f, RowH - 7.f, FString::Printf(TEXT("bind_%d"), i),
			bWaiting ? FLinearColor(0.45f, 0.28f, 0.02f) : !Controls.GetKey(Command).IsValid() ? Red : FLinearColor(0.05f, 0.11f, 0.2f));
	}
	float RowY = Y + 92.f + Rows * RowH;
	Heading(TEXT("Maus"), X + 14.f, RowY, W - 28.f);
	RowY += 32.f;
	auto Check = [&](bool bOn, const TCHAR* Label, float CX, const TCHAR* Name)
	{
		IconButton(bOn ? EMMOIcon::Check : EMMOIcon::Count, CX, RowY, 28.f, Name, bOn ? Green : FLinearColor(0.05f, 0.11f, 0.2f));
		Text(Label, CX + 38.f, RowY + 5.f, 10.f);
	};
	Check(Controls.bInvertX, TEXT("links/rechts umkehren"), X + 22.f, TEXT("ctl_invertx"));
	Check(Controls.bInvertY, TEXT("oben/unten umkehren"), X + 250.f, TEXT("ctl_inverty"));
	Text(FString::Printf(TEXT("Tempo  %.1f"), Controls.Sensitivity), X + 480.f, RowY + 5.f, 10.f);
	IconButton(EMMOIcon::Minus, X + 570.f, RowY, 28.f, TEXT("ctl_slower"), FLinearColor(0.05f, 0.11f, 0.2f));
	IconButton(EMMOIcon::Plus, X + 604.f, RowY, 28.f, TEXT("ctl_faster"), FLinearColor(0.05f, 0.11f, 0.2f));
	Text(TEXT("Links halten: Kamera drehen     Rechts halten: Figur lenken     Beide: laufen"), X + W - 22.f, RowY + 6.f, 8.5f, Soft, 1.f);
	RowY += 44.f;
	Button(TEXT("Zurück"), X + 18.f, RowY, 220.f, 34.f, TEXT("menu_back"), Green);
	Button(TEXT("Alles zurücksetzen"), X + W - 238.f, RowY, 220.f, 34.f, TEXT("ctl_reset"), Red);
}
