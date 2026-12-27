// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// The character creator: first the race and the body, then the looks, at last the class and the name. A figure shows it all.

#include "Characters/MMOPlayerCharacter.h"
#include "Engine/Canvas.h"
#include "CanvasItem.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOClassTypes.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "UI/MMOHUD.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOIcons.h"
#include "UI/MMOPreviewStage.h"

using namespace MMOHUDText;

namespace
{
	const FLinearColor GSoft(0.62f, 0.66f, 0.72f), GGold(1.f, 0.92f, 0.75f), GGreen(0.05f, 0.2f, 0.06f), GRed(0.25f, 0.04f, 0.03f);

	/** Parts of the look by the name of their buttons: chars_look_<name>_<value>. */
	uint8* FieldOf(FMMOAppearance& Look, const FString& Name)
	{
		const struct { const TCHAR* Name; uint8* Value; } Fields[] =
		{
			{ TEXT("face"), &Look.Face }, { TEXT("skin"), &Look.Skin }, { TEXT("eyes"), &Look.Eyes }, { TEXT("hair"), &Look.Hair }, { TEXT("haircolor"), &Look.HairColor },
			{ TEXT("beard"), &Look.Beard }, { TEXT("horns"), &Look.Horns }, { TEXT("tattoo"), &Look.Tattoo }, { TEXT("tattoocolor"), &Look.TattooColor },
			{ TEXT("height"), &Look.Height }, { TEXT("build"), &Look.Build }, { TEXT("muscles"), &Look.Muscles }, { TEXT("age"), &Look.Age },
		};
		for (const auto& Field : Fields) { if (Name == Field.Name) { return Field.Value; } }
		return nullptr;
	}

	/** What a human measures from the ground to the crown, in metres. */
	constexpr float GHumanHeight = 1.8f;
}

bool AMMOHUD::IsCreating() const
{
	return bCharactersOpen && Typing == ETyping::NewName;
}

const FMMORace* AMMOHUD::GetPickedRace() const
{
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	const UMMOClassSet* Set = Player && Player->GetClasses() ? Player->GetClasses()->ClassSet : nullptr;
	return Set && Set->Races.IsValidIndex(PickedRace) ? &Set->Races[PickedRace] : nullptr;
}

void AMMOHUD::BeginCreator(const AMMOPlayerCharacter& Player)
{
	Typing = ETyping::NewName;
	Typed.Empty();
	PickedClass = 0;
	CreatorStep = 0;
	FigureZoom = FigureWanted = 0.f;
	const UMMOClassSet* Set = Player.GetClasses() ? Player.GetClasses()->ClassSet : nullptr;
	// Whoever does not care is a human, or whatever is as tall.
	PickedRace = Set ? FMath::Max(0, Set->Races.IndexOfByPredicate([](const FMMORace& One) { return FMath::IsNearlyEqual(One.Scale, 1.f); })) : 0;
	if (const UMMOAppearanceSet* Looks = UMMOAppearanceSet::Get()) { PickedLook = Looks->Roll(FMath::Rand(), GetPickedRace()); }
}

void AMMOHUD::ZoomFigure(float Steps)
{
	FigureWanted = FMath::Clamp(FigureWanted + Steps * 0.2f, 0.f, 1.f);
}

bool AMMOHUD::OnCreatorClick(const FString& What, const FString& Id)
{
	if (!IsCreating()) { return false; }
	const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get();
	if (What == TEXT("race"))
	{
		PickedRace = FCString::Atoi(*Id);
		if (Set) { PickedLook = Set->Clean(PickedLook, GetPickedRace()); }
		// Horns are what one expects of them.
		if (Set && GetPickedRace() && GetPickedRace()->bHorns && PickedLook.Horns == 0 && Set->Horns.Num() > 1) { PickedLook.Horns = uint8(FMath::RandRange(1, Set->Horns.Num() - 1)); }
	}
	else if (What == TEXT("body") && Set) { PickedLook = Set->Roll(FMath::Rand(), GetPickedRace(), uint8(FCString::Atoi(*Id) + 1)); }
	else if (What == TEXT("class")) { PickedClass = FCString::Atoi(*Id); }
	else if (What == TEXT("random") && Set) { PickedLook = Set->Roll(FMath::Rand(), GetPickedRace(), PickedLook.Body); }
	else if (What == TEXT("step")) { CreatorStep = FMath::Clamp(FCString::Atoi(*Id), 0, 2); FigureWanted = 0.f; }
	else if (What == TEXT("zoom")) { FigureWanted = FigureWanted > 0.5f ? 0.f : 1.f; }
	else if (What == TEXT("turn")) { if (Preview) { Preview->Turn(FCString::Atof(*Id)); } }
	else if (What == TEXT("look") && Set)
	{
		FString Name, Value;
		if (!Id.Split(TEXT("_"), &Name, &Value)) { return true; }
		if (uint8* Field = FieldOf(PickedLook, Name)) { *Field = uint8(FMath::Clamp(FCString::Atoi(*Value), 0, 255)); }
		PickedLook = Set->Clean(PickedLook, GetPickedRace());
		// Closer for what is in the face, back for the rest.
		const bool bBody = Name == TEXT("height") || Name == TEXT("build") || Name == TEXT("muscles") || Name == TEXT("skin");
		if (Name != TEXT("tattoo") && Name != TEXT("tattoocolor")) { FigureWanted = bBody ? 0.f : 1.f; }
	}
	else { return false; }
	return true;
}

