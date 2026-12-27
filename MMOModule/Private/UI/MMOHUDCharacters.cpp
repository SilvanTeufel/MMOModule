// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOHUD.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOClassTypes.h"
#include "GameFramework/InputSettings.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOIcons.h"

using namespace MMOHUDText;

void AMMOHUD::OnTyped(const FKey& Key, bool bShift)
{
	if (Typing == ETyping::Price) { OnPriceTyped(Key); return; }
	if (Key == EKeys::BackSpace) { Typed.LeftChopInline(1); return; }
	if (Key == EKeys::Enter) { OnCharactersClick(GetOwningMMOCharacter(), TEXT("chars_done")); return; }
	// What is printed on the key, whatever the layout of the keyboard is.
	const uint32* Unused = nullptr;
	const uint32* Code = nullptr;
	FInputKeyManager::Get().GetCodesFromKey(Key, Unused, Code);
	TCHAR C = Code ? TCHAR(*Code) : Unused && *Unused < 128 ? TCHAR(*Unused) : Key == EKeys::SpaceBar ? TEXT(' ') : TEXT('\0');
	if (Typed.Len() >= 16 || !(FChar::IsAlpha(C) || C == TEXT(' ') || C == TEXT('-') || C == TEXT('\''))) { return; }
	const bool bFirst = Typed.IsEmpty() || !FChar::IsAlpha(Typed[Typed.Len() - 1]);
	Typed.AppendChar(bShift || bFirst ? FChar::ToUpper(C) : FChar::ToLower(C));
}

void AMMOHUD::OnCharactersClick(AMMOPlayerCharacter* Player, const FString& Name)
{
	UMMOPersistenceComponent* Saves = Player ? Player->GetPersistence() : nullptr;
	if (Name == TEXT("chars_toggle") || Name == TEXT("chars_close")) // two boxes of one name are not allowed
	 { ToggleCharacters(); return; }
	if (!Saves || !bCharactersOpen) { return; }
	FString What, Id;
	FGuid Whom;
	if (Name.RightChop(6).Split(TEXT("_"), &What, &Id)) { FGuid::Parse(Id, Whom); }
	else { What = Name.RightChop(6); }
	if (What == TEXT("race")) { PickedRace = FCString::Atoi(*Id); return; }
	if (What == TEXT("class")) { PickedClass = FCString::Atoi(*Id); return; }
	if (What != TEXT("delete")) { DeleteAsk.Invalidate(); }

	if (What == TEXT("play")) { Saves->Server_PlayCharacter(Whom); }
	else if (What == TEXT("delete") && DeleteAsk != Whom) { DeleteAsk = Whom; }
	else if (What == TEXT("delete")) { DeleteAsk.Invalidate(); Saves->Server_DeleteCharacter(Whom); }
	else if (What == TEXT("new")) { Typing = ETyping::NewName; Typed.Empty(); PickedClass = 0; PickedRace = INDEX_NONE; }
	else if (What == TEXT("rename"))
	{
		const FMMOCharacterEntry* Mine = Saves->GetRoster().Find(Saves->GetCharacterId());
		Typing = ETyping::Rename;
		Typed = Mine ? FMMORoster::CleanName(Mine->Name) : FString();
	}
	else if (What == TEXT("suggest")) { Typed = FMMORoster::SuggestName(); }
	else if (What == TEXT("cancel")) { Typing = ETyping::Nothing; }
	else if (What == TEXT("done") && Typing != ETyping::Nothing)
	{
		if (FMMORoster::CleanName(Typed).IsEmpty()) { ShowNotice(NSLOCTEXT("MMO", "RosterName", "A name has 3 to 16 letters.")); return; }
		if (Typing == ETyping::NewName) { 
			const UMMOClassData* Class = Player->GetClasses() ? Player->GetClasses()->GetClassData(PickedClass) : nullptr;
			Saves->Server_NewCharacter(Typed, Class ? Class->Id : FName(), Player->GetClasses() && Player->GetClasses()->ClassSet && Player->GetClasses()->ClassSet->Races.IsValidIndex(PickedRace) ? Player->GetClasses()->ClassSet->Races[PickedRace].Id : FName());
	 }
		else { Saves->Server_RenameCharacter(Typed); }
		Typing = ETyping::Nothing;
	}
}

