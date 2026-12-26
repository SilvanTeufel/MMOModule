// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// The windows for professions and for the auction house.

#include "UI/MMOHUD.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/WeaponComponent.h"
#include "Economy/MMOAuctionComponent.h"
#include "Economy/MMOAuctionSubsystem.h"
#include "GameFramework/InputSettings.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Settings/MMOModuleSettings.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOIcons.h"

using namespace MMOHUDText;

namespace
{
	const FLinearColor Soft(0.68f, 0.7f, 0.76f), Warm(1.f, 0.92f, 0.75f), Good(0.45f, 0.9f, 0.45f), Bad(1.f, 0.3f, 0.2f);
	const FLinearColor Green(0.04f, 0.2f, 0.07f), Red(0.3f, 0.04f, 0.03f), Blue(0.05f, 0.11f, 0.2f), Picked(0.32f, 0.2f, 0.05f);

	EMMOIcon SymbolOf(EMMOProfession Profession)
	{
		switch (Profession)
		{
		case EMMOProfession::Alchemist:   return EMMOIcon::Potion;
		case EMMOProfession::Armorer:     return EMMOIcon::Plate;
		case EMMOProfession::Weaponsmith: return EMMOIcon::Sword;
		case EMMOProfession::Jeweler:     return EMMOIcon::Ring;
		default:                          return EMMOIcon::Hammer;
		}
	}

	int32 TierOf(const FMMORecipe& Recipe) { return Recipe.Skill >= 65 ? 2 : Recipe.Skill >= 30 ? 1 : 0; }

	/** The digits at the end of the name of a box. */
	int32 NumberOf(const FString& Name)
	{
		int32 At = INDEX_NONE;
		return Name.FindLastChar(TEXT('_'), At) ? FCString::Atoi(*Name.RightChop(At + 1)) : INDEX_NONE;
	}
}

void AMMOHUD::ToggleProfessions()
{
	const bool bOpen = !bProfessionsOpen;
	CloseWindows();
	bProfessionsOpen = bOpen;
	bForgetAsk = false;
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	const int32 Skill = Player ? Player->GetProfessions()->GetSkill() : 0;
	RecipeTier = Skill >= 65 ? 2 : Skill >= 30 ? 1 : 0;
	PickedRecipe = NAME_None;
}

void AMMOHUD::ToggleAuction()
{
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	const bool bOpen = !bAuctionOpen && Player && AMMOPortal::FindNear(*Player, EMMOPortalKind::Auction, 0.f);
	CloseWindows();
	bAuctionOpen = bOpen;
	AuctionRead = 0.0;
	AuctionIndex = 0;
	SellItem = NAME_None;
	BuyAsk.Invalidate();
}

TArray<FName> AMMOHUD::ShownRecipes(const UMMOProfessionComponent& Work) const
{
	return Work.GetRecipes(Work.GetProfession()).FilterByPredicate([&](const FName& Id) { return Work.GetProfession() == EMMOProfession::Alchemist || TierOf(*Work.FindRecipe(Id)) == RecipeTier; });
}

// ---- Professions --------------------------------------------------------------------------------