float AMMOHUD::Paragraph(const FString& String, float X, float Y, float W, float Size, const FLinearColor& Color, int32 MaxLines)
{
	TArray<FString> Words;
	String.ParseIntoArray(Words, TEXT(" "));
	const float Row = Size * 1.75f;
	const float Top = Y;
	FString Line;
	int32 Lines = 0;
	for (int32 i = 0; i < Words.Num(); ++i)
	{
		const FString Longer = Line.IsEmpty() ? Words[i] : Line + TEXT(" ") + Words[i];
		if (TextWidth(Longer, Size) <= W || Line.IsEmpty()) { Line = Longer; continue; }
		if (++Lines >= MaxLines) { Text(Fit(Longer, Size, W), X, Y, Size, Color); return Y + Row - Top; }
		Text(Line, X, Y, Size, Color);
		Y += Row;
		Line = Words[i];
	}
	if (!Line.IsEmpty()) { Text(Line, X, Y, Size, Color); Y += Row; }
	return Y - Top;
}

void AMMOHUD::Stepper(const FString& Label, const FString& Field, const FString& Shown, int32 Value, int32 Num, float X, float Y, float W)
{
	const float Side = 30.f, NameW = 92.f;
	Text(Label, X, Y + 6.f, 10.f, GGold, 0.f, true);
	Tile(PanelMaterial, X + NameW + Side, Y, W - NameW - 2.f * Side, Side, FLinearColor(1.f, 1.f, 1.f, 0.85f), 1);
	Text(Fit(Shown, 10.f, W - NameW - 2.f * Side - 12.f), X + NameW + (W - NameW) * 0.5f, Y + 6.f, 10.f, FLinearColor::White, 0.5f);
	Button(TEXT("<"), X + NameW, Y, Side, Side, FString::Printf(TEXT("chars_look_%s_%d"), *Field, (Value + Num - 1) % Num));
	// Two boxes of one name are not allowed, and with two choices both lead to the same.
	Button(TEXT(">"), X + W - Side, Y, Side, Side, FString::Printf(TEXT("chars_look_%s_0%d"), *Field, (Value + 1) % Num));
}

void AMMOHUD::Swatches(const FString& Label, const FString& Field, const TArray<FLinearColor>& Colors, int32 Value, float X, float Y, float W)
{
	Text(Label, X, Y, 10.f, GGold, 0.f, true);
	const float Gap = 4.f, Side = FMath::Min(30.f, (W + Gap) / FMath::Max(1, Colors.Num()) - Gap);
	for (int32 i = 0; i < Colors.Num(); ++i)
	{
		const FString Name = FString::Printf(TEXT("chars_look_%s_%d"), *Field, i);
		const float SX = X + i * (Side + Gap);
		const bool bPicked = i == Value;
		Tile(SlotMaterial, SX, Y + 20.f, Side, Side, bPicked ? FLinearColor(1.f, 0.78f, 0.3f) : FLinearColor(0.3f, 0.3f, 0.32f), bPicked ? 3 : IsHovered(Name) ? 1 : 0);
		FCanvasTileItem Color((FVector2D(SX, Y + 20.f) + Side * 0.16f) * UnitScale, FVector2D(Side, Side) * 0.68f * UnitScale, FLinearColor(Colors[i].R, Colors[i].G, Colors[i].B, 1.f));
		Color.BlendMode = SE_BLEND_Opaque;
		Canvas->DrawItem(Color);
		Box(Name, SX, Y + 20.f, Side, Side, 1);
	}
}