void AMMOHUD::DrawClassChoice(const UMMOClassComponent& Classes, float X, float Y, float W, float H)
{
	const FLinearColor Soft(0.62f, 0.66f, 0.72f), Gold(1.f, 0.92f, 0.75f);
	const int32 Num = FMath::Max(1, Classes.NumClasses());
	const float RowH = FMath::Min(62.f, H / Num), ListW = 176.f;
	for (int32 i = 0; i < Classes.NumClasses(); ++i)
	{
		const UMMOClassData* Data = Classes.GetClassData(i);
		if (!Data) { continue; }
		const FString Name = FString::Printf(TEXT("chars_class_%d"), i);
		const float RY = Y + i * RowH;
		const bool bPicked = i == PickedClass;
		Tile(ButtonMaterial, X, RY, ListW, RowH - 6.f, bPicked ? Data->Color * 0.5f : FLinearColor(0.13f, 0.13f, 0.17f), IsHovered(Name) ? 1 : 0);
		Box(Name, X, RY, ListW, RowH - 6.f, 1);
		Tile(SlotMaterial, X + 7.f, RY + (RowH - 48.f) * 0.5f, 42.f, 42.f, Data->Color * (bPicked ? 1.f : 0.6f), 2);
		Icon(EMMOIcon(Data->Symbol), X + 12.f, RY + (RowH - 48.f) * 0.5f + 5.f, 32.f, Data->Color);
		Text(Fit(Data->DisplayName.ToString(), 10.5f, ListW - 62.f, true), X + 57.f, RY + (RowH - 24.f) * 0.5f, 10.5f, bPicked ? FLinearColor::White : Gold, 0.f, true);
	}

	const UMMOClassData* Data = Classes.GetClassData(PickedClass);
	if (!Data) { return; }
	const float PX = X + ListW + 10.f, PW = W - ListW - 10.f;
	Tile(PanelMaterial, PX, Y, PW, H - 6.f, FMath::Lerp(FLinearColor(1.f, 1.f, 1.f, 0.9f), Data->Color, 0.2f), 1);
	Icon(EMMOIcon(Data->Symbol), PX + 16.f, Y + 14.f, 48.f, Data->Color);
	Text(Data->DisplayName.ToString(), PX + 76.f, Y + 14.f, 17.f, Data->Color, 0.f, true);
	Text(Fit(Data->Description.ToString(), 9.5f, PW - 92.f), PX + 76.f, Y + 44.f, 9.5f, Soft);
	const float SpellW = (PW - 32.f) / FMath::Max(1, Data->Spells.Num());
	for (int32 i = 0; i < Data->Spells.Num(); ++i)
	{
		const float SX = PX + 16.f + i * SpellW, Side = FMath::Min(46.f, SpellW - 8.f);
		Tile(SlotMaterial, SX + (SpellW - Side) * 0.5f, Y + 80.f, Side, Side, Data->Color * 0.7f, 2);
		AbilityIcon(Data->Spells[i].Icon, Data->Spells[i].Symbol, SX + (SpellW - Side) * 0.5f + 6.f, Y + 86.f, Side - 12.f, Data->Spells[i].Color);
		Text(Fit(Data->Spells[i].DisplayName.ToString(), 7.5f, SpellW - 4.f), SX + SpellW * 0.5f, Y + 130.f, 7.5f, FLinearColor(0.9f, 0.88f, 0.82f), 0.5f);
	}
	float BY = Y + 164.f;
	Text(Say(NSLOCTEXT("MMOHUD", "Subclasses", "Subclasses")), PX + 18.f, BY, 11.f, Gold, 0.f, true);
	Text(Say(NSLOCTEXT("MMOHUD", "CanBeChangedAtAnyTimeInTheGame", "can be changed at any time in the game")), PX + PW - 16.f, BY + 2.f, 8.5f, Soft, 1.f);
	BY += 26.f;
	for (const FMMOClassBranch& Branch : Data->Branches)
	{
		Tile(PanelMaterial, PX + 12.f, BY, PW - 24.f, 54.f, FMath::Lerp(FLinearColor(1.f, 1.f, 1.f, 0.8f), Branch.Color, 0.3f), 1);
		Icon(EMMOIcon(Branch.Symbol), PX + 22.f, BY + 9.f, 36.f, Branch.Color);
		Text(Branch.DisplayName.ToString(), PX + 70.f, BY + 7.f, 11.5f, Branch.Color, 0.f, true);
		Text(Fit(Branch.Description.ToString(), 9.f, PW - 100.f), PX + 70.f, BY + 30.f, 9.f, Soft);
		BY += 60.f;
	}
}