void AMMOHUD::DrawProfessions(AMMOPlayerCharacter* Player)
{
	const UMMOProfessionComponent& Work = *Player->GetProfessions();
	const UMMOInventoryComponent& Inv = *Player->GetInventory();
	const bool bMaster = AMMOPortal::FindNear(*Player, EMMOPortalKind::Trainer, 200.f) != nullptr;
	const float W = 840.f, H = 520.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.3f;
	const EMMOProfession Mine = Work.GetProfession();
	Window(MMOProfessions::Name(Mine).ToString(), SymbolOf(Mine), X, Y, W, H, TEXT("prof_close"));

	if (Mine == EMMOProfession::None)
	{
		Text(bMaster ? Say(NSLOCTEXT("MMOHUD", "ChooseProfession", "Choose one. Each is two trades in one, and nobody can have more than one."))
			: Say(NSLOCTEXT("MMOHUD", "NoProfessionYet", "The craft master in the town teaches one of these professions.")), X + W * 0.5f, Y + 62.f, 11.f, Soft, 0.5f);
		for (int32 i = 1; i < int32(EMMOProfession::Count); ++i)
		{
			const EMMOProfession Each = EMMOProfession(i);
			const float RY = Y + 92.f + (i - 1) * 102.f;
			Tile(PanelMaterial, X + 20.f, RY, W - 40.f, 92.f, FLinearColor::White, 1);
			Icon(SymbolOf(Each), X + 38.f, RY + 20.f, 52.f, FLinearColor(1.f, 0.72f, 0.3f));
			Text(MMOProfessions::Name(Each).ToString(), X + 110.f, RY + 18.f, 14.f, Warm, 0.f, true);
			Text(MMOProfessions::About(Each).ToString(), X + 110.f, RY + 48.f, 10.5f, Soft);
			if (bMaster) { Button(Say(NSLOCTEXT("MMOHUD", "Learn", "Learn")), X + W - 170.f, RY + 28.f, 130.f, 36.f, FString::Printf(TEXT("prof_learn_%d"), i), Green); }
		}
		return;
	}

	Bar(X + 20.f, Y + 56.f, W - 40.f, 22.f, Work.GetSkill() / float(UMMOProfessionComponent::MaxSkill), FLinearColor(0.85f, 0.5f, 0.1f),
		Say(NSLOCTEXT("MMOHUD", "SkillNOfN", "Skill {0} / {1}"), Work.GetSkill(), int32(UMMOProfessionComponent::MaxSkill)));

	// What can be made, on the left.
	float GY = Y + 92.f;
	if (Mine != EMMOProfession::Alchemist)
	{
		for (int32 i = 0; i < 3; ++i) { Button(Say(NSLOCTEXT("MMOHUD", "TierN", "Tier {0}"), i + 1), X + 20.f + i * 138.f, GY, 130.f, 30.f, FString::Printf(TEXT("prof_tier_%d"), i), i == RecipeTier ? Picked : Blue); }
		GY += 40.f;
	}
	const TArray<FName> Shown = ShownRecipes(Work);
	if (!Shown.Contains(PickedRecipe)) { PickedRecipe = Shown.Num() ? Shown[0] : NAME_None; }
	const int32 Columns = 6;
	const float Size = 62.f, Gap = 7.f;
	for (int32 i = 0; i < Shown.Num() && i < Columns * 5; ++i)
	{
		const FMMORecipe& Recipe = *Work.FindRecipe(Shown[i]);
		const float SX = X + 20.f + (i % Columns) * (Size + Gap), SY = GY + (i / Columns) * (Size + Gap);
		const FString Name = FString::Printf(TEXT("prof_pick_%d"), i);
		const bool bCan = Work.GetSkill() >= Recipe.Skill;
		if (Shown[i] == PickedRecipe) { Tile(PanelMaterial, SX - 4.f, SY - 4.f, Size + 8.f, Size + 8.f, FLinearColor(2.f, 1.4f, 0.5f), 1); }
		if (const FMMOItemDef Item = Inv.GetItemDef(Recipe.Result); Item.IsValid()) { ItemSlot(Name, SX, SY, Size, &Item, EMMOIcon::Count, bCan); }
		else
		{
			Tile(SlotMaterial, SX, SY, Size, Size, FLinearColor(0.85f, 0.85f, 0.85f), (IsHovered(Name) ? 1 : 0) + 2 + (bCan ? 0 : 4));
			Box(Name, SX, SY, Size, Size);
			Icon(EMMOIcon::Potion, SX + 8.f, SY + 8.f, Size - 16.f, Recipe.HealPotions > 0 ? FLinearColor(0.95f, 0.12f, 0.1f) : FLinearColor(0.15f, 0.35f, 1.f));
		}
		if (const int32 Times = bCan ? Work.CanMake(Recipe) : 0; Times > 0) { Text(FString::FromInt(Times), SX + Size - 6.f, SY + Size - 19.f, 10.f, Good, 1.f, true); }
	}

	// What it takes, on the right.
	const float RX = X + 456.f, RW = W - 476.f;
	Tile(PanelMaterial, RX, Y + 92.f, RW, H - 160.f, FLinearColor::White, 1);
	if (const FMMORecipe* Recipe = Work.FindRecipe(PickedRecipe))
	{
		const FMMOItemDef Item = Inv.GetItemDef(Recipe->Result);
		FString Title = Item.IsValid() ? Item.DisplayName.ToString() : Recipe->HealPotions > 0 ? Say(NSLOCTEXT("MMOHUD", "HealthPotion", "Health Potion")) : Say(NSLOCTEXT("MMOHUD", "ManaPotion", "Mana Potion"));
		if (const int32 Num = Item.IsValid() ? Recipe->Count : Recipe->HealPotions + Recipe->ManaPotions; Num > 1) { Title = FString::Printf(TEXT("%d x %s"), Num, *Title); }
		Text(Fit(Title, 13.f, RW - 28.f, true), RX + 14.f, Y + 104.f, 13.f, Item.IsValid() ? MMOGetRarityColor(Item.Rarity) : Warm, 0.f, true);
		Text(Say(NSLOCTEXT("MMOHUD", "RequiresSkillNTakesNS", "Skill {0}  ·  {1} s"), Recipe->Skill, FString::Printf(TEXT("%.0f"), Recipe->Seconds)), RX + 14.f, Y + 130.f, 9.5f, Work.GetSkill() >= Recipe->Skill ? Soft : Bad);
		float MY = Y + 154.f;
		for (int32 i = 0; i < Recipe->Materials.Num(); ++i, MY += 46.f)
		{
			const FMMOSupply& Needs = Recipe->Materials[i];
			const FMMOItemDef Stuff = Inv.GetItemDef(Needs.ItemId);
			const int32 Have = Work.GetMaterialCount(Needs.ItemId);
			ItemSlot(FString::Printf(TEXT("prof_need_%d"), i), RX + 14.f, MY, 40.f, &Stuff, EMMOIcon::Count);
			Text(Fit(Stuff.DisplayName.ToString(), 10.5f, RW - 150.f), RX + 64.f, MY + 10.f, 10.5f, Warm);
			Text(FString::Printf(TEXT("%d / %d"), Have, Needs.Count), RX + RW - 16.f, MY + 10.f, 11.f, Have >= Needs.Count ? Good : Bad, 1.f, true);
		}
		const float BY = Y + H - 112.f;
		if (MMOProfessions::IsMaking(Work.GetWork().Kind))
		{
			Bar(RX + 14.f, BY, RW - 134.f, 32.f, Work.GetProgress(), CastBarColor, Work.GetTimesLeft() > 1 ? Say(NSLOCTEXT("MMOHUD", "NLeft", "{0} left"), Work.GetTimesLeft()) : FString());
			Button(Say(NSLOCTEXT("MMOHUD", "Stop", "Stop")), RX + RW - 110.f, BY, 96.f, 32.f, TEXT("prof_stop"), Red);
		}
		else if (Work.GetSkill() >= Recipe->Skill && Work.CanMake(*Recipe) > 0)
		{
			const float BW = (RW - 44.f) / 3.f;
			Button(Say(NSLOCTEXT("MMOHUD", "Make", "Make")), RX + 14.f, BY, BW, 32.f, TEXT("prof_make_1"), Green);
			Button(TEXT("x 5"), RX + 22.f + BW, BY, BW, 32.f, TEXT("prof_make_5"), Green);
			Button(Say(NSLOCTEXT("MMOHUD", "AllOfIt", "All")), RX + 30.f + 2.f * BW, BY, BW, 32.f, TEXT("prof_make_20"), Green);
		}
	}
	Text(Mine == EMMOProfession::Alchemist ? Say(NSLOCTEXT("MMOHUD", "HerbHint", "Herbs grow in the meadows. Vials are sold by merchants.")) : Say(NSLOCTEXT("MMOHUD", "OreHint", "Any tree can be felled, ore lies among the rocks. Coal, thread and flux are sold by the smith.")), X + 20.f, Y + H - 40.f, 9.5f, Soft);
	if (bMaster) { Button(bForgetAsk ? Say(NSLOCTEXT("MMOHUD", "ReallyForget", "Really? The skill is lost")) : Say(NSLOCTEXT("MMOHUD", "GiveUpProfession", "Give up profession")), X + W - 240.f, Y + H - 50.f, 220.f, 32.f, TEXT("prof_forget"), Red); }
}