void AMMOHUD::Slider(const FString& Label, const FString& Field, const FString& Low, const FString& High, int32 Value, float X, float Y, float W)
{
	Text(Label, X, Y, 10.f, GGold, 0.f, true);
	Text(Low + TEXT("  -  ") + High, X + W, Y + 2.f, 8.5f, GSoft, 1.f);
	const int32 Num = FMMOAppearance::Steps + 1;
	const float Cell = W / Num;
	for (int32 i = 0; i < Num; ++i)
	{
		const FString Name = FString::Printf(TEXT("chars_look_%s_%d"), *Field, i);
		const bool bPicked = i == Value;
		Tile(ButtonMaterial, X + i * Cell, Y + 20.f, Cell - 2.f, 20.f, bPicked ? FLinearColor(0.75f, 0.45f, 0.08f) : FLinearColor(0.1f, 0.12f, 0.16f), IsHovered(Name) ? 1 : 0);
		Box(Name, X + i * Cell, Y + 20.f, Cell - 2.f, 20.f, 1);
	}
}

void AMMOHUD::DrawFigure(AMMOPlayerCharacter* Player, float X, float Y, float W, float H)
{
	Tile(PanelMaterial, X, Y, W, H, FLinearColor(0.75f, 0.8f, 1.f, 0.9f), 1);
	Box(TEXT("preview"), X, Y, W, H, 0);
	if (!Preview && GetWorld())
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Preview = GetWorld()->SpawnActor<AMMOPreviewStage>(FVector(0.0, 0.0, -60000.0), FRotator::ZeroRotator, Params);
	}
	if (!Preview) { return; }
	if (IsHovered(TEXT("preview")) && GetOwningPlayerController()->IsInputKeyDown(EKeys::LeftMouseButton)) { Preview->Turn((LastPointerX - Pointer.X) * 0.7f); }
	FigureZoom = FMath::FInterpTo(FigureZoom, FigureWanted, GetWorld()->GetDeltaSeconds(), 7.f);

	const UMMOClassData* Class = CreatorStep == 2 && Player->GetClasses() ? Player->GetClasses()->GetClassData(PickedClass) : nullptr;
	if (Class != ShowcaseOf || (Class && Showcase.IsEmpty()))
	{
		ShowcaseOf = Class;
		Showcase = Class && Player->GetInventory() ? Player->GetInventory()->GetShowcase(*Class) : TArray<FName>();
	}
	Preview->ShowPerson(*Player, PickedLook, GetPickedRace(), Showcase, FigureZoom);
	if (FigureMaterial && Preview->GetPicture())
	{
		if (!Figure) { Figure = UMaterialInstanceDynamic::Create(FigureMaterial, this); }
		Figure->SetTextureParameterValue(TEXT("Figure"), Preview->GetPicture());
		Tile(Figure, X + 4.f, Y + 4.f, W - 8.f, H - 8.f, FLinearColor::White, 0, 0);
	}
	Button(TEXT("<"), X + 10.f, Y + H - 42.f, 34.f, 32.f, TEXT("chars_turn_40"));
	Button(TEXT(">"), X + W - 44.f, Y + H - 42.f, 34.f, 32.f, TEXT("chars_turn_-40"));
	Button(FigureWanted > 0.5f ? Say(NSLOCTEXT("MMOHUD", "WholeFigure", "Whole figure")) : Say(NSLOCTEXT("MMOHUD", "Face", "Face")), X + W * 0.5f - 62.f, Y + H - 42.f, 124.f, 32.f, TEXT("chars_zoom"));
	const FMMORace* Race = GetPickedRace();
	const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get();
	const float Tall = GHumanHeight * (Race ? Race->Scale : 1.f) * (Set ? Set->HeightOf(PickedLook) : 1.f);
	Text(FString::Printf(TEXT("%.2f m"), Tall), X + W - 12.f, Y + 10.f, 10.f, GSoft, 1.f, true);
}