void AMMOHUD::DrawRaceChoice(const UMMOClassComponent& Classes, float X, float Y, float W, float H)
{
	const TArray<FMMORace>& Races = Classes.ClassSet->Races;
	if (Races.IsEmpty()) { return; }
	// Whoever does not care is a human, or whatever is as tall.
	if (!Races.IsValidIndex(PickedRace)) { PickedRace = FMath::Max(0, Races.IndexOfByPredicate([](const FMMORace& One) { return FMath::IsNearlyEqual(One.Scale, 1.f); })); }
	const FLinearColor Soft(0.62f, 0.66f, 0.72f), Good(0.45f, 0.9f, 0.45f), Bad(1.f, 0.5f, 0.4f);
	const float RowH = H / Races.Num();
	float Tallest = 1.f;
	for (const FMMORace& One : Races) { Tallest = FMath::Max(Tallest, One.Scale); }
	for (int32 i = 0; i < Races.Num(); ++i)
	{
		const FMMORace& One = Races[i];
		const FString Name = FString::Printf(TEXT("chars_race_%d"), i);
		const float RY = Y + i * RowH, TX = X + 78.f, TW = W - 88.f;
		const bool bPicked = i == PickedRace;
		// Dark, for the small coloured numbers; the frame shows the choice.
		const FLinearColor Frame = bPicked ? One.Color * 1.6f : FMath::Lerp(FLinearColor(1.f, 1.f, 1.f, 0.8f), One.Color, 0.3f) * (IsHovered(Name) ? 1.2f : 0.7f);
		Tile(PanelMaterial, X, RY, W, RowH - 6.f, FLinearColor(Frame.R, Frame.G, Frame.B, 0.95f), 1);
		if (bPicked)
		{
			Tile(ButtonMaterial, X + 5.f, RY + 5.f, 66.f, RowH - 16.f, One.Color * 0.35f, 0);
			Icon(EMMOIcon::Check, X + W - 30.f, RY + 40.f, 22.f, FLinearColor(0.45f, 1.f, 0.45f));
		}
		Box(Name, X, RY, W, RowH - 6.f, 1);
		// Side by side they show how tall each one is.
		const float Tall = FMath::Min(64.f, RowH - 30.f) * One.Scale / Tallest;
		Icon(EMMOIcon::Person, X + 40.f - Tall * 0.5f, RY + RowH * 0.5f + 26.f - Tall, Tall, bPicked ? One.Color : One.Color * 0.6f);
		Text(One.DisplayName.ToString(), TX, RY + 7.f, 12.5f, bPicked ? FLinearColor::White : FLinearColor(1.f, 0.92f, 0.75f), 0.f, true);
		Text(FString::Printf(TEXT("%d %%"), FMath::RoundToInt(One.Scale * 100.f)), X + W - 10.f, RY + 9.f, 9.5f, Soft, 1.f);
		float VX = TX;
		auto Value = [&](const FString& What, float Amount, bool bPercent)
		{
			if (FMath::IsNearlyZero(Amount)) { return; }
			const FString Line = FString::Printf(TEXT("%s %+d%s"), *What, FMath::RoundToInt(bPercent ? Amount * 100.f : Amount), bPercent ? TEXT(" %") : TEXT(""));
			Text(Line, VX, RY + 29.f, 8.5f, Amount > 0.f ? Good : Bad);
			VX += TW / 3.f;
		};
		Value(Say(NSLOCTEXT("MMOHUD", "Health", "Health")), One.Health, false);
		Value(Say(NSLOCTEXT("MMOHUD", "Mana", "Mana")), One.Mana, false);
		Value(Say(NSLOCTEXT("MMOHUD", "Speed", "Speed")), One.Speed, true);
		float LY = RY + 45.f;
		for (const FMMORacePassive& Passive : One.Passives) { Text(Fit(Passive.Describe().ToString(), 8.5f, TW), TX, LY, 8.5f, Soft); LY += 15.f; }
		for (int32 s = 0; s < One.Spells.Num(); ++s)
		{
			const float SX = TX + s * TW * 0.5f;
			AbilityIcon(One.Spells[s].Icon, One.Spells[s].Symbol, SX, LY + 3.f, 22.f, One.Spells[s].Color);
			Text(Fit(One.Spells[s].DisplayName.ToString(), 8.5f, TW * 0.5f - 30.f), SX + 26.f, LY + 7.f, 8.5f, FLinearColor(0.9f, 0.88f, 0.82f));
		}
	}
}

