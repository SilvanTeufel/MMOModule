// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOCastBarWidget.h"
#include "UI/MMOHUD.h"
#include "TextureResource.h"
#include "UI/MMOBestiary.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "Items/MMOItemTypes.h"
#include "Materials/MaterialInterface.h"
#include "UI/MMOIcons.h"
#include "UObject/ConstructorHelpers.h"

AMMOHUD::AMMOHUD()
{
	auto Load = [](TObjectPtr<UMaterialInterface>& Out, const TCHAR* Name)
	{
		const FString Path = FString::Printf(TEXT("/MMOModule/MMOModule/UI/Materials/%s.%s"), Name, Name);
		ConstructorHelpers::FObjectFinder<UMaterialInterface> Found(*Path);
		Out = Found.Object;
	};
	Load(PanelMaterial, TEXT("M_MMO_UI_Panel"));
	Load(SlotMaterial, TEXT("M_MMO_UI_Slot"));
	Load(IconMaterial, TEXT("M_MMO_UI_IconSheet"));
	Load(CooldownMaterial, TEXT("M_MMO_UI_Cooldown"));
	Load(BarMaterial, TEXT("M_MMO_UI_Bar"));
	Load(ButtonMaterial, TEXT("M_MMO_UI_Button"));
	Load(ReticleMaterial, TEXT("M_MMO_UI_Reticle"));
	Load(MapMaterial, TEXT("M_MMO_UI_Map"));
	Load(FigureMaterial, TEXT("M_MMO_UI_Figure"));
	static ConstructorHelpers::FObjectFinder<UFont> Font(TEXT("/Engine/EngineFonts/Roboto.Roboto"));
	TextFont = Font.Object;
	CastBarClass = UMMOCastBarWidget::StaticClass();
	static ConstructorHelpers::FObjectFinder<UMMOBestiary> Mobs(TEXT("/MMOModule/MMOModule/Data/DA_MMO_Bestiary.DA_MMO_Bestiary"));
	Bestiary = Mobs.Object;
}

namespace
{
	FSlateFontInfo FontOf(const UFont* Font, float Size, bool bBold)
	{
		FSlateFontInfo Info(Font, FMath::Max(1.f, Size), bBold ? TEXT("Bold") : TEXT("Regular"));
		return Info;
	}
}

void AMMOHUD::Tile(UMaterialInterface* Material, float X, float Y, float W, float H, const FLinearColor& Color, int32 U, int32 V)
{
	if (V < 0) { V = FMath::RoundToInt(UnitScale * 100.f); }
	const FVector2D At(X * UnitScale, Y * UnitScale), Size(W * UnitScale, H * UnitScale);
	if (!Material || !Canvas) { DrawRect(Color, At.X, At.Y, Size.X, Size.Y); return; }
	FCanvasTileItem Item(At, Material->GetRenderProxy(), Size, FVector2D(U, V), FVector2D(U + 1, V + 1));
	Item.SetColor(Color);
	Item.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Item);
}

void AMMOHUD::Picture(UTexture* Texture, float X, float Y, float W, float H, const FLinearColor& Color)
{
	if (Texture && Texture->GetResource() && Canvas)
	{
		FCanvasTileItem Item(FVector2D(X, Y) * UnitScale, Texture->GetResource(), FVector2D(W, H) * UnitScale, Color);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}
}

float AMMOHUD::TextWidth(const FString& String, float Size, bool bBold) const
{
	if (!TextFont || !FSlateApplication::IsInitialized()) { return String.Len() * Size * 0.6f; }
	return FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(String, FontOf(TextFont, Size * UnitScale, bBold)).X / UnitScale;
}

float AMMOHUD::Text(const FString& String, float X, float Y, float Size, const FLinearColor& Color, float Align, bool bBold)
{
	const float Width = TextWidth(String, Size, bBold);
	if (!Canvas || !TextFont || String.IsEmpty()) { return Width; }
	FCanvasTextItem Item(FVector2D((X - Width * Align) * UnitScale, Y * UnitScale), FText::FromString(String), FontOf(TextFont, Size * UnitScale, bBold), Color);
	Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.85f * Color.A), FVector2D(1.f, 1.f) * FMath::Max(1.f, UnitScale));
	Canvas->DrawItem(Item);
	return Width;
}

FString AMMOHUD::Fit(const FString& String, float Size, float Width, bool bBold) const
{
	if (TextWidth(String, Size, bBold) <= Width) { return String; }
	FString Short = String;
	while (Short.Len() > 1 && TextWidth(Short + TEXT("…"), Size, bBold) > Width) { Short.LeftChopInline(1); }
	return Short.TrimEnd() + TEXT("…");
}

void AMMOHUD::Box(const FString& Name, float X, float Y, float W, float H, int32 Priority)
{
	AddHitBox(FVector2D(X, Y) * UnitScale, FVector2D(W, H) * UnitScale, FName(*Name), true, Priority);
}