void AMMOHUD::DrawRaceStep(const UMMOClassComponent& Classes, float X, float Y, float W, float RX, float RW, float H)
{
	const TArray<FMMORace>& Races = Classes.ClassSet->Races;
	const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get();
	if (Set && Set->Bodies.Num() > 1)
	{
		const float Each = W / Set->Bodies.Num();
		for (int32 i = 0; i < Set->Bodies.Num(); ++i)
		{
			const bool bPicked = PickedLook.Body == i + 1;
			Button(Set->Bodies[i].DisplayName.ToString(), X + i * Each, Y, Each - 6.f, 38.f, FString::Printf(TEXT("chars_body_%d"), i), bPicked ? FLinearColor(0.45f, 0.27f, 0.05f) : FLinearColor(0.08f, 0.09f, 0.13f));
		}
		Y += 50.f;
		H -= 50.f;
	}
	const float Row = FMath::Min(78.f, H / FMath::Max(1, Races.Num()));
	for (int32 i = 0; i < Races.Num(); ++i)
	{
		const FMMORace& One = Races[i];
		const FString Name = FString::Printf(TEXT("chars_race_%d"), i);
		const float RY = Y + i * Row;
		const bool bPicked = i == PickedRace;
		Tile(ButtonMaterial, X, RY, W - 6.f, Row - 6.f, bPicked ? One.Color * 0.45f : FLinearColor(0.1f, 0.11f, 0.15f), IsHovered(Name) ? 1 : 0);
		Box(Name, X, RY, W - 6.f, Row - 6.f, 1);
		// Side by side they show how tall each one is.
		const float Tall = FMath::Clamp((Row - 14.f) * One.Scale / 1.25f, 14.f, Row - 12.f);
		Icon(EMMOIcon::Person, X + 34.f - Tall * 0.5f, RY + Row - 10.f - Tall, Tall, bPicked ? One.Color : One.Color * 0.65f);
		Text(One.DisplayName.ToString(), X + 70.f, RY + Row * 0.5f - 13.f, 13.f, bPicked ? FLinearColor::White : GGold, 0.f, true);
		if (bPicked) { Icon(EMMOIcon::Check, X + W - 40.f, RY + Row * 0.5f - 14.f, 22.f, FLinearColor(0.45f, 1.f, 0.45f)); }
	}

	const FMMORace* Race = GetPickedRace();
	if (!Race) { return; }
	const float Bottom = Y + H;
	Text(Race->DisplayName.ToString(), RX, Y - 46.f, 18.f, Race->Color, 0.f, true);
	float LY = Y - 12.f;
	LY += Paragraph(Race->Description.ToString(), RX, LY, RW, 10.f, FLinearColor(0.85f, 0.83f, 0.78f), 5) + 8.f;
	const auto Value = [&](const FString& What, float Amount, bool bPercent)
	{
		if (FMath::IsNearlyZero(Amount)) { return; }
		Text(What, RX + 6.f, LY, 10.f, GSoft);
		Text(FString::Printf(TEXT("%+d%s"), FMath::RoundToInt(bPercent ? Amount * 100.f : Amount), bPercent ? TEXT(" %") : TEXT("")), RX + 150.f, LY, 10.f, Amount > 0.f ? FLinearColor(0.45f, 0.9f, 0.45f) : FLinearColor(1.f, 0.5f, 0.4f), 0.f, true);
		LY += 20.f;
	};
	Heading(Say(NSLOCTEXT("MMOHUD", "Traits", "Traits")), RX, LY, RW); LY += 32.f;
	Value(Say(NSLOCTEXT("MMOHUD", "Health", "Health")), Race->Health, false);
	Value(Say(NSLOCTEXT("MMOHUD", "Mana", "Mana")), Race->Mana, false);
	Value(Say(NSLOCTEXT("MMOHUD", "Speed", "Speed")), Race->Speed, true);
	for (const FMMORacePassive& Passive : Race->Passives) { LY += Paragraph(Passive.Describe().ToString(), RX + 6.f, LY, RW - 12.f, 10.f, FLinearColor(0.8f, 0.85f, 0.95f), 2) + 3.f; }
	LY += 8.f;
	Heading(Say(NSLOCTEXT("MMOHUD", "Abilities", "Abilities")), RX, LY, RW); LY += 32.f;
	for (const FMMOSpell& Spell : Race->Spells)
	{
		if (LY > Bottom - 56.f) { break; }
		Tile(SlotMaterial, RX, LY, 50.f, 50.f, Race->Color * 0.7f, 2);
		AbilityIcon(Spell.Icon, Spell.Symbol, RX + 6.f, LY + 6.f, 38.f, Spell.Color);
		Text(Spell.DisplayName.ToString(), RX + 60.f, LY + 1.f, 11.f, GGold, 0.f, true);
		LY += FMath::Max(58.f, 21.f + Paragraph(Spell.Description.ToString(), RX + 60.f, LY + 20.f, RW - 62.f, 9.f, GSoft, 2));
	}
}