void AMMOHUD::DrawCharacters(AMMOPlayerCharacter* Player)
{
	const UMMOPersistenceComponent* Saves = Player->GetPersistence();
	const UMMOClassComponent* Classes = Player->GetClasses();
	if (!Saves) { bCharactersOpen = false; return; }
	const FMMORoster& Roster = Saves->GetRoster();
	const FLinearColor Green(0.05f, 0.2f, 0.06f), Red(0.25f, 0.04f, 0.03f), Soft(0.62f, 0.66f, 0.72f), Gold(1.f, 0.92f, 0.75f);
	const bool bCreates = Typing == ETyping::NewName && Classes && Classes->NumClasses() > 0;
	const float RowH = 58.f, W = bCreates ? 1010.f : 680.f, H = 148.f + FMMORoster::MaxCharacters * RowH, X = (ViewW - W) * 0.5f, Y = FMath::Max(10.f, (ViewH - H) * 0.3f), RX = X + 16.f, RW = W - 32.f;
	Window(bCreates ? Say(NSLOCTEXT("MMOHUD", "NewCharacter", "New Character")) : Say(NSLOCTEXT("MMOHUD", "Characters", "Characters")), EMMOIcon::Person, X, Y, W, H, TEXT("chars_close"));
	if (bCreates) { DrawRaceChoice(*Classes, RX, Y + 56.f, 330.f, FMMORoster::MaxCharacters * RowH); DrawClassChoice(*Classes, RX + 340.f, Y + 56.f, RW - 340.f, FMMORoster::MaxCharacters * RowH); }
	Text(Say(NSLOCTEXT("MMOHUD", "NOfN", "{0} of {1}"), Roster.Characters.Num(), FMMORoster::MaxCharacters), X + W - 56.f, Y + 19.f, 10.f, Soft, 1.f);
	const FText Why = Saves->WhyStay();

	const FDateTime Now = FDateTime::UtcNow();
	for (int32 i = 0; i < FMMORoster::MaxCharacters && !bCreates; ++i)
	{
		const float RY = Y + 56.f + i * RowH;
		if (!Roster.Characters.IsValidIndex(i))
		{
			Tile(PanelMaterial, RX, RY, RW, RowH - 6.f, FLinearColor(1.f, 1.f, 1.f, 0.35f), 1);
			continue;
		}
		const FMMOCharacterEntry& One = Roster.Characters[i];
		const bool bMine = One.Id == Saves->GetCharacterId();
		const UMMOClassData* Class = Classes ? Classes->GetClassData(One.ClassIndex) : nullptr;
		Tile(PanelMaterial, RX, RY, RW, RowH - 6.f, bMine ? FLinearColor(1.f, 0.85f, 0.55f) : FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
		Tile(SlotMaterial, RX + 7.f, RY + 5.f, 42.f, 42.f, FLinearColor(0.55f, 0.42f, 0.22f), 2);
		Icon(Class ? EMMOIcon(Class->Symbol) : EMMOIcon::Person, RX + 12.f, RY + 10.f, 32.f, Class ? Class->Color : Soft);
		Text(Fit(One.Name, 12.f, 250.f, true), RX + 60.f, RY + 6.f, 12.f, Gold, 0.f, true);
		const FTimespan Ago = Now - One.PlayedAt;
		const FString When = One.PlayedAt.GetTicks() == 0 ? Say(NSLOCTEXT("MMOHUD", "NeverPlayed", "new")) : bMine ? Say(NSLOCTEXT("MMOHUD", "InTheGame", "in the game")) : Ago.GetTotalMinutes() < 60.0 ? Say(NSLOCTEXT("MMOHUD", "NMinAgo", "{0} min ago"), FMath::Max(1, int32(Ago.GetTotalMinutes())))
			: Ago.GetTotalHours() < 48.0 ? Say(NSLOCTEXT("MMOHUD", "NHAgo", "{0} h ago"), int32(Ago.GetTotalHours())) : Say(NSLOCTEXT("MMOHUD", "NDaysAgo", "{0} days ago"), int32(Ago.GetTotalDays()));
		const FMMORace* Folk = Classes && Classes->ClassSet ? Classes->ClassSet->Races.FindByPredicate([&One](const FMMORace& R) { return R.Id == One.RaceId; }) : nullptr;
		Text(Say(NSLOCTEXT("MMOHUD", "LevelNNNN", "Level {0}{1}{2}  ·  {3}"), One.Level, Folk ? *(TEXT(" ") + Folk->DisplayName.ToString()) : TEXT(""), Class ? *(TEXT(" ") + Class->DisplayName.ToString()) : TEXT(""), *When), RX + 60.f, RY + 29.f, 9.5f, Soft);
		const FString Id = One.Id.ToString(EGuidFormats::Digits);
		if (bMine) { Button(Say(NSLOCTEXT("MMOHUD", "Rename", "Rename")), RX + RW - 122.f, RY + 10.f, 112.f, 32.f, TEXT("chars_rename")); }
		else
		{
			if (Why.IsEmpty()) { Button(Say(NSLOCTEXT("MMOHUD", "Play", "Play")), RX + RW - 122.f, RY + 10.f, 112.f, 32.f, TEXT("chars_play_") + Id, Green); }
			Button(DeleteAsk == One.Id ? Say(NSLOCTEXT("MMOHUD", "Really", "Really?")) : Say(NSLOCTEXT("MMOHUD", "Delete", "Delete")), RX + RW - 236.f, RY + 10.f, 106.f, 32.f, TEXT("chars_delete_") + Id, Red);
		}
	}

	const float BY = Y + H - 82.f;
	if (Typing != ETyping::Nothing)
	{
		const bool bBlink = FMath::Fmod(GetWorld()->GetRealTimeSeconds(), 1.0) < 0.5;
		Tile(SlotMaterial, RX, BY, 268.f, 40.f, FLinearColor(1.f, 0.75f, 0.3f), 2);
		Text(Typed.IsEmpty() && !bBlink ? FString(Say(NSLOCTEXT("MMOHUD", "TypeAName", "Type a name"))) : Typed + (bBlink ? TEXT("|") : TEXT("")), RX + 14.f, BY + 10.f, 12.f, Typed.IsEmpty() ? Soft : FLinearColor::White, 0.f, true);
		Button(Say(NSLOCTEXT("MMOHUD", "Suggest", "Suggest")), RX + 278.f, BY + 2.f, 110.f, 36.f, TEXT("chars_suggest"));
		Button(Typing == ETyping::NewName ? Say(NSLOCTEXT("MMOHUD", "Create", "Create")) : Say(NSLOCTEXT("MMOHUD", "Apply", "Apply")), RX + 396.f, BY + 2.f, 126.f, 36.f, TEXT("chars_done"), Green);
		Button(Say(NSLOCTEXT("MMOHUD", "Cancel", "Cancel")), RX + 530.f, BY + 2.f, 118.f, 36.f, TEXT("chars_cancel"), Red);
	}
	else if (Why.IsEmpty() && Roster.Characters.Num() < FMMORoster::MaxCharacters) { Button(Say(NSLOCTEXT("MMOHUD", "NewCharacter", "New Character")), RX, BY, 220.f, 40.f, TEXT("chars_new"), Green); }
	Text(Why.IsEmpty() ? FString(Say(NSLOCTEXT("MMOHUD", "SwitchingSavesYourCharacterThenTheWorldStart", "Switching saves your character, then the world starts anew."))) : Why.ToString(), RX + 2.f, Y + H - 30.f, 9.5f, Why.IsEmpty() ? Soft : FLinearColor(1.f, 0.55f, 0.35f));
}