void AMMOHUD::OnProfessionsClick(AMMOPlayerCharacter* Player, const FString& Name)
{
	UMMOProfessionComponent& Work = *Player->GetProfessions();
	const int32 Number = NumberOf(Name);
	if (Name != TEXT("prof_forget")) { bForgetAsk = false; }
	if (Name == TEXT("prof_close")) { bProfessionsOpen = false; }
	else if (Name == TEXT("prof_stop")) { Work.Server_Stop(); }
	else if (Name == TEXT("prof_forget")) { if (bForgetAsk) { Work.Server_Forget(); } bForgetAsk = !bForgetAsk; }
	else if (Name.StartsWith(TEXT("prof_learn_"))) { Work.Server_Learn(EMMOProfession(FMath::Clamp(Number, 0, int32(EMMOProfession::Count) - 1))); RecipeTier = 0; }
	else if (Name.StartsWith(TEXT("prof_tier_"))) { RecipeTier = FMath::Clamp(Number, 0, 2); }
	else if (Name.StartsWith(TEXT("prof_pick_"))) { const TArray<FName> Shown = ShownRecipes(Work); if (Shown.IsValidIndex(Number)) { PickedRecipe = Shown[Number]; } }
	else if (Name.StartsWith(TEXT("prof_make_"))) { Work.Server_Craft(PickedRecipe, Number); }
}