void AMMOHUD::DrawLookStep(float X, float Y, float W, float RX, float RW, float H)
{
	const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get();
	const FMMORace* Race = GetPickedRace();
	if (!Set) { Paragraph(Say(NSLOCTEXT("MMOHUD", "NoLooks", "There is nothing to choose here.")), X, Y, W, 11.f, GSoft, 3); return; }
	const FMMOAppearance& L = PickedLook;
	float LY = Y;
	const auto Step = [&](const FString& Label, const TCHAR* Field, const TArray<FMMOLookChoice>& From, int32 Value)
	{
		if (From.Num() < 2) { return; }
		Stepper(Label, Field, From.IsValidIndex(Value) ? From[Value].DisplayName.ToString() : FString(), Value, From.Num(), X, LY, W - 6.f);
		LY += 40.f;
	};
	Heading(Say(NSLOCTEXT("MMOHUD", "Head", "Head")), X, LY, W - 6.f); LY += 34.f;
	Step(Say(NSLOCTEXT("MMOHUD", "Face", "Face")), TEXT("face"), Set->Faces, L.Face);
	Step(Say(NSLOCTEXT("MMOHUD", "Hair", "Hair")), TEXT("hair"), Set->Hairs, L.Hair);
	Step(Say(NSLOCTEXT("MMOHUD", "Beard", "Beard")), TEXT("beard"), Set->Beards, L.Beard);
	if (Race && Race->bHorns) { Step(Say(NSLOCTEXT("MMOHUD", "Horns", "Horns")), TEXT("horns"), Set->Horns, L.Horns); }
	Step(Say(NSLOCTEXT("MMOHUD", "Tattoo", "Tattoo")), TEXT("tattoo"), Set->Tattoos, L.Tattoo);
	LY += 6.f;
	Heading(Say(NSLOCTEXT("MMOHUD", "Figure", "Figure")), X, LY, W - 6.f); LY += 34.f;
	const auto Slide = [&](const FString& Label, const TCHAR* Field, const FString& Low, const FString& High, int32 Value) { Slider(Label, Field, Low, High, Value, X, LY, W - 6.f); LY += 50.f; };
	Slide(Say(NSLOCTEXT("MMOHUD", "BodyHeight", "Height")), TEXT("height"), Say(NSLOCTEXT("MMOHUD", "Short", "short")), Say(NSLOCTEXT("MMOHUD", "Tall", "tall")), L.Height);
	Slide(Say(NSLOCTEXT("MMOHUD", "BodyBuild", "Build")), TEXT("build"), Say(NSLOCTEXT("MMOHUD", "Slender", "slender")), Say(NSLOCTEXT("MMOHUD", "Heavy", "heavy")), L.Build);
	Slide(Say(NSLOCTEXT("MMOHUD", "Muscles", "Muscles")), TEXT("muscles"), Say(NSLOCTEXT("MMOHUD", "Lean", "lean")), Say(NSLOCTEXT("MMOHUD", "Strong", "strong")), L.Muscles);
	Slide(Say(NSLOCTEXT("MMOHUD", "Age", "Age")), TEXT("age"), Say(NSLOCTEXT("MMOHUD", "Young", "young")), Say(NSLOCTEXT("MMOHUD", "Old", "old")), L.Age);

	float CY = Y;
	Heading(Say(NSLOCTEXT("MMOHUD", "Colors", "Colors")), RX, CY, RW); CY += 36.f;
	const auto Pick = [&](const FString& Label, const TCHAR* Field, const TArray<FLinearColor>& From, int32 Value) { Swatches(Label, Field, From, Value, RX, CY, RW); CY += 66.f; };
	Pick(Say(NSLOCTEXT("MMOHUD", "Skin", "Skin")), TEXT("skin"), Set->SkinsOf(Race), L.Skin);
	Pick(Say(NSLOCTEXT("MMOHUD", "Eyes", "Eyes")), TEXT("eyes"), Set->Eyes, L.Eyes);
	Pick(Say(NSLOCTEXT("MMOHUD", "HairAndBeard", "Hair and beard")), TEXT("haircolor"), Set->HairColors, L.HairColor);
	if (L.Tattoo > 0) { Pick(Say(NSLOCTEXT("MMOHUD", "Tattoo", "Tattoo")), TEXT("tattoocolor"), Set->TattooColors, L.TattooColor); }
	Button(Say(NSLOCTEXT("MMOHUD", "RollTheDice", "Surprise me")), RX, CY + 6.f, RW, 40.f, TEXT("chars_random"), FLinearColor(0.3f, 0.17f, 0.04f));
	Paragraph(Say(NSLOCTEXT("MMOHUD", "FigureHint", "Drag the figure to turn it. The mouse wheel comes closer.")), RX, CY + 62.f, RW, 9.5f, GSoft, 3);
}

