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
	if ((IsCreating() && CreatorStep < 2) || Typed.Len() >= 16 || !(FChar::IsAlpha(C) || C == TEXT(' ') || C == TEXT('-') || C == TEXT('\''))) { return; }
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
	if (OnCreatorClick(What, Id)) { return; }
	if (What != TEXT("delete")) { DeleteAsk.Invalidate(); }

	if (What == TEXT("play")) { Saves->Server_PlayCharacter(Whom); }
	else if (What == TEXT("delete") && DeleteAsk != Whom) { DeleteAsk = Whom; }
	else if (What == TEXT("delete")) { DeleteAsk.Invalidate(); Saves->Server_DeleteCharacter(Whom); }
	else if (What == TEXT("new")) { BeginCreator(*Player); }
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
		if (IsCreating() && CreatorStep < 2) { ++CreatorStep; FigureWanted = 0.f; return; } // Enter goes on
		if (FMMORoster::CleanName(Typed).IsEmpty()) { ShowNotice(NSLOCTEXT("MMO", "RosterName", "A name has 3 to 16 letters.")); return; }
		if (Typing == ETyping::NewName)
		{
			const UMMOClassData* Class = Player->GetClasses() ? Player->GetClasses()->GetClassData(PickedClass) : nullptr;
			Saves->Server_NewCharacter(Typed, Class ? Class->Id : FName(), GetPickedRace() ? GetPickedRace()->Id : FName(), PickedLook);
		}
		else { Saves->Server_RenameCharacter(Typed); }
		Typing = ETyping::Nothing;
	}
}

void AMMOHUD::DrawCharacters(AMMOPlayerCharacter* Player)
{
	const UMMOPersistenceComponent* Saves = Player->GetPersistence();
	const UMMOClassComponent* Classes = Player->GetClasses();
	if (!Saves) { bCharactersOpen = false; return; }
	const FMMORoster& Roster = Saves->GetRoster();
	const FLinearColor Green(0.05f, 0.2f, 0.06f), Red(0.25f, 0.04f, 0.03f), Soft(0.62f, 0.66f, 0.72f), Gold(1.f, 0.92f, 0.75f);
	if (Typing == ETyping::NewName && Classes && Classes->NumClasses() > 0) { DrawCreator(Player); return; }
	const float RowH = 58.f, W = 680.f, H = 148.f + FMMORoster::MaxCharacters * RowH, X = (ViewW - W) * 0.5f, Y = FMath::Max(10.f, (ViewH - H) * 0.3f), RX = X + 16.f, RW = W - 32.f;
	Window(Say(NSLOCTEXT("MMOHUD", "Characters", "Characters")), EMMOIcon::Person, X, Y, W, H, TEXT("chars_close"));
	Text(Say(NSLOCTEXT("MMOHUD", "NOfN", "{0} of {1}"), Roster.Characters.Num(), FMMORoster::MaxCharacters), X + W - 56.f, Y + 19.f, 10.f, Soft, 1.f);
	const FText Why = Saves->WhyStay();

	const FDateTime Now = FDateTime::UtcNow();
	for (int32 i = 0; i < FMMORoster::MaxCharacters; ++i)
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