// ---- Auction house ------------------------------------------------------------------------------

void AMMOHUD::DrawAuction(AMMOPlayerCharacter* Player)
{
	UMMOAuctionComponent& House = *Player->GetAuction();
	const UMMOInventoryComponent& Inv = *Player->GetInventory();
	const UWeaponComponent* Wallet = Player->GetWeaponComponent();
	if (!Wallet || !AMMOPortal::FindNear(*Player, EMMOPortalKind::Auction, 200.f)) { bAuctionOpen = false; return; }
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now - AuctionRead > 2.0) { AuctionRead = Now; House.Server_Read(AuctionPage, AuctionIndex); }

	const float W = 1120.f, H = 600.f, X = (ViewW - W) * 0.5f, Y = (ViewH - H) * 0.3f, Left = 150.f, RightW = 350.f;
	Window(Say(NSLOCTEXT("MMOHUD", "AuctionHouse", "Auction house")), EMMOIcon::Trade, X, Y, W, H, TEXT("auc_close"));
	Money(Wallet->GetGold(), X + W - 54.f, Y + 18.f, 12.f, 1.f);

	const FString Pages[] = { Say(NSLOCTEXT("MMOHUD", "AucAll", "Everything")), Say(NSLOCTEXT("MMOHUD", "AucWeapons", "Weapons")), Say(NSLOCTEXT("MMOHUD", "AucArmor", "Armor")), Say(NSLOCTEXT("MMOHUD", "AucJewelry", "Jewelry")),
		Say(NSLOCTEXT("MMOHUD", "AucMaterials", "Materials")), Say(NSLOCTEXT("MMOHUD", "AucSupplies", "Supplies")), Say(NSLOCTEXT("MMOHUD", "AucMine", "My offers")) };
	for (int32 i = 0; i < int32(EMMOAuctionPage::Count); ++i) { Button(Pages[i], X + 16.f, Y + 58.f + i * 40.f, Left, 34.f, FString::Printf(TEXT("auc_page_%d"), i), i == int32(AuctionPage) ? Picked : Blue); }

	// What is owed to the player.
	if (const int32 Letters = House.GetMail().Num(); Letters > 0)
	{
		int32 Gold = 0, Things = 0;
		for (const FMMOAuctionMail& Letter : House.GetMail()) { Gold += Letter.Gold; Things += Letter.Reason != EMMOMailReason::Sold; }
		const float MY = Y + H - 150.f;
		Tile(PanelMaterial, X + 16.f, MY, Left, 134.f, FLinearColor(1.f, 0.85f, 0.55f), 1);
		Text(Say(NSLOCTEXT("MMOHUD", "ForYou", "For you")), X + 16.f + Left * 0.5f, MY + 10.f, 11.f, Warm, 0.5f, true);
		if (Gold > 0) { Money(Gold, X + 16.f + Left * 0.5f, MY + 34.f, 11.f, 0.5f); }
		if (Things > 0) { Text(Say(NSLOCTEXT("MMOHUD", "NThings", "{0} items"), Things), X + 16.f + Left * 0.5f, MY + 58.f, 10.f, Soft, 0.5f); }
		Button(Say(NSLOCTEXT("MMOHUD", "Collect", "Collect")), X + 26.f, MY + 88.f, Left - 20.f, 32.f, TEXT("auc_collect"), Green);
	}

	// The offers.
	const float LX = X + Left + 28.f, LW = W - Left - RightW - 56.f, RowH = 58.f;
	float RY = Y + 58.f;
	const TArray<FMMOAuctionView>& Offers = House.GetOffers();
	for (int32 i = 0; i < Offers.Num(); ++i, RY += RowH)
	{
		const FMMOAuctionView& Offer = Offers[i];
		const FMMOItemDef Item = Inv.GetItemDef(Offer.ItemId);
		Tile(PanelMaterial, LX, RY, LW, RowH - 5.f, Offer.bMine ? FLinearColor(1.f, 0.85f, 0.55f) : FLinearColor::White, 1);
		ItemSlot(FString::Printf(TEXT("auc_offer_%d"), i), LX + 7.f, RY + 5.f, 43.f, &Item, EMMOIcon::Count, Suits(Item));
		Text(Fit(Offer.Count > 1 ? FString::Printf(TEXT("%d x %s"), Offer.Count, *Item.DisplayName.ToString()) : Item.DisplayName.ToString(), 10.5f, LW - 280.f, true), LX + 60.f, RY + 8.f, 10.5f, MMOGetRarityColor(Item.Rarity), 0.f, true);
		Text(Fit(Say(NSLOCTEXT("MMOHUD", "FromNEndsInNH", "{0}  ·  {1} h"), *Offer.Seller, int32(Offer.Hours)), 9.f, LW - 280.f), LX + 60.f, RY + 29.f, 9.f, Soft);
		Money(Offer.Price, LX + LW - 122.f, RY + 9.f, 11.5f, 1.f, Offer.bMine || Wallet->GetGold() >= Offer.Price);
		if (Offer.Count > 1) { Text(Say(NSLOCTEXT("MMOHUD", "NEach", "{0} each"), FString::Printf(TEXT("%.1f"), Offer.Price / float(Offer.Count))), LX + LW - 122.f, RY + 31.f, 8.5f, Soft, 1.f); }
		if (Offer.bMine) { Button(Say(NSLOCTEXT("MMOHUD", "TakeBack", "Take back")), LX + LW - 110.f, RY + 11.f, 100.f, 31.f, FString::Printf(TEXT("auc_back_%d"), i), Red); }
		else { Button(BuyAsk == Offer.Id ? Say(NSLOCTEXT("MMOHUD", "Really", "Really?")) : Say(NSLOCTEXT("MMOHUD", "Buy", "Buy")), LX + LW - 110.f, RY + 11.f, 100.f, 31.f, FString::Printf(TEXT("auc_buy_%d"), i), BuyAsk == Offer.Id ? Picked : Green); }
	}
	if (Offers.IsEmpty()) { Text(Say(NSLOCTEXT("MMOHUD", "NothingForSale", "Nothing is offered here at the moment.")), LX + LW * 0.5f, Y + 190.f, 11.f, Soft, 0.5f); }
	if (House.GetPages() > 1)
	{
		const float PY = Y + H - 50.f;
		Button(TEXT("<"), LX + LW * 0.5f - 90.f, PY, 40.f, 32.f, TEXT("auc_prev"));
		Text(FString::Printf(TEXT("%d / %d"), AuctionIndex + 1, House.GetPages()), LX + LW * 0.5f, PY + 7.f, 11.f, Warm, 0.5f, true);
		Button(TEXT(">"), LX + LW * 0.5f + 50.f, PY, 40.f, 32.f, TEXT("auc_next"));
	}

	// Selling.
	const float SX = X + W - RightW - 14.f;
	Heading(Say(NSLOCTEXT("MMOHUD", "SellYours", "Sell   (choose below)")), SX, Y + 58.f, RightW);
	const FMMOItemDef Mine = Inv.GetItemDef(SellItem);
	const int32 Have = HaveToSell(*Player);
	if (!Mine.IsValid() || Have < 1) { SellItem = NAME_None; }
	else
	{
		SellCount = FMath::Clamp(SellCount, 1, Have);
		ItemSlot(TEXT("auc_mine"), SX + 4.f, Y + 92.f, 52.f, &Mine, EMMOIcon::Count);
		Text(Fit(Mine.DisplayName.ToString(), 11.f, RightW - 76.f, true), SX + 66.f, Y + 94.f, 11.f, MMOGetRarityColor(Mine.Rarity), 0.f, true);
		Text(Say(NSLOCTEXT("MMOHUD", "FeeNPercent", "The house keeps {0}% of the price"), FMath::RoundToInt(UMMOModuleSettings::Get()->AuctionFee * 100.f)), SX + 66.f, Y + 118.f, 9.f, Soft);
		auto Row = [&](const FString& Label, const FString& Value, float RowY, const TCHAR* What, bool bField)
		{
			Text(Label, SX + 6.f, RowY + 7.f, 10.5f, Soft);
			Button(TEXT("-"), SX + 96.f, RowY, 32.f, 30.f, FString::Printf(TEXT("auc_%s_less"), What));
			const FString Field = FString::Printf(TEXT("auc_%s_field"), What);
			Tile(PanelMaterial, SX + 132.f, RowY, 128.f, 30.f, bField && Typing == ETyping::Price ? FLinearColor(1.6f, 1.2f, 0.6f) : FLinearColor::White, 1);
			if (bField) { Box(Field, SX + 132.f, RowY, 128.f, 30.f); }
			Text(Value, SX + 196.f, RowY + 6.f, 11.5f, Warm, 0.5f, true);
			Button(TEXT("+"), SX + 264.f, RowY, 32.f, 30.f, FString::Printf(TEXT("auc_%s_more"), What));
		};
		if (SellFrom != EMMOAuctionSource::Bag) { Row(Say(NSLOCTEXT("MMOHUD", "Amount", "Amount")), FString::Printf(TEXT("%d / %d"), SellCount, Have), Y + 154.f, TEXT("count"), false); }
		const bool bBlink = Typing == ETyping::Price && FMath::Fmod(Now, 1.0) < 0.5;
		Row(Say(NSLOCTEXT("MMOHUD", "Price", "Price")), FString::FromInt(SellPrice) + (bBlink ? TEXT("|") : TEXT("")), Y + 190.f, TEXT("price"), true);
		Button(Say(NSLOCTEXT("MMOHUD", "OfferForSale", "Offer for sale")), SX + 96.f, Y + 228.f, 200.f, 34.f, TEXT("auc_sell"), Green);
	}
	BagGrid(Inv, TEXT("auc_bag_"), SX, Y + 276.f, RightW, H - 292.f, TEXT("auc_mat_"), TEXT("auc_sup_"));
}