void AMMOHUD::DrawClassStep(const UMMOClassComponent& Classes, float X, float Y, float W, float RX, float RW, float H)
{
	const int32 Num = FMath::Max(1, Classes.NumClasses());
	const float Row = FMath::Min(76.f, H / Num);
	for (int32 i = 0; i < Classes.NumClasses(); ++i)
	{
		const UMMOClassData* Data = Classes.GetClassData(i);
		if (!Data) { continue; }
		const FString Name = FString::Printf(TEXT("chars_class_%d"), i);
		const float RY = Y + i * Row;
		const bool bPicked = i == PickedClass;
		Tile(ButtonMaterial, X, RY, W - 6.f, Row - 6.f, bPicked ? Data->Color * 0.5f : FLinearColor(0.1f, 0.11f, 0.15f), IsHovered(Name) ? 1 : 0);
		Box(Name, X, RY, W - 6.f, Row - 6.f, 1);
		Tile(SlotMaterial, X + 9.f, RY + (Row - 58.f) * 0.5f, 52.f, 52.f, Data->Color * (bPicked ? 1.f : 0.6f), 2);
		Icon(EMMOIcon(Data->Symbol), X + 15.f, RY + (Row - 58.f) * 0.5f + 6.f, 40.f, Data->Color);
		Text(Data->DisplayName.ToString(), X + 74.f, RY + Row * 0.5f - 24.f, 13.f, bPicked ? FLinearColor::White : GGold, 0.f, true);
		float WX = X + 74.f;
		for (const EMMOWeaponStyle Style : Data->WeaponStyles) { Icon(MMOWeaponIcon(Style), WX, RY + Row * 0.5f - 1.f, 22.f, GSoft); WX += 26.f; }
	}

	const UMMOClassData* Data = Classes.GetClassData(PickedClass);
	if (!Data) { return; }
	Text(Data->DisplayName.ToString(), RX, Y, 18.f, Data->Color, 0.f, true);
	float LY = Y + 34.f;
	LY += Paragraph(Data->Description.ToString(), RX, LY, RW, 10.f, FLinearColor(0.85f, 0.83f, 0.78f), 3) + 6.f;
	Heading(Say(NSLOCTEXT("MMOHUD", "Abilities", "Abilities")), RX, LY, RW); LY += 32.f;
	const float Cell = RW / 4.f;
	for (int32 i = 0; i < Data->Spells.Num(); ++i)
	{
		const float SX = RX + (i % 4) * Cell, SY = LY + (i / 4) * 70.f;
		Tile(SlotMaterial, SX + (Cell - 46.f) * 0.5f, SY, 46.f, 46.f, Data->Color * 0.7f, 2);
		AbilityIcon(Data->Spells[i].Icon, Data->Spells[i].Symbol, SX + (Cell - 46.f) * 0.5f + 6.f, SY + 6.f, 34.f, Data->Spells[i].Color);
		Text(Fit(Data->Spells[i].DisplayName.ToString(), 7.5f, Cell - 4.f), SX + Cell * 0.5f, SY + 48.f, 7.5f, FLinearColor(0.9f, 0.88f, 0.82f), 0.5f);
	}
	LY += FMath::DivideAndRoundUp(Data->Spells.Num(), 4) * 70.f + 6.f;
	Heading(Say(NSLOCTEXT("MMOHUD", "Subclasses", "Subclasses")), RX, LY, RW); LY += 32.f;
	for (const FMMOClassBranch& Branch : Data->Branches)
	{
		if (LY > Y + H - 50.f) { break; }
		Icon(EMMOIcon(Branch.Symbol), RX + 2.f, LY + 3.f, 34.f, Branch.Color);
		Text(Branch.DisplayName.ToString(), RX + 46.f, LY, 11.f, Branch.Color, 0.f, true);
		LY += FMath::Max(46.f, 22.f + Paragraph(Branch.Description.ToString(), RX + 46.f, LY + 19.f, RW - 48.f, 9.f, GSoft, 2) + 4.f);
	}
}