void AMMOHUD::Icon(EMMOIcon Symbol, float X, float Y, float Size, const FLinearColor& Color, bool bGrey)
{
	if (IconMaterial) { Tile(IconMaterial, X, Y, Size, Size, Color, int32(Symbol), bGrey ? 1 : 0); }
}

void AMMOHUD::AbilityIcon(UTexture2D* Texture, uint8 Symbol, float X, float Y, float Size, const FLinearColor& Color, bool bGrey)
{
	// A picture fills the slot, a symbol needs air around it.
	const float More = Size * 0.09f;
	if (Texture && Texture->GetResource()) { Picture(Texture, X - More, Y - More, Size + 2.f * More, Size + 2.f * More, bGrey ? FLinearColor(0.3f, 0.3f, 0.36f) : FLinearColor::White); }
	else { Icon(EMMOIcon(Symbol), X, Y, Size, Color, bGrey); }
}

EMMOIcon MMOWeaponIcon(EMMOWeaponStyle Style)
{
	switch (Style)
	{
	case EMMOWeaponStyle::Sword:   return EMMOIcon::Sword;
	case EMMOWeaponStyle::Staff:   return EMMOIcon::Staff;
	case EMMOWeaponStyle::Bow:     return EMMOIcon::Bow;
	case EMMOWeaponStyle::Gun:     return EMMOIcon::Gun;
	case EMMOWeaponStyle::Shield:  return EMMOIcon::SwordShield;
	case EMMOWeaponStyle::Dagger:  return EMMOIcon::Dagger;
	case EMMOWeaponStyle::Scepter: return EMMOIcon::Scepter;
	default:                       return EMMOIcon::Fist;
	}
}

namespace
{
	EMMOIcon SymbolOf(const FMMOItemDef& Item)
	{
		if (Item.Consumable.IsValid()) { return Item.Consumable.Kind == EMMOConsumableKind::Elixir ? EMMOIcon::Potion : Item.Consumable.Kind == EMMOConsumableKind::Teleport ? EMMOIcon::Scroll : Item.Consumable.Kind == EMMOConsumableKind::Drink ? EMMOIcon::Drop : EMMOIcon::Leaf; }
		const bool bHeavy = Item.Look.Pattern == EMMOEquipPattern::Plate || Item.Look.Pattern == EMMOEquipPattern::Runes;
		switch (Item.Slot)
		{
		case EMMOEquipSlot::Helmet:
			if (Item.EquipSound == EMMOEquipSound::Steam) { return EMMOIcon::TopHat; }
			if (Item.EquipSound == EMMOEquipSound::Tech) { return EMMOIcon::Visor; }
			return Item.Look.Pattern == EMMOEquipPattern::Chain ? EMMOIcon::Hood : !bHeavy ? EMMOIcon::Cap
				: Item.Rarity == EMMOItemRarity::Legendary ? EMMOIcon::HornedHelm : EMMOIcon::Helm;
		case EMMOEquipSlot::Chest:
			if (Item.EquipSound == EMMOEquipSound::Steam) { return EMMOIcon::Boiler; }
			if (Item.EquipSound == EMMOEquipSound::Tech) { return EMMOIcon::PowerArmor; }
			return bHeavy ? EMMOIcon::Plate : EMMOIcon::Jerkin;
		case EMMOEquipSlot::Gloves:   return bHeavy ? EMMOIcon::Gauntlet : EMMOIcon::Glove;
		case EMMOEquipSlot::Legs:     return EMMOIcon::Trousers;
		case EMMOEquipSlot::Feet:     return EMMOIcon::Boot;
		case EMMOEquipSlot::Necklace: return EMMOIcon::Necklace;
		case EMMOEquipSlot::Belt:     return Item.ExtraBagSlots > 4 ? EMMOIcon::PouchBelt : EMMOIcon::Belt;
		case EMMOEquipSlot::Weapon:
			return MMOWeaponIcon(Item.WeaponStyle);
		default:                      return EMMOIcon::Ring;
		}
	}
}

void AMMOHUD::ItemIcon(const FMMOItemDef& Item, float X, float Y, float Size)
{
	if (Item.Icon) { Picture(Item.Icon, X, Y, Size, Size); return; }
	// Dark materials would vanish on the dark slot.
	FLinearColor HSV = Item.Look.Color.LinearRGBToHSV();
	HSV.B = FMath::Max(HSV.B, 0.55f);
	const bool bJewel = Item.Slot == EMMOEquipSlot::Necklace || Item.Slot == EMMOEquipSlot::Ring1 || Item.Slot == EMMOEquipSlot::Ring2;
	Icon(SymbolOf(Item), X, Y, Size, bJewel ? MMOGetRarityColor(Item.Rarity) : HSV.HSVToLinearRGB());
}