int32 AMMOHUD::HaveToSell(const AMMOPlayerCharacter& Player) const
{
	if (SellItem.IsNone()) { return 0; }
	if (SellFrom == EMMOAuctionSource::Material) { return Player.GetProfessions()->GetMaterialCount(SellItem); }
	if (SellFrom == EMMOAuctionSource::Supply) { return Player.GetSupplies()->GetCount(SellItem); }
	const TArray<FName> Bag = Player.GetInventory()->GetBagItemIds();
	return Bag.IsValidIndex(SellIndex) && Bag[SellIndex] == SellItem ? 1 : 0;
}

void AMMOHUD::OnAuctionClick(AMMOPlayerCharacter* Player, const FString& Name)
{
	UMMOAuctionComponent& House = *Player->GetAuction();
	const int32 Number = NumberOf(Name);
	const TArray<FMMOAuctionView>& Offers = House.GetOffers();
	const FGuid Asked = BuyAsk;
	BuyAsk.Invalidate();
	if (Name != TEXT("auc_price_field")) { Typing = ETyping::Nothing; }

	auto Read = [&]() { AuctionRead = GetWorld()->GetRealTimeSeconds(); House.Server_Read(AuctionPage, AuctionIndex); };
	auto Pick = [&](EMMOAuctionSource From, FName Item)
	{
		SellFrom = From;
		SellIndex = Number;
		SellItem = Item;
		SellCount = 1;
		SellPrice = FMath::Clamp(Player->GetInventory()->GetItemDef(Item).Price, 1, UMMOAuctionSubsystem::MaxPrice);
	};
	// Round steps that grow with the price.
	const int32 Step = SellPrice >= 10000 ? 1000 : SellPrice >= 1000 ? 100 : SellPrice >= 100 ? 10 : 1;

	if (Name == TEXT("auc_close")) { bAuctionOpen = false; }
	else if (Name.StartsWith(TEXT("auc_page_"))) { AuctionPage = EMMOAuctionPage(FMath::Clamp(Number, 0, int32(EMMOAuctionPage::Count) - 1)); AuctionIndex = 0; Read(); }
	else if (Name == TEXT("auc_prev")) { AuctionIndex = FMath::Max(0, AuctionIndex - 1); Read(); }
	else if (Name == TEXT("auc_next")) { AuctionIndex = FMath::Min(House.GetPages() - 1, AuctionIndex + 1); Read(); }
	else if (Name == TEXT("auc_collect")) { House.Server_Collect(); }
	else if (Name.StartsWith(TEXT("auc_buy_")) && Offers.IsValidIndex(Number))
	{
		if (Asked == Offers[Number].Id) { House.Server_Buy(Asked, Offers[Number].Price); }
		else { BuyAsk = Offers[Number].Id; }
	}
	else if (Name.StartsWith(TEXT("auc_back_")) && Offers.IsValidIndex(Number)) { House.Server_Withdraw(Offers[Number].Id); }
	else if (Name.StartsWith(TEXT("auc_bag_"))) { const TArray<FName> Bag = Player->GetInventory()->GetBagItemIds(); if (Bag.IsValidIndex(Number)) { Pick(EMMOAuctionSource::Bag, Bag[Number]); } }
	else if (Name.StartsWith(TEXT("auc_mat_"))) { const TArray<FMMOSupply>& All = Player->GetProfessions()->GetMaterials(); if (All.IsValidIndex(Number)) { Pick(EMMOAuctionSource::Material, All[Number].ItemId); } }
	else if (Name.StartsWith(TEXT("auc_sup_"))) { const TArray<FMMOSupply>& All = Player->GetSupplies()->GetSupplies(); if (All.IsValidIndex(Number)) { Pick(EMMOAuctionSource::Supply, All[Number].ItemId); } }
	else if (Name == TEXT("auc_count_less") || Name == TEXT("auc_count_more"))
	{
		const int32 Before = SellCount;
		SellCount = FMath::Clamp(SellCount + (Name.EndsWith(TEXT("more")) ? 1 : -1), 1, FMath::Max(1, HaveToSell(*Player)));
		SellPrice = FMath::Clamp(FMath::RoundToInt(float(SellPrice) / Before * SellCount), 1, UMMOAuctionSubsystem::MaxPrice);
	}
	else if (Name == TEXT("auc_price_less")) { SellPrice = FMath::Max(1, SellPrice - Step); }
	else if (Name == TEXT("auc_price_more")) { SellPrice = FMath::Min(UMMOAuctionSubsystem::MaxPrice, SellPrice + Step); }
	else if (Name == TEXT("auc_price_field")) { Typing = Typing == ETyping::Price ? ETyping::Nothing : ETyping::Price; bPriceFresh = true; }
	else if (Name == TEXT("auc_sell") && HaveToSell(*Player) >= SellCount)
	{
		House.Server_Sell(SellFrom, SellIndex, SellItem, SellCount, SellPrice);
		if (SellFrom == EMMOAuctionSource::Bag) { SellItem = NAME_None; }
	}
}