void AMMOHUD::DrawCreator(AMMOPlayerCharacter* Player)
{
	const UMMOClassComponent& Classes = *Player->GetClasses();
	const float W = 1220.f, H = FMath::Min(836.f, ViewH - 20.f), X = (ViewW - W) * 0.5f, Y = FMath::Max(10.f, (ViewH - H) * 0.4f);
	Window(Say(NSLOCTEXT("MMOHUD", "NewCharacter", "New Character")), EMMOIcon::Person, X, Y, W, H, TEXT("chars_close"));
	const FString Steps[] = { Say(NSLOCTEXT("MMOHUD", "StepPeople", "1  People")), Say(NSLOCTEXT("MMOHUD", "StepLooks", "2  Looks")), Say(NSLOCTEXT("MMOHUD", "StepClass", "3  Class")) };
	for (int32 i = 0; i < 3; ++i)
	{
		Button(Steps[i], X + W * 0.5f - 252.f + i * 170.f, Y + 12.f, 164.f, 32.f, FString::Printf(TEXT("chars_step_%d"), i), i == CreatorStep ? FLinearColor(0.5f, 0.3f, 0.05f) : FLinearColor(0.06f, 0.08f, 0.13f));
	}

	const float Top = Y + 60.f, Body = H - 60.f - 66.f, L = X + 18.f, LW = 352.f, FigureH = Body, FigureW = FMath::Min(FigureH * 832.f / 1170.f, 480.f);
	const float FX = L + LW + 8.f, RX = FX + FigureW + 16.f, RW = X + W - 18.f - RX;
	DrawFigure(Player, FX, Top + (FigureH - FigureW * 1170.f / 832.f) * 0.5f, FigureW, FigureW * 1170.f / 832.f);
	if (CreatorStep == 0 && Classes.ClassSet) { DrawRaceStep(Classes, L, Top, LW, RX, RW, Body); }
	else if (CreatorStep == 1) { DrawLookStep(L, Top, LW, RX, RW, Body); }
	else if (CreatorStep == 2) { DrawClassStep(Classes, L, Top, LW, RX, RW, Body); }

	const float BY = Y + H - 54.f;
	Button(Say(NSLOCTEXT("MMOHUD", "Cancel", "Cancel")), L, BY, 130.f, 38.f, TEXT("chars_cancel"), GRed);
	if (CreatorStep > 0) { Button(Say(NSLOCTEXT("MMOHUD", "BackOneStep", "Back")), L + 140.f, BY, 130.f, 38.f, FString::Printf(TEXT("chars_step_0%d"), CreatorStep - 1)); }
	if (CreatorStep < 2) { Button(Say(NSLOCTEXT("MMOHUD", "Continue", "Continue")), X + W - 218.f, BY, 200.f, 38.f, FString::Printf(TEXT("chars_step_0%d"), CreatorStep + 1), GGreen); return; }
	const bool bBlink = FMath::Fmod(GetWorld()->GetRealTimeSeconds(), 1.0) < 0.5;
	Tile(SlotMaterial, FX, BY - 1.f, 300.f, 40.f, FLinearColor(1.f, 0.75f, 0.3f), 2);
	Text(Typed.IsEmpty() && !bBlink ? Say(NSLOCTEXT("MMOHUD", "TypeAName", "Type a name")) : Typed + (bBlink ? TEXT("|") : TEXT("")), FX + 14.f, BY + 9.f, 12.f, Typed.IsEmpty() ? GSoft : FLinearColor::White, 0.f, true);
	Button(Say(NSLOCTEXT("MMOHUD", "Suggest", "Suggest")), FX + 310.f, BY, 130.f, 38.f, TEXT("chars_suggest"));
	Button(Say(NSLOCTEXT("MMOHUD", "Create", "Create")), X + W - 218.f, BY, 200.f, 38.f, TEXT("chars_done"), GGreen);
}