void AMMOHUD::Bar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Color, const FString& Label)
{
	Tile(BarMaterial, X, Y, W, H, Color, FMath::RoundToInt(FMath::Clamp(Fraction, 0.f, 1.f) * 1000.f));
	if (!Label.IsEmpty())
	{
		const float Size = FMath::Clamp(H * 0.5f, 7.f, 13.f);
		Text(Label, X + W * 0.5f, Y + (H - Size * 1.6f) * 0.5f, Size, FLinearColor::White, 0.5f, true);
	}
}

void AMMOHUD::Window(const FString& Title, EMMOIcon Symbol, float X, float Y, float W, float H, const TCHAR* CloseBox)
{
	Tile(PanelMaterial, X, Y, W, H, FLinearColor::White, 0);
	AddHitBox(FVector2D(X, Y) * UnitScale, FVector2D(W, H) * UnitScale, TEXT("panel"), true, -1);
	Tile(PanelMaterial, X + 10.f, Y + 10.f, W - 20.f, 36.f, FLinearColor::White, 2);
	Icon(Symbol, X + 16.f, Y + 14.f, 28.f, FLinearColor(1.f, 0.72f, 0.3f));
	Text(Title, X + 52.f, Y + 16.f, 14.f, FLinearColor(1.f, 0.84f, 0.52f), 0.f, true);
	if (CloseBox) { IconButton(EMMOIcon::Close, X + W - 42.f, Y + 15.f, 26.f, CloseBox, FLinearColor(0.35f, 0.04f, 0.03f)); }
}

void AMMOHUD::Heading(const FString& Title, float X, float Y, float W)
{
	Tile(PanelMaterial, X, Y, W, 24.f, FLinearColor(0.7f, 0.75f, 0.9f, 0.8f), 2);
	Text(Title, X + 10.f, Y + 3.f, 10.5f, FLinearColor(0.95f, 0.85f, 0.62f), 0.f, true);
}

void AMMOHUD::Button(const FString& Label, float X, float Y, float W, float H, const FString& Name, const FLinearColor& Color)
{
	Tile(ButtonMaterial, X, Y, W, H, Color, IsHovered(Name) ? 1 : 0);
	Box(Name, X, Y, W, H, 1);
	const float Size = FMath::Min(11.f, H * 0.42f);
	Text(Fit(Label, Size, W - 10.f, true), X + W * 0.5f, Y + (H - Size * 1.65f) * 0.5f, Size, FLinearColor(1.f, 0.94f, 0.82f), 0.5f, true);
}

void AMMOHUD::IconButton(EMMOIcon Symbol, float X, float Y, float Size, const FString& Name, const FLinearColor& Color)
{
	Tile(ButtonMaterial, X, Y, Size, Size, Color, IsHovered(Name) ? 1 : 0);
	Box(Name, X, Y, Size, Size, 1);
	Icon(Symbol, X + Size * 0.14f, Y + Size * 0.14f, Size * 0.72f, FLinearColor(1.f, 0.86f, 0.62f));
}

void AMMOHUD::ItemSlot(const FString& Name, float X, float Y, float Size, const FMMOItemDef* Item, EMMOIcon Empty, bool bUsable)
{
	const int32 Flags = (IsHovered(Name) ? 1 : 0) + (Item ? 2 : 0) + (bUsable ? 0 : 4);
	Tile(SlotMaterial, X, Y, Size, Size, Item ? MMOGetRarityColor(Item->Rarity) : FLinearColor(0.32f, 0.3f, 0.26f), Flags);
	if (!Name.IsEmpty()) { Box(Name, X, Y, Size, Size, 1); }
	const float Inset = Size * 0.11f;
	if (Item) { ItemIcon(*Item, X + Inset, Y + Inset, Size - 2.f * Inset); }
	else if (Empty != EMMOIcon::Count) { Icon(Empty, X + Size * 0.2f, Y + Size * 0.2f, Size * 0.6f, FLinearColor(0.5f, 0.5f, 0.55f, 0.28f), true); }
}

void AMMOHUD::Money(int32 Amount, float X, float Y, float Size, float Align, bool bEnough)
{
	const FString Number = FString::FormatAsNumber(Amount);
	const float Coin = Size * 1.5f, Width = TextWidth(Number, Size, true) + Coin + 3.f;
	const float Left = X - Width * Align;
	Text(Number, Left, Y, Size, bEnough ? FLinearColor(1.f, 0.82f, 0.35f) : FLinearColor(1.f, 0.25f, 0.18f), 0.f, true);
	Icon(EMMOIcon::Coin, Left + Width - Coin, Y + Size * 0.08f, Coin, FLinearColor(1.f, 0.68f, 0.18f));
}