void AMMOHUD::OnPriceTyped(const FKey& Key)
{
	if (Key == EKeys::Enter) { Typing = ETyping::Nothing; return; }
	if (Key == EKeys::BackSpace) { SellPrice /= 10; bPriceFresh = false; return; }
	static const FKey Digits[] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	static const FKey Pad[] = { EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine };
	for (int32 i = 0; i < 10; ++i)
	{
		if (Key != Digits[i] && Key != Pad[i]) { continue; }
		SellPrice = FMath::Min(UMMOAuctionSubsystem::MaxPrice, (bPriceFresh ? 0 : SellPrice) * 10 + i);
		bPriceFresh = false;
		return;
	}
}

// ---- Everywhere ---------------------------------------------------------------------------------

FName AMMOHUD::EconomyItem(const FString& Name, const AMMOPlayerCharacter& Player) const
{
	const int32 Number = NumberOf(Name);
	const UMMOProfessionComponent& Work = *Player.GetProfessions();
	auto Of = [Number](const TArray<FMMOSupply>& All) { return All.IsValidIndex(Number) ? All[Number].ItemId : NAME_None; };
	if (Name.StartsWith(TEXT("mat_")) || Name.StartsWith(TEXT("matsell_")) || Name.StartsWith(TEXT("auc_mat_"))) { return Of(Work.GetMaterials()); }
	if (Name.StartsWith(TEXT("auc_sup_"))) { return Of(Player.GetSupplies()->GetSupplies()); }
	if (Name.StartsWith(TEXT("auc_bag_"))) { const TArray<FName> Bag = Player.GetInventory()->GetBagItemIds(); return Bag.IsValidIndex(Number) ? Bag[Number] : NAME_None; }
	if (Name == TEXT("auc_mine")) { return SellItem; }
	if (Name.StartsWith(TEXT("auc_offer_"))) { const TArray<FMMOAuctionView>& Offers = Player.GetAuction()->GetOffers(); return Offers.IsValidIndex(Number) ? Offers[Number].ItemId : NAME_None; }
	if (Name.StartsWith(TEXT("prof_pick_")))
	{
		const TArray<FName> Shown = ShownRecipes(Work);
		const FMMORecipe* Recipe = Shown.IsValidIndex(Number) ? Work.FindRecipe(Shown[Number]) : nullptr;
		return Recipe ? Recipe->Result : NAME_None;
	}
	if (Name.StartsWith(TEXT("prof_need_"))) { const FMMORecipe* Recipe = Work.FindRecipe(PickedRecipe); return Recipe ? Of(Recipe->Materials) : NAME_None; }
	return NAME_None;
}

void AMMOHUD::DrawGains(AMMOPlayerCharacter* Player)
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	float Y = ViewH - 250.f;
	const TArray<UMMOProfessionComponent::FGain>& Gains = Player->GetProfessions()->GetGains();
	for (int32 i = Gains.Num() - 1; i >= 0; --i)
	{
		const float Age = float(Now - Gains[i].Time);
		const FMMOItemDef Item = Player->GetInventory()->GetItemDef(Gains[i].ItemId);
		if (Age > 4.f || !Item.IsValid()) { continue; }
		const FString Line = FString::Printf(TEXT("+%d  %s"), Gains[i].Count, *Item.DisplayName.ToString());
		FLinearColor Color = MMOGetRarityColor(Item.Rarity);
		Color.A = FMath::Clamp((4.f - Age) * 1.5f, 0.f, 1.f);
		const float X = ViewW * 0.5f + 210.f;
		if (Color.A > 0.5f) { ItemIcon(Item, X, Y, 28.f); }
		Text(Line, X + 36.f, Y + 5.f, 11.5f, Color, 0.f, true);
		Y -= 34.f;
	}
}
