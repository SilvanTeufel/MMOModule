// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOHUD.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Controller/MMOPlayerController.h"
#include "Input/MMOControls.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Characters/Unit/UnitBase.h"
#include "Progression/MMOProgressionComponent.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Items/MMOItemTypes.h"
#include "Store/MMOVendor.h"
#include "World/MMOItemPickup.h"
#include "World/MMOMount.h"
#include "Quests/MMOQuestComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Party/MMOPartyComponent.h"
#include "Combat/MMODuelComponent.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Guild/MMOGuildComponent.h"
#include "Trade/MMOTradeComponent.h"
#include "Components/WeaponComponent.h"
#include "GAS/AttributeSetBase.h"
#include "Engine/Canvas.h"
#include "Engine/Font.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "EngineUtils.h"

namespace
{
	FString KeyOf(EMMOCommand Command) { return FMMOControls::Get().KeyText(Command); }
}

AMMOPlayerCharacter* AMMOHUD::GetOwningMMOCharacter() const
{
	const APlayerController* PC = GetOwningPlayerController();
	return PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
}

void AMMOHUD::DrawHUD()
{
	Super::DrawHUD();

	if (!Canvas)
	{
		return;
	}

	AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	if (!Player)
	{
		return;
	}

	// Always-on player HUD: action bar, own vitals, nearby-enemy nameplates, cast bar, quest markers.
	DrawActionBar(Player);
	DrawPlayerVitals(Player);
	DrawEnemyNameplates(Player);
	DrawCastBar(Player);
	DrawQuestMarkers(Player);

	if (bInventoryOpen)
	{
		DrawInventoryPanel(Player);
	}
	if (bStoreOpen)
	{
		DrawStorePanel(Player);
	}
	else
	{
		DrawVendorPrompt(Player);
	}
	if (bQuestLogOpen)
	{
		DrawQuestLogPanel(Player);
	}
	if (bTalentsOpen)
	{
		DrawTalentPanel(Player);
	}
	if (bAchievementsOpen)
	{
		DrawAchievementsPanel(Player);
	}
	if (bGuildOpen)
	{
		DrawGuildPanel(Player);
	}
	DrawPartyFrames(Player);        // always-on
	DrawDuelBanner(Player);         // always-on
	DrawAchievementToast(Player);   // always-on
	DrawTradeWindow(Player);        // always-on while trading
	DrawGuildTradePrompts(Player);  // always-on
	DrawMenuBar();
	if (Menu == EMenu::Main) { DrawMenu(); }
	else if (Menu == EMenu::Controls) { DrawControls(); }
	// Tooltip last so it draws on top of whichever panel is open.
	if (bInventoryOpen || bStoreOpen)
	{
		DrawItemTooltip(Player);
	}

	AUnitBase* Target = Cast<AUnitBase>(Player->GetCurrentTarget());
	if (!Target || !Target->Attributes || Target->Attributes->GetHealth() <= 0.f)
	{
		return;
	}

	// Screen box from the target's world bounds. Behind the camera → skip.
	FVector Origin, Extent;
	Target->GetActorBounds(/*bOnlyCollidingComponents*/false, Origin, Extent);

	const FVector CenterS = Project(Origin);
	const FVector TopS = Project(Origin + FVector(0.f, 0.f, Extent.Z));
	if (CenterS.Z <= 0.f)
	{
		return; // behind camera
	}

	// Clamp so a target right in the player's face does not frame the whole screen.
	const float HalfH = FMath::Clamp(FMath::Abs(CenterS.Y - TopS.Y), 20.f, 90.f);
	const float BoxH = HalfH * 2.f;
	const float BoxW = BoxH * 0.7f;
	const float BoxX = CenterS.X - BoxW * 0.5f;
	const float BoxY = CenterS.Y - BoxH * 0.5f;

	DrawBrackets(BoxX, BoxY, BoxW, BoxH, TargetColor);
	// Keep the name + health bar on screen even when the box top is near the screen edge.
	const float FrameTopY = FMath::Max(BoxY - 6.f, 40.f);
	DrawTargetFrame(Target, CenterS.X, FrameTopY, BoxW);
}

void AMMOHUD::DrawBrackets(float X, float Y, float W, float H, const FLinearColor& Color)
{
	// Corner-bracket reticle: a short leg on each axis at all four corners.
	const float Leg = FMath::Clamp(FMath::Min(W, H) * 0.28f, 6.f, 26.f);
	const float T = BracketThickness;
	const float R = X + W;
	const float B = Y + H;

	// Top-left
	DrawLine(X, Y, X + Leg, Y, Color, T);
	DrawLine(X, Y, X, Y + Leg, Color, T);
	// Top-right
	DrawLine(R, Y, R - Leg, Y, Color, T);
	DrawLine(R, Y, R, Y + Leg, Color, T);
	// Bottom-left
	DrawLine(X, B, X + Leg, B, Color, T);
	DrawLine(X, B, X, B - Leg, Color, T);
	// Bottom-right
	DrawLine(R, B, R - Leg, B, Color, T);
	DrawLine(R, B, R, B - Leg, Color, T);
}

namespace
{
	/** What a player should read: the player's name, or the name set in the unit's Blueprint. */
	FString UnitLabel(const AUnitBase* Unit)
	{
		if (const APlayerState* State = Unit->GetPlayerState(); State && !State->GetPlayerName().IsEmpty()) { return State->GetPlayerName(); }
		return Unit->Name.IsEmpty() || Unit->Name == TEXT("Unit") ? Unit->GetActorNameOrLabel() : Unit->Name;
	}
}

void AMMOHUD::DrawTargetFrame(AUnitBase* Target, float CenterX, float TopY, float BoxW)
{
	const float Health = Target->Attributes->GetHealth();
	const float MaxHealth = FMath::Max(1.f, Target->Attributes->GetMaxHealth());
	const float Pct = FMath::Clamp(Health / MaxHealth, 0.f, 1.f);

	const float BarW = FMath::Max(HealthBarWidth, BoxW);
	const float BarX = CenterX - BarW * 0.5f;
	const float BarY = TopY - HealthBarHeight;

	// Health bar: dark backing, then the fill.
	DrawRect(HealthBackColor, BarX - 1.f, BarY - 1.f, BarW + 2.f, HealthBarHeight + 2.f);
	DrawRect(HealthColor, BarX, BarY, BarW * Pct, HealthBarHeight);

	// Name + numeric health above the bar.
	if (UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr)
	{
		const FString Label = FString::Printf(TEXT("%s   %d / %d"),
			*UnitLabel(Target), FMath::CeilToInt(Health), FMath::CeilToInt(MaxHealth));
		float TW = 0.f, TH = 0.f;
		GetTextSize(Label, TW, TH, Font, 1.f);
		DrawText(Label, FLinearColor::White, CenterX - TW * 0.5f, BarY - TH - 2.f, Font, 1.f);
	}
}

void AMMOHUD::DrawActionBar(AMMOPlayerCharacter* Player)
{
	const int32 Count = Player->GetAbilityCount();
	if (Count <= 0 || !Canvas)
	{
		return;
	}

	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	const float TotalW = Count * SlotSize + (Count - 1) * SlotGap;
	const float StartX = (Canvas->ClipX - TotalW) * 0.5f;
	const float Y = Canvas->ClipY - ActionBarBottomMargin - SlotSize;

	const float GCDRemaining = Player->GetGCDRemaining();
	const float GCDDuration = 1.0f; // display reference; matches the character's default GCDDuration

	for (int32 i = 0; i < Count; ++i)
	{
		const float X = StartX + i * (SlotSize + SlotGap);

		AddHitBox(FVector2D(X, Y), FVector2D(SlotSize, SlotSize), FName(*FString::Printf(TEXT("ability_%d"), i)), true);
		// Slot background + border.
		DrawRect(SlotColor, X, Y, SlotSize, SlotSize);
		DrawLine(X, Y, X + SlotSize, Y, SlotBorderColor, 1.5f);
		DrawLine(X, Y + SlotSize, X + SlotSize, Y + SlotSize, SlotBorderColor, 1.5f);
		DrawLine(X, Y, X, Y + SlotSize, SlotBorderColor, 1.5f);
		DrawLine(X + SlotSize, Y, X + SlotSize, Y + SlotSize, SlotBorderColor, 1.5f);

		// Cooldown sweep: darken from the top by remaining/duration.
		const float Remaining = Player->GetAbilityCooldownRemaining(i);
		const float Duration = Player->GetAbilityCooldownDuration(i);
		if (Remaining > 0.f && Duration > 0.f)
		{
			const float Frac = FMath::Clamp(Remaining / Duration, 0.f, 1.f);
			DrawRect(CooldownColor, X, Y, SlotSize, SlotSize * Frac);
			if (Font)
			{
				const FString CdStr = FString::Printf(TEXT("%.0f"), FMath::CeilToFloat(Remaining));
				float TW = 0.f, TH = 0.f;
				GetTextSize(CdStr, TW, TH, Font, 1.f);
				DrawText(CdStr, FLinearColor::White, X + (SlotSize - TW) * 0.5f, Y + (SlotSize - TH) * 0.5f, Font, 1.f);
			}
		}
		else if (GCDRemaining > 0.f)
		{
			// Global cooldown: a light sweep on slots that are otherwise ready.
			const float Frac = FMath::Clamp(GCDRemaining / GCDDuration, 0.f, 1.f);
			DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.35f), X, Y, SlotSize, SlotSize * Frac);
		}

		// Keybind number (top-left) and short name (below the slot).
		if (Font)
		{
			const FString KeyStr = i < 5 ? KeyOf(EMMOCommand(int32(EMMOCommand::Ability1) + i)) : FString();
			DrawText(KeyStr, FLinearColor(1.f, 0.95f, 0.5f, 1.f), X + 4.f, Y + 2.f, Font, 1.f);

			const FString Name = Player->GetAbilityDisplayName(i).ToString();
			if (!Name.IsEmpty())
			{
				float TW = 0.f, TH = 0.f;
				GetTextSize(Name, TW, TH, Font, 0.8f);
				DrawText(Name, FLinearColor::White, X + (SlotSize - TW) * 0.5f, Y + SlotSize + 2.f, Font, 0.8f);
			}
		}
	}
}

void AMMOHUD::DrawValueBar(float X, float Y, float W, float H, float Pct, const FLinearColor& Fill)
{
	Pct = FMath::Clamp(Pct, 0.f, 1.f);
	DrawRect(HealthBackColor, X - 1.f, Y - 1.f, W + 2.f, H + 2.f);
	DrawRect(Fill, X, Y, W * Pct, H);
}

void AMMOHUD::DrawPlayerVitals(AMMOPlayerCharacter* Player)
{
	if (!Player->Attributes || !Canvas)
	{
		return;
	}
	const float Health = Player->Attributes->GetHealth();
	const float MaxHealth = FMath::Max(1.f, Player->Attributes->GetMaxHealth());
	const float Mana = Player->Attributes->GetMana();
	const float MaxMana = FMath::Max(1.f, Player->Attributes->GetMaxMana());

	const float BarW = 240.f, BarH = 16.f, X = 24.f;
	const float Y = Canvas->ClipY - 90.f;

	DrawValueBar(X, Y, BarW, BarH, Health / MaxHealth, PlayerHealthColor);
	DrawValueBar(X, Y + BarH + 4.f, BarW, BarH, Mana / MaxMana, ManaColor);

	// XP bar + level below the mana bar.
	const UMMOProgressionComponent* Prog = Player->GetProgression();
	const float XpBarH = 8.f;
	const float XpY = Y + 2.f * (BarH + 4.f);
	if (Prog && Prog->XPToNext > 0)
	{
		DrawValueBar(X, XpY, BarW, XpBarH, (float)Prog->CurrentXP / (float)Prog->XPToNext, XPColor);
	}

	if (UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr)
	{
		DrawText(FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(Health), FMath::CeilToInt(MaxHealth)),
			FLinearColor::White, X + 6.f, Y, Font, 0.9f);
		DrawText(FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(Mana), FMath::CeilToInt(MaxMana)),
			FLinearColor::White, X + 6.f, Y + BarH + 4.f, Font, 0.9f);
		if (Prog)
		{
			DrawText(FString::Printf(TEXT("Level %d   %d / %d XP"), Prog->Level, Prog->CurrentXP, Prog->XPToNext),
				FLinearColor(1.f, 0.95f, 0.6f, 1.f), X, Y - 20.f, Font, 0.85f);
		}
		// Gold readout under the XP bar (always visible).
		if (Player->GetWeaponComponent())
		{
			DrawText(FString::Printf(TEXT("Gold: %d"), Player->GetWeaponComponent()->GetGold()),
				FLinearColor(1.f, 0.85f, 0.3f, 1.f), X, XpY + 12.f, Font, 0.85f);
		}
		// Unspent-talent-point nudge (only when the panel is closed, so it isn't redundant).
		if (!bTalentsOpen && Player->GetTalents() && Player->GetTalents()->GetAvailablePoints() > 0)
		{
			DrawText(FString::Printf(TEXT("* %d Talentpunkte (%s)"), Player->GetTalents()->GetAvailablePoints(), *KeyOf(EMMOCommand::Talents)),
				FLinearColor(0.8f, 0.7f, 1.f, 1.f), X, XpY + 28.f, Font, 0.8f);
		}
	}
}

namespace
{
	const TCHAR* SlotLabel(EMMOEquipSlot Slot)
	{
		switch (Slot)
		{
		case EMMOEquipSlot::Helmet:   return TEXT("Helm");
		case EMMOEquipSlot::Chest:    return TEXT("Ruestung");
		case EMMOEquipSlot::Gloves:   return TEXT("Handschuhe");
		case EMMOEquipSlot::Necklace: return TEXT("Kette");
		case EMMOEquipSlot::Ring1:    return TEXT("Ring 1");
		case EMMOEquipSlot::Ring2:    return TEXT("Ring 2");
		case EMMOEquipSlot::Belt:     return TEXT("Guertel");
		default:                      return TEXT("");
		}
	}
}

AMMOPlayerController* AMMOHUD::GetMMOController() const
{
	return Cast<AMMOPlayerController>(GetOwningPlayerController());
}

void AMMOHUD::DrawPanel(const FLinearColor& Color, float X, float Y, float W, float H, const TCHAR* CloseBox)
{
	DrawRect(Color, X, Y, W, H);
	AddHitBox(FVector2D(X, Y), FVector2D(W, H), TEXT("panel"), true, -1);
	if (CloseBox) { DrawButton(TEXT("X"), X + W - 28.f, Y + 6.f, 22.f, 22.f, CloseBox, FLinearColor(0.35f, 0.12f, 0.1f, 1.f)); }
}

void AMMOHUD::DrawButton(const FString& Text, float X, float Y, float W, float H, const FString& Box, const FLinearColor& Color)
{
	const FName Name(*Box);
	DrawRect(HoveredBox == Name ? Color * 1.7f : Color, X, Y, W, H);
	AddHitBox(FVector2D(X, Y), FVector2D(W, H), Name, true, 1);
	if (UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr)
	{
		float TW = 0.f, TH = 0.f;
		GetTextSize(Text, TW, TH, Font, 0.8f);
		DrawText(Text, FLinearColor::White, X + (W - TW) * 0.5f, Y + (H - TH) * 0.5f, Font, 0.8f);
	}
}

void AMMOHUD::DrawMenuBar()
{
	static const EMMOCommand Entries[] = { EMMOCommand::Inventory, EMMOCommand::QuestLog, EMMOCommand::Talents, EMMOCommand::Achievements, EMMOCommand::Guild };
	// Between the action bar and the edge of the window, however narrow that is.
	const float Gap = 4.f, H = 40.f, Edge = 12.f;
	const float Room = Canvas->ClipX * 0.5f - 180.f - Edge;
	const float W = FMath::Clamp(Room / (UE_ARRAY_COUNT(Entries) + 1) - Gap, 40.f, 90.f);
	const float Y = Canvas->ClipY - H - Edge;
	float X = Canvas->ClipX - Edge - W;
	DrawButton(TEXT("Menü"), X, Y, W, H, TEXT("menu_toggle"), FLinearColor(0.3f, 0.22f, 0.08f, 0.95f));
	for (int32 i = UE_ARRAY_COUNT(Entries) - 1; i >= 0; --i)
	{
		X -= W + Gap;
		DrawButton(FMMOControls::Info(Entries[i]).Label, X, Y, W, H, FString::Printf(TEXT("cmd_%d"), int32(Entries[i])));
	}
}

void AMMOHUD::DrawMenu()
{
	static const EMMOCommand Entries[] = { EMMOCommand::Inventory, EMMOCommand::QuestLog, EMMOCommand::Talents, EMMOCommand::Achievements,
		EMMOCommand::Guild, EMMOCommand::Store, EMMOCommand::PartyInvite, EMMOCommand::PartyLeave, EMMOCommand::PartyAccept,
		EMMOCommand::Trade, EMMOCommand::Duel, EMMOCommand::ViewMode };
	const float BW = 230.f, BH = 34.f, Gap = 8.f;
	const int32 Rows = (UE_ARRAY_COUNT(Entries) + 1) / 2;
	const float W = 2.f * BW + 3.f * 12.f, H = 48.f + (Rows + 3) * (BH + Gap) + 16.f;
	const float X = (Canvas->ClipX - W) * 0.5f, Y = (Canvas->ClipY - H) * 0.4f;
	DrawPanel(FLinearColor(0.02f, 0.03f, 0.05f, 0.95f), X, Y, W, H, TEXT("menu_toggle"));
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (Font) { DrawText(TEXT("Menü"), FLinearColor(1.f, 0.9f, 0.55f, 1.f), X + 12.f, Y + 10.f, Font, 1.1f); }
	float RowY = Y + 44.f;
	for (int32 i = 0; i < UE_ARRAY_COUNT(Entries); ++i)
	{
		DrawButton(FString::Printf(TEXT("%s   [%s]"), FMMOControls::Info(Entries[i]).Label, *KeyOf(Entries[i])),
			X + 12.f + (i % 2) * (BW + 12.f), RowY, BW, BH, FString::Printf(TEXT("cmd_%d"), int32(Entries[i])));
		if (i % 2) { RowY += BH + Gap; }
	}
	RowY += Gap;
	const float Wide = W - 24.f;
	DrawButton(TEXT("Steuerung"), X + 12.f, RowY, Wide, BH, TEXT("menu_controls"), FLinearColor(0.1f, 0.28f, 0.2f, 1.f)); RowY += BH + Gap;
	DrawButton(TEXT("Weiterspielen"), X + 12.f, RowY, Wide, BH, TEXT("menu_toggle")); RowY += BH + Gap;
	DrawButton(TEXT("Spiel verlassen"), X + 12.f, RowY, Wide, BH, TEXT("menu_quit"), FLinearColor(0.35f, 0.12f, 0.1f, 1.f));
}

void AMMOHUD::DrawControls()
{
	const AMMOPlayerController* PC = GetMMOController();
	const FMMOControls& Controls = FMMOControls::Get();
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (!PC || !Font) { return; }

	constexpr int32 Num = int32(EMMOCommand::Count), Columns = 3, Rows = (Num + Columns - 1) / Columns;
	const float RowH = 34.f, ColW = 300.f, W = Columns * ColW + 24.f, H = 48.f + Rows * RowH + 108.f;
	const float X = (Canvas->ClipX - W) * 0.5f, Y = (Canvas->ClipY - H) * 0.4f;
	DrawPanel(FLinearColor(0.02f, 0.03f, 0.05f, 0.96f), X, Y, W, H, TEXT("menu_back"));
	const EMMOCommand Waiting = PC->GetWaitingCommand();
	DrawText(TEXT("Steuerung"), FLinearColor(1.f, 0.9f, 0.55f, 1.f), X + 12.f, Y + 10.f, Font, 1.1f);
	DrawText(Waiting != EMMOCommand::Count ? TEXT("Jetzt die neue Taste drücken  (Esc bricht ab)") : TEXT("Taste anklicken, um sie neu zu belegen"),
		FLinearColor(0.7f, 0.8f, 0.9f, 1.f), X + 150.f, Y + 12.f, Font, 0.85f);
	for (int32 i = 0; i < Num; ++i)
	{
		const EMMOCommand Command = EMMOCommand(i);
		const float CX = X + 12.f + (i / Rows) * ColW, CY = Y + 44.f + (i % Rows) * RowH;
		DrawText(FMMOControls::Info(Command).Label, FLinearColor::White, CX, CY + 5.f, Font, 0.8f);
		const bool bWaiting = Command == Waiting;
		DrawButton(bWaiting ? FString(TEXT("...")) : KeyOf(Command), CX + 160.f, CY, 122.f, RowH - 6.f, FString::Printf(TEXT("bind_%d"), i),
			bWaiting ? FLinearColor(0.55f, 0.4f, 0.05f, 1.f) : !Controls.GetKey(Command).IsValid() ? FLinearColor(0.4f, 0.1f, 0.08f, 1.f) : FLinearColor(0.13f, 0.17f, 0.24f, 1.f));
	}
	float RowY = Y + 52.f + Rows * RowH;
	DrawText(TEXT("Maus"), FLinearColor::White, X + 12.f, RowY + 5.f, Font, 0.8f);
	DrawButton(FString::Printf(TEXT("[%s] links/rechts umkehren"), Controls.bInvertX ? TEXT("X") : TEXT("  ")), X + 72.f, RowY, 230.f, 28.f, TEXT("ctl_invertx"));
	DrawButton(FString::Printf(TEXT("[%s] oben/unten umkehren"), Controls.bInvertY ? TEXT("X") : TEXT("  ")), X + 310.f, RowY, 230.f, 28.f, TEXT("ctl_inverty"));
	DrawText(FString::Printf(TEXT("Tempo  %.1f"), Controls.Sensitivity), FLinearColor::White, X + 560.f, RowY + 5.f, Font, 0.8f);
	DrawButton(TEXT("-"), X + 660.f, RowY, 32.f, 28.f, TEXT("ctl_slower"));
	DrawButton(TEXT("+"), X + 698.f, RowY, 32.f, 28.f, TEXT("ctl_faster"));
	RowY += 42.f;
	DrawButton(TEXT("Zurück"), X + 12.f, RowY, 200.f, 32.f, TEXT("menu_back"), FLinearColor(0.1f, 0.28f, 0.2f, 1.f));
	DrawButton(TEXT("Alles zurücksetzen"), X + W - 212.f, RowY, 200.f, 32.f, TEXT("ctl_reset"), FLinearColor(0.35f, 0.12f, 0.1f, 1.f));
}

void AMMOHUD::CloseWindows()
{
	bInventoryOpen = bStoreOpen = bQuestLogOpen = bTalentsOpen = bAchievementsOpen = bGuildOpen = false;
}

void AMMOHUD::ToggleMenu()
{
	Menu = Menu == EMenu::None ? EMenu::Main : EMenu::None;
}

void AMMOHUD::OnEscape()
{
	if (Menu == EMenu::Controls) { Menu = EMenu::Main; }
	else if (Menu == EMenu::Main) { Menu = EMenu::None; }
	else if (IsAnyWindowOpen()) { CloseWindows(); }
	else { Menu = EMenu::Main; }
}

void AMMOHUD::ToggleInventory()
{
	bInventoryOpen = !bInventoryOpen;
}

void AMMOHUD::ToggleStore()
{
	if (!bStoreOpen)
	{
		// Only open at a vendor — no point showing an empty shop mid-field.
		const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
		if (!Player || !Player->GetCurrentVendor())
		{
			return;
		}
	}
	bStoreOpen = !bStoreOpen;
}

void AMMOHUD::ToggleQuestLog()
{
	bQuestLogOpen = !bQuestLogOpen;
}

void AMMOHUD::ToggleTalents()
{
	bTalentsOpen = !bTalentsOpen;
}

void AMMOHUD::ToggleAchievements()
{
	bAchievementsOpen = !bAchievementsOpen;
}

void AMMOHUD::ToggleGuild()
{
	bGuildOpen = !bGuildOpen;
}

void AMMOHUD::DrawGuildPanel(AMMOPlayerCharacter* Player)
{
	UMMOGuildComponent* G = Player->GetGuild();
	if (!G || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	const float PanelW = 440.f, PanelH = 300.f;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f;
	const float PanelY = (Canvas->ClipY - PanelH) * 0.4f;
	DrawPanel(FLinearColor(0.04f, 0.05f, 0.06f, 0.92f), PanelX, PanelY, PanelW, PanelH, TEXT("close_guild"));
	const float ColX = PanelX + 12.f;

	auto RankName = [](EMMOGuildRank R) { return R == EMMOGuildRank::Leader ? TEXT("Anfuehrer") : (R == EMMOGuildRank::Officer ? TEXT("Offizier") : TEXT("Mitglied")); };

	if (!G->IsInGuild())
	{
		if (Font) { DrawText(TEXT("Gilde"), FLinearColor::White, ColX, PanelY + 8.f, Font, 1.f); }
		DrawRect(FLinearColor(0.2f, 0.3f, 0.2f, 1.f), ColX, PanelY + 44.f, 160.f, 26.f);
		AddHitBox(FVector2D(ColX, PanelY + 44.f), FVector2D(160.f, 26.f), FName(TEXT("guild_create")), true);
		if (Font) { DrawText(TEXT("Gilde gruenden"), FLinearColor::White, ColX + 10.f, PanelY + 48.f, Font, 0.75f); }
		return;
	}

	if (Font)
	{
		DrawText(FString::Printf(TEXT("Gilde: %s"), *G->GetGuildName()), FLinearColor(0.9f, 0.9f, 1.f, 1.f), ColX, PanelY + 8.f, Font, 1.f);
		DrawText(FString::Printf(TEXT("Dein Rang: %s"), RankName(G->GetRank())), FLinearColor(0.7f, 0.7f, 0.8f, 1.f), ColX, PanelY + 28.f, Font, 0.75f);
	}
	// Roster.
	float Y = PanelY + 54.f;
	for (AMMOPlayerCharacter* M : G->GetGuildMembers())
	{
		if (!M || !M->GetGuild()) { continue; }
		if (Font)
		{
			const FString Nm = (M->GetPlayerState() && !M->GetPlayerState()->GetPlayerName().IsEmpty()) ? M->GetPlayerState()->GetPlayerName() : M->GetName();
			DrawText(FString::Printf(TEXT("- %s  (%s)"), *Nm, RankName(M->GetGuild()->GetRank())), FLinearColor::White, ColX + 6.f, Y, Font, 0.72f);
		}
		Y += 20.f;
		if (Y > PanelY + PanelH - 60.f) { break; }
	}
	// Buttons.
	const float BY = PanelY + PanelH - 34.f;
	float BX = ColX;
	auto Button = [&](const TCHAR* Label, const TCHAR* Box, float W)
	{
		DrawRect(FLinearColor(0.2f, 0.25f, 0.35f, 1.f), BX, BY, W, 26.f);
		AddHitBox(FVector2D(BX, BY), FVector2D(W, 26.f), FName(Box), true);
		if (Font) { DrawText(Label, FLinearColor::White, BX + 8.f, BY + 4.f, Font, 0.68f); }
		BX += W + 8.f;
	};
	if (G->GetRank() == EMMOGuildRank::Officer || G->GetRank() == EMMOGuildRank::Leader) { Button(TEXT("Einladen"), TEXT("guild_invite"), 90.f); }
	if (G->GetRank() == EMMOGuildRank::Leader) { Button(TEXT("Befoerdern"), TEXT("guild_promote"), 100.f); }
	Button(TEXT("Verlassen"), TEXT("guild_leave"), 90.f);
}

void AMMOHUD::DrawGuildTradePrompts(AMMOPlayerCharacter* Player)
{
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (!Font || !Canvas) { return; }
	const float CX = Canvas->ClipX * 0.5f;
	if (Player->GetGuild() && Player->GetGuild()->HasPendingInvite())
	{
		DrawText(FString::Printf(TEXT("Gilden-Einladung: %s  -  [%s] annehmen"), *Player->GetGuild()->GetPendingGuildName(), *KeyOf(EMMOCommand::PartyAccept)),
			FLinearColor(0.7f, 0.9f, 1.f, 1.f), CX - 180.f, Canvas->ClipY * 0.34f, Font, 0.85f);
	}
	if (Player->GetTrade() && Player->GetTrade()->HasPendingRequest())
	{
		DrawText(FString::Printf(TEXT("%s moechte handeln  -  [%s] annehmen"), *Player->GetTrade()->GetPendingTraderName(), *KeyOf(EMMOCommand::PartyAccept)),
			FLinearColor(0.8f, 1.f, 0.7f, 1.f), CX - 180.f, Canvas->ClipY * 0.38f, Font, 0.85f);
	}
}

void AMMOHUD::DrawTradeWindow(AMMOPlayerCharacter* Player)
{
	UMMOTradeComponent* T = Player->GetTrade();
	if (!T || !T->IsTrading() || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	UMMOInventoryComponent* Inv = Player->GetInventory();
	UMMOTradeComponent* PT = T->GetPartner() ? T->GetPartner()->GetTrade() : nullptr;

	const float PanelW = 560.f, PanelH = 360.f;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f;
	const float PanelY = (Canvas->ClipY - PanelH) * 0.35f;
	DrawPanel(FLinearColor(0.05f, 0.04f, 0.05f, 0.94f), PanelX, PanelY, PanelW, PanelH);
	if (Font)
	{
		DrawText(FString::Printf(TEXT("Handel mit %s"), *UnitLabel(T->GetPartner())), FLinearColor::White, PanelX + 12.f, PanelY + 8.f, Font, 1.f);
	}
	const float MidX = PanelX + PanelW * 0.5f;

	// My offer (left).
	float Y = PanelY + 36.f;
	if (Font) { DrawText(FString::Printf(TEXT("Dein Angebot  %s"), T->IsConfirmed() ? TEXT("[bestaetigt]") : TEXT("")), FLinearColor(0.7f, 1.f, 0.7f, 1.f), PanelX + 12.f, Y, Font, 0.75f); }
	Y += 20.f;
	const TArray<FName> MyOffer = T->GetOfferItems();
	for (int32 i = 0; i < MyOffer.Num(); ++i)
	{
		AddHitBox(FVector2D(PanelX + 12.f, Y), FVector2D(200.f, 18.f), FName(*FString::Printf(TEXT("trade_remove_%d"), i)), true);
		if (Font) { DrawText(FString::Printf(TEXT("%s  (x)"), *(Inv ? Inv->GetItemDef(MyOffer[i]).DisplayName.ToString() : MyOffer[i].ToString())), FLinearColor::White, PanelX + 14.f, Y, Font, 0.68f); }
		Y += 20.f;
	}
	if (Font) { DrawText(FString::Printf(TEXT("Gold: %d"), T->GetOfferGold()), FLinearColor(1.f, 0.85f, 0.3f, 1.f), PanelX + 12.f, Y + 4.f, Font, 0.72f); }
	// gold +/- and my bag list.
	DrawRect(FLinearColor(0.2f, 0.2f, 0.25f, 1.f), PanelX + 100.f, Y + 2.f, 24.f, 20.f); AddHitBox(FVector2D(PanelX + 100.f, Y + 2.f), FVector2D(24.f, 20.f), FName(TEXT("trade_gold_minus")), true);
	DrawRect(FLinearColor(0.2f, 0.2f, 0.25f, 1.f), PanelX + 128.f, Y + 2.f, 24.f, 20.f); AddHitBox(FVector2D(PanelX + 128.f, Y + 2.f), FVector2D(24.f, 20.f), FName(TEXT("trade_gold_plus")), true);
	if (Font) { DrawText(TEXT("-"), FLinearColor::White, PanelX + 108.f, Y + 4.f, Font, 0.8f); DrawText(TEXT("+"), FLinearColor::White, PanelX + 136.f, Y + 4.f, Font, 0.8f); }

	// Partner offer (right).
	Y = PanelY + 36.f;
	if (Font) { DrawText(FString::Printf(TEXT("Angebot von %s  %s"), *UnitLabel(T->GetPartner()), (PT && PT->IsConfirmed()) ? TEXT("[bestaetigt]") : TEXT("")), FLinearColor(0.7f, 0.8f, 1.f, 1.f), MidX + 12.f, Y, Font, 0.72f); }
	Y += 20.f;
	if (PT)
	{
		for (const FName Id : PT->GetOfferItems())
		{
			if (Font) { DrawText(FString::Printf(TEXT("%s"), *(Inv ? Inv->GetItemDef(Id).DisplayName.ToString() : Id.ToString())), FLinearColor::White, MidX + 14.f, Y, Font, 0.68f); }
			Y += 20.f;
		}
		if (Font) { DrawText(FString::Printf(TEXT("Gold: %d"), PT->GetOfferGold()), FLinearColor(1.f, 0.85f, 0.3f, 1.f), MidX + 12.f, Y + 4.f, Font, 0.72f); }
	}

	// My bag (bottom) — click to add to the offer.
	float BagY = PanelY + PanelH - 96.f;
	if (Font) { DrawText(TEXT("Deine Tasche (klicken zum Anbieten):"), FLinearColor(0.7f, 0.7f, 0.75f, 1.f), PanelX + 12.f, BagY, Font, 0.66f); }
	BagY += 18.f;
	if (Inv)
	{
		const TArray<FName> Bag = Inv->GetBagItemIds();
		float BX = PanelX + 12.f;
		for (int32 i = 0; i < Bag.Num(); ++i)
		{
			const float W = 120.f;
			if (BX + W > PanelX + PanelW - 12.f) { BX = PanelX + 12.f; BagY += 20.f; }
			if (BagY > PanelY + PanelH - 40.f) { break; }
			DrawRect(FLinearColor(0.12f, 0.12f, 0.16f, 1.f), BX, BagY, W, 18.f);
			AddHitBox(FVector2D(BX, BagY), FVector2D(W, 18.f), FName(*FString::Printf(TEXT("trade_add_%d"), i)), true);
			if (Font) { DrawText(Inv->GetItemDef(Bag[i]).DisplayName.ToString(), FLinearColor::White, BX + 4.f, BagY, Font, 0.62f); }
			BX += W + 4.f;
		}
	}

	// Confirm / cancel.
	const float BY = PanelY + PanelH - 30.f;
	DrawRect(FLinearColor(0.15f, 0.35f, 0.2f, 1.f), MidX + 60.f, BY, 100.f, 24.f); AddHitBox(FVector2D(MidX + 60.f, BY), FVector2D(100.f, 24.f), FName(TEXT("trade_confirm")), true);
	DrawRect(FLinearColor(0.35f, 0.2f, 0.2f, 1.f), MidX + 168.f, BY, 100.f, 24.f); AddHitBox(FVector2D(MidX + 168.f, BY), FVector2D(100.f, 24.f), FName(TEXT("trade_cancel")), true);
	if (Font) { DrawText(TEXT("Bestaetigen"), FLinearColor::White, MidX + 66.f, BY + 4.f, Font, 0.66f); DrawText(TEXT("Abbrechen"), FLinearColor::White, MidX + 174.f, BY + 4.f, Font, 0.66f); }
}

void AMMOHUD::DrawAchievementsPanel(AMMOPlayerCharacter* Player)
{
	UMMOAchievementComponent* Ach = Player->GetAchievements();
	if (!Ach || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	const float PanelW = 480.f, PanelH = 320.f;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f;
	const float PanelY = (Canvas->ClipY - PanelH) * 0.4f;
	DrawPanel(FLinearColor(0.05f, 0.05f, 0.04f, 0.92f), PanelX, PanelY, PanelW, PanelH, TEXT("close_achievements"));
	if (Font)
	{
		DrawText(FString::Printf(TEXT("Erfolge & Titel   Kills: %d  Quests: %d  Duelle: %d"),
			Ach->GetTotalKills(), Ach->GetQuestsCompleted(), Ach->GetDuelsWon()),
			FLinearColor::White, PanelX + 12.f, PanelY + 8.f, Font, 0.9f);
	}
	const float ColX = PanelX + 12.f, RowW = PanelW - 24.f;
	float Y = PanelY + 40.f;
	for (int32 i = 0; i < (int32)EMMOAchievement::Count; ++i)
	{
		const EMMOAchievement A = (EMMOAchievement)i;
		const bool bHave = Ach->IsUnlocked(A);
		FText Name, Desc, Title;
		MMOGetAchievementInfo(A, Name, Desc, Title);
		DrawRect(bHave ? FLinearColor(0.1f, 0.14f, 0.1f, 1.f) : FLinearColor(0.1f, 0.1f, 0.12f, 1.f), ColX, Y, RowW, 40.f);
		if (Font)
		{
			DrawText(FString::Printf(TEXT("%s%s"), bHave ? TEXT("[X] ") : TEXT("[ ] "), *Name.ToString()),
				bHave ? FLinearColor(0.9f, 0.95f, 0.8f, 1.f) : FLinearColor(0.55f, 0.55f, 0.6f, 1.f), ColX + 6.f, Y + 3.f, Font, 0.78f);
			DrawText(Desc.ToString(), FLinearColor(0.6f, 0.6f, 0.65f, 1.f), ColX + 6.f, Y + 21.f, Font, 0.64f);
			// "Titel tragen" button for unlocked achievements.
			if (bHave)
			{
				const float BW = 100.f, BX = ColX + RowW - BW - 4.f;
				DrawRect(FLinearColor(0.2f, 0.25f, 0.4f, 1.f), BX, Y + 8.f, BW, 24.f);
				AddHitBox(FVector2D(BX, Y + 8.f), FVector2D(BW, 24.f), FName(*FString::Printf(TEXT("title_%d"), i)), true);
				DrawText(TEXT("Titel tragen"), FLinearColor::White, BX + 6.f, Y + 12.f, Font, 0.62f);
			}
		}
		Y += 44.f;
	}
}

void AMMOHUD::DrawDuelBanner(AMMOPlayerCharacter* Player)
{
	UMMODuelComponent* D = Player->GetDuel();
	if (!D || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (!Font)
	{
		return;
	}
	const float CX = Canvas->ClipX * 0.5f;
	if (!D->GetLastResult().IsEmpty())
	{
		DrawText(D->GetLastResult(), FLinearColor(1.f, 0.9f, 0.5f, 1.f), CX - 130.f, Canvas->ClipY * 0.32f, Font, 1.1f);
	}
	else if (D->IsDueling())
	{
		const FString Foe = D->GetOpponent() ? UnitLabel(D->GetOpponent()) : TEXT("?");
		DrawText(FString::Printf(TEXT("DUELL gegen %s"), *Foe), FLinearColor(1.f, 0.4f, 0.35f, 1.f), CX - 110.f, Canvas->ClipY * 0.18f, Font, 1.f);
	}
	else if (D->HasPendingChallenge())
	{
		DrawText(FString::Printf(TEXT("%s fordert dich zum Duell  -  [%s] annehmen"), *D->GetPendingChallengerName(), *KeyOf(EMMOCommand::PartyAccept)),
			FLinearColor(1.f, 0.6f, 0.4f, 1.f), CX - 200.f, Canvas->ClipY * 0.24f, Font, 0.9f);
	}
}

void AMMOHUD::DrawAchievementToast(AMMOPlayerCharacter* Player)
{
	UMMOAchievementComponent* Ach = Player->GetAchievements();
	if (!Ach || !Canvas)
	{
		return;
	}
	const FText Toast = Ach->GetToast();
	if (Toast.IsEmpty())
	{
		return;
	}
	if (UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr)
	{
		DrawRect(FLinearColor(0.1f, 0.1f, 0.05f, 0.8f), Canvas->ClipX - 340.f, 40.f, 320.f, 30.f);
		DrawText(Toast.ToString(), FLinearColor(1.f, 0.9f, 0.4f, 1.f), Canvas->ClipX - 330.f, 46.f, Font, 0.9f);
	}
}

void AMMOHUD::DrawTalentPanel(AMMOPlayerCharacter* Player)
{
	UMMOTalentComponent* T = Player->GetTalents();
	if (!T || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	const float PanelW = 460.f, PanelH = 360.f;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f;
	const float PanelY = (Canvas->ClipY - PanelH) * 0.38f;
	DrawPanel(FLinearColor(0.04f, 0.03f, 0.06f, 0.92f), PanelX, PanelY, PanelW, PanelH, TEXT("close_talents"));
	if (Font)
	{
		DrawText(FString::Printf(TEXT("Talente   Punkte: %d"), T->GetAvailablePoints()),
			FLinearColor::White, PanelX + 12.f, PanelY + 8.f, Font, 1.f);
	}

	const float RowH = 40.f, RowW = PanelW - 24.f, ColX = PanelX + 12.f;
	float Y = PanelY + 40.f;
	for (int32 i = 0; i < (int32)EMMOTalent::Count; ++i)
	{
		const EMMOTalent Talent = (EMMOTalent)i;
		const int32 Rank = T->GetRank(Talent);
		const bool bCan = T->CanInvest(Talent);
		DrawRect(FLinearColor(0.1f, 0.1f, 0.14f, 1.f), ColX, Y, RowW, RowH - 4.f);
		if (Font)
		{
			DrawText(FString::Printf(TEXT("%s  [%d/%d]"), *MMOGetTalentName(Talent).ToString(), Rank, T->MaxRankPerTalent),
				FLinearColor::White, ColX + 6.f, Y + 3.f, Font, 0.82f);
			DrawText(MMOGetTalentDesc(Talent).ToString(), FLinearColor(0.65f, 0.65f, 0.7f, 1.f), ColX + 6.f, Y + 20.f, Font, 0.66f);

			const float BtnW = 40.f, BtnX = ColX + RowW - BtnW - 4.f;
			DrawRect(bCan ? FLinearColor(0.2f, 0.4f, 0.2f, 1.f) : FLinearColor(0.2f, 0.2f, 0.2f, 1.f), BtnX, Y + 6.f, BtnW, 26.f);
			if (bCan)
			{
				AddHitBox(FVector2D(BtnX, Y + 6.f), FVector2D(BtnW, 26.f), FName(*FString::Printf(TEXT("talent_%d"), i)), true);
			}
			DrawText(TEXT("+"), FLinearColor::White, BtnX + 16.f, Y + 10.f, Font, 1.f);
		}
		Y += RowH;
	}
	// Reset button.
	if (Font)
	{
		DrawRect(FLinearColor(0.35f, 0.2f, 0.2f, 1.f), ColX, Y + 4.f, 120.f, 24.f);
		AddHitBox(FVector2D(ColX, Y + 4.f), FVector2D(120.f, 24.f), FName(TEXT("talent_reset")), true);
		DrawText(TEXT("Zuruecksetzen"), FLinearColor::White, ColX + 8.f, Y + 8.f, Font, 0.72f);
	}

	// --- Presets / specs ---
	float SY = Y + 36.f;
	if (Font)
	{
		DrawText(TEXT("Presets:"), FLinearColor(0.7f, 0.7f, 0.8f, 1.f), ColX, SY, Font, 0.72f);
	}
	SY += 20.f;
	for (int32 s = 0; s < T->NumSpecSlots; ++s)
	{
		const bool bSet = T->IsSpecSlotSet(s);
		const float RY = SY + s * 26.f;
		if (Font)
		{
			DrawText(FString::Printf(TEXT("Spec %d%s"), s + 1, bSet ? TEXT("") : TEXT("  (leer)")),
				bSet ? FLinearColor::White : FLinearColor(0.5f, 0.5f, 0.5f, 1.f), ColX, RY + 3.f, Font, 0.72f);
		}
		// Save button (always) + Apply button (only if the slot holds a build).
		const float SaveX = ColX + 150.f, ApplyX = ColX + 250.f, BW = 90.f;
		DrawRect(FLinearColor(0.15f, 0.25f, 0.35f, 1.f), SaveX, RY, BW, 22.f);
		AddHitBox(FVector2D(SaveX, RY), FVector2D(BW, 22.f), FName(*FString::Printf(TEXT("spec_save_%d"), s)), true);
		if (Font) { DrawText(TEXT("Speichern"), FLinearColor::White, SaveX + 8.f, RY + 3.f, Font, 0.66f); }
		if (bSet)
		{
			DrawRect(FLinearColor(0.15f, 0.35f, 0.2f, 1.f), ApplyX, RY, BW, 22.f);
			AddHitBox(FVector2D(ApplyX, RY), FVector2D(BW, 22.f), FName(*FString::Printf(TEXT("spec_apply_%d"), s)), true);
			if (Font) { DrawText(TEXT("Anwenden"), FLinearColor::White, ApplyX + 8.f, RY + 3.f, Font, 0.66f); }
		}
	}
}

void AMMOHUD::DrawPartyFrames(AMMOPlayerCharacter* Player)
{
	UMMOPartyComponent* Party = Player->GetParty();
	if (!Party || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	// Incoming invite prompt.
	if (Party->HasPendingInvite() && Font)
	{
		DrawText(FString::Printf(TEXT("%s laedt dich in die Gruppe ein  -  [%s] annehmen"), *Party->GetPendingInviterName(), *KeyOf(EMMOCommand::PartyAccept)),
			FLinearColor(0.7f, 1.f, 0.7f, 1.f), Canvas->ClipX * 0.5f - 200.f, Canvas->ClipY * 0.28f, Font, 0.9f);
	}

	if (!Party->IsInParty())
	{
		return;
	}
	// Party frames down the left side (skip self — own vitals are bottom-left).
	float Y = 120.f;
	const float FrameW = 190.f, FrameX = 16.f;
	for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
	{
		if (!Member || Member == Player || !Member->Attributes)
		{
			continue;
		}
		const float H = Member->Attributes->GetHealth();
		const float MaxH = FMath::Max(1.f, Member->Attributes->GetMaxHealth());
		const float M = Member->Attributes->GetMana();
		const float MaxM = FMath::Max(1.f, Member->Attributes->GetMaxMana());
		const int32 Lvl = Member->GetProgression() ? Member->GetProgression()->Level : 1;
		const FString Name = (Member->GetPlayerState() && !Member->GetPlayerState()->GetPlayerName().IsEmpty())
			? Member->GetPlayerState()->GetPlayerName() : Member->GetName();

		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.55f), FrameX, Y, FrameW, 46.f);
		DrawValueBar(FrameX + 4.f, Y + 20.f, FrameW - 8.f, 8.f, H / MaxH, FLinearColor(0.2f, 0.8f, 0.25f, 1.f));
		DrawValueBar(FrameX + 4.f, Y + 31.f, FrameW - 8.f, 6.f, M / MaxM, FLinearColor(0.2f, 0.4f, 0.95f, 1.f));
		if (Font)
		{
			// Append the member's worn title, if any.
			FString TitleStr;
			if (Member->GetAchievements() && !Member->GetAchievements()->GetActiveTitle().IsEmpty())
			{
				TitleStr = FString::Printf(TEXT(" %s"), *Member->GetAchievements()->GetActiveTitle().ToString());
			}
			DrawText(FString::Printf(TEXT("%s%s  (Lvl %d)"), *Name, *TitleStr, Lvl), FLinearColor::White, FrameX + 6.f, Y + 3.f, Font, 0.72f);
		}
		Y += 54.f;
	}
	// Leader controls: loot-mode toggle + reminders.
	if (Party->IsLeader())
	{
		const bool bRR = Party->GetLootMode() == EMMOLootMode::RoundRobin;
		DrawRect(FLinearColor(0.15f, 0.15f, 0.2f, 1.f), FrameX, Y, 175.f, 22.f);
		AddHitBox(FVector2D(FrameX, Y), FVector2D(175.f, 22.f), FName(TEXT("loot_mode")), true);
		if (Font)
		{
			DrawText(FString::Printf(TEXT("Beute: %s"), bRR ? TEXT("Reihum") : TEXT("Jeder-fuer-sich")),
				FLinearColor(0.8f, 0.8f, 0.6f, 1.f), FrameX + 6.f, Y + 3.f, Font, 0.66f);
		}
		if (Font)
		{
			DrawText(FString::Printf(TEXT("[%s] einladen  [%s] verlassen"), *KeyOf(EMMOCommand::PartyInvite), *KeyOf(EMMOCommand::PartyLeave)), FLinearColor(0.6f, 0.6f, 0.7f, 1.f), FrameX, Y + 26.f, Font, 0.62f);
		}
	}
	else if (Font)
	{
		DrawText(FString::Printf(TEXT("[%s] Gruppe verlassen"), *KeyOf(EMMOCommand::PartyLeave)), FLinearColor(0.6f, 0.6f, 0.7f, 1.f), FrameX, Y + 2.f, Font, 0.62f);
	}
}

void AMMOHUD::DrawQuestMarkers(AMMOPlayerCharacter* Player)
{
	UMMOQuestComponent* Q = Player->GetQuests();
	if (!Q || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;
	const float CX = Canvas->ClipX * 0.5f, CY = Canvas->ClipY * 0.5f;
	const float Margin = 42.f;
	const int32 N = Q->GetActiveQuestCount();
	for (int32 i = 0; i < N; ++i)
	{
		const FMMOActiveQuest AQ = Q->GetActiveQuestAt(i);
		if (AQ.State == EMMOQuestState::Completed)
		{
			continue;
		}
		AActor* Target = Q->GetQuestMarkerTarget(AQ);
		if (!Target)
		{
			continue; // Kill/Collect have no fixed location
		}
		const bool bReady = AQ.State == EMMOQuestState::ReadyToTurnIn;
		const FLinearColor Col = bReady ? FLinearColor(1.f, 0.85f, 0.3f, 1.f) : FLinearColor(0.5f, 0.8f, 1.f, 1.f);
		const float DistM = FVector::Dist(Player->GetActorLocation(), Target->GetActorLocation()) / 100.f;

		const FVector Screen = Project(Target->GetActorLocation() + FVector(0.f, 0.f, 150.f));
		const bool bBehind = Screen.Z <= 0.f;
		const bool bOnScreen = !bBehind && Screen.X >= Margin && Screen.X <= Canvas->ClipX - Margin
			&& Screen.Y >= Margin && Screen.Y <= Canvas->ClipY - Margin;

		if (bOnScreen)
		{
			DrawRect(Col, Screen.X - 6.f, Screen.Y - 6.f, 12.f, 12.f);
			if (Font)
			{
				DrawText(FString::Printf(TEXT("%s%s"), bReady ? TEXT("! ") : TEXT(""), *Q->GetQuestTitle(AQ.QuestId).ToString()),
					Col, Screen.X + 10.f, Screen.Y - 8.f, Font, 1.f);
				DrawText(FString::Printf(TEXT("%.0f m"), DistM), Col, Screen.X + 10.f, Screen.Y + 6.f, Font, 1.f);
			}
		}
		else
		{
			// Clamp to the screen edge in the target's direction — a simple compass.
			FVector2D Dir(Screen.X - CX, Screen.Y - CY);
			if (bBehind) { Dir = -Dir; }
			if (Dir.IsNearlyZero()) { Dir = FVector2D(0.f, -1.f); }
			Dir.Normalize();
			const float HalfW = CX - Margin, HalfH = CY - Margin;
			float Scale = TNumericLimits<float>::Max();
			if (FMath::Abs(Dir.X) > KINDA_SMALL_NUMBER) { Scale = FMath::Min(Scale, HalfW / FMath::Abs(Dir.X)); }
			if (FMath::Abs(Dir.Y) > KINDA_SMALL_NUMBER) { Scale = FMath::Min(Scale, HalfH / FMath::Abs(Dir.Y)); }
			const float EX = CX + Dir.X * Scale, EY = CY + Dir.Y * Scale;
			DrawRect(Col, EX - 8.f, EY - 8.f, 16.f, 16.f);
			if (Font)
			{
				DrawText(FString::Printf(TEXT("%.0f m"), DistM), Col, EX + 10.f, EY - 6.f, Font, 1.f);
			}
		}
	}
}

void AMMOHUD::DrawQuestLogPanel(AMMOPlayerCharacter* Player)
{
	UMMOQuestComponent* Q = Player->GetQuests();
	if (!Q || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	const float PanelW = 460.f, PanelH = 420.f;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f - 320.f; // sits left of the store
	const float PanelY = (Canvas->ClipY - PanelH) * 0.35f;
	DrawPanel(FLinearColor(0.03f, 0.05f, 0.04f, 0.92f), PanelX, PanelY, PanelW, PanelH, TEXT("close_quests"));
	if (Font)
	{
		DrawText(TEXT("Questlog"), FLinearColor::White, PanelX + 12.f, PanelY + 8.f, Font, 1.f);
	}

	const float ColX = PanelX + 12.f, RowW = PanelW - 24.f;
	float Y = PanelY + 40.f;

	// --- Active quests ---
	if (Font) { DrawText(TEXT("Aktiv"), FLinearColor(0.7f, 0.9f, 0.7f, 1.f), ColX, Y, Font, 0.8f); }
	Y += 20.f;
	const int32 ActiveN = Q->GetActiveQuestCount();
	if (ActiveN == 0 && Font)
	{
		DrawText(TEXT("- keine aktiven Quests -"), FLinearColor(0.5f, 0.5f, 0.5f, 1.f), ColX + 6.f, Y, Font, 0.75f);
		Y += 20.f;
	}
	for (int32 i = 0; i < ActiveN && Y < PanelY + PanelH - 90.f; ++i)
	{
		const FMMOActiveQuest AQ = Q->GetActiveQuestAt(i);
		const FMMOQuestDef Def = Q->GetQuestDef(AQ.QuestId);
		const bool bTalk = Def.Objective.Type == EMMOObjectiveType::TalkTo;
		const int32 Goal = bTalk ? 1 : FMath::Max(1, Def.Objective.Count);
		const bool bReady = AQ.State == EMMOQuestState::ReadyToTurnIn || AQ.State == EMMOQuestState::Completed;
		const bool bChoice = Def.RewardItemChoices.Num() > 0;
		const bool bAtGiver = Player->GetCurrentVendor() != nullptr;
		// Ready quests with a reward choice need a second row for the choice buttons.
		const float RowH = (AQ.State == EMMOQuestState::ReadyToTurnIn && bAtGiver && bChoice) ? 66.f : 40.f;

		DrawRect(FLinearColor(0.08f, 0.1f, 0.08f, 1.f), ColX, Y, RowW, RowH);
		if (Font)
		{
			DrawText(Q->GetQuestTitle(AQ.QuestId).ToString(),
				AQ.State == EMMOQuestState::Completed ? FLinearColor(0.5f, 0.5f, 0.5f, 1.f) : FLinearColor::White,
				ColX + 6.f, Y + 3.f, Font, 0.8f);

			const TCHAR* Verb = bTalk ? TEXT("Aufsuchen") : (Def.Objective.Type == EMMOObjectiveType::Collect ? TEXT("Gesammelt") : TEXT("Erlegt"));
			const FString Status = (AQ.State == EMMOQuestState::Completed) ? TEXT("erledigt")
				: FString::Printf(TEXT("%s: %d / %d"), Verb, AQ.Progress, Goal);
			DrawText(Status, bReady ? FLinearColor(0.4f, 0.9f, 0.4f, 1.f) : FLinearColor(0.9f, 0.85f, 0.5f, 1.f),
				ColX + 6.f, Y + 21.f, Font, 0.72f);

			if (AQ.State == EMMOQuestState::ReadyToTurnIn && bAtGiver)
			{
				if (!bChoice)
				{
					const float BtnW = 90.f, BtnX = ColX + RowW - BtnW - 4.f;
					DrawRect(FLinearColor(0.15f, 0.35f, 0.15f, 1.f), BtnX, Y + 8.f, BtnW, 24.f);
					AddHitBox(FVector2D(BtnX, Y + 8.f), FVector2D(BtnW, 24.f),
						FName(*FString::Printf(TEXT("turnin_%s"), *AQ.QuestId.ToString())), true);
					DrawText(TEXT("Abgeben"), FLinearColor::White, BtnX + 10.f, Y + 12.f, Font, 0.72f);
				}
				else
				{
					// One button per reward choice: "qc<index>_<questid>".
					DrawText(TEXT("Belohnung waehlen:"), FLinearColor(0.8f, 0.8f, 0.6f, 1.f), ColX + 6.f, Y + 38.f, Font, 0.68f);
					float BX = ColX + 150.f;
					for (int32 c = 0; c < Def.RewardItemChoices.Num(); ++c)
					{
						const FMMOItemDef ItemDef = Player->GetInventory() ? Player->GetInventory()->GetItemDef(Def.RewardItemChoices[c]) : FMMOItemDef();
						const float BtnW = 130.f;
						if (BX + BtnW > ColX + RowW) { break; }
						DrawRect(FLinearColor(0.15f, 0.3f, 0.35f, 1.f), BX, Y + 36.f, BtnW, 22.f);
						AddHitBox(FVector2D(BX, Y + 36.f), FVector2D(BtnW, 22.f),
							FName(*FString::Printf(TEXT("qc%d_%s"), c, *AQ.QuestId.ToString())), true);
						DrawText(ItemDef.DisplayName.ToString(), MMOGetRarityColor(ItemDef.Rarity), BX + 6.f, Y + 39.f, Font, 0.66f);
						BX += BtnW + 6.f;
					}
				}
			}
		}
		Y += RowH + 6.f;
	}

	// --- Offered by the vendor in range ---
	if (const AMMOVendor* Vendor = Player->GetCurrentVendor())
	{
		Y += 6.f;
		if (Font) { DrawText(TEXT("Angeboten"), FLinearColor(0.7f, 0.8f, 1.f, 1.f), ColX, Y, Font, 0.8f); }
		Y += 20.f;
		for (const FName QuestId : Vendor->GetQuestsForOffer())
		{
			if (Y >= PanelY + PanelH - 30.f) { break; }
			// Hide quests already held/completed AND those whose prerequisite isn't done yet.
			if (!Q->IsQuestAvailable(QuestId)) { continue; }
			const FMMOQuestDef Def = Q->GetQuestDef(QuestId);
			if (!Def.IsValid()) { continue; }

			DrawRect(FLinearColor(0.08f, 0.09f, 0.12f, 1.f), ColX, Y, RowW, 26.f);
			AddHitBox(FVector2D(ColX, Y), FVector2D(RowW, 26.f),
				FName(*FString::Printf(TEXT("accept_%s"), *QuestId.ToString())), true);
			if (Font)
			{
				DrawText(Q->GetQuestTitle(QuestId).ToString(), FLinearColor(0.9f, 0.9f, 0.95f, 1.f), ColX + 6.f, Y + 4.f, Font, 0.78f);
				DrawText(TEXT("[Annehmen]"), FLinearColor(0.6f, 0.8f, 1.f, 1.f), ColX + RowW - 90.f, Y + 4.f, Font, 0.72f);
			}
			Y += 30.f;
		}
	}
}

void AMMOHUD::NotifyHitBoxBeginCursorOver(FName BoxName)
{
	Super::NotifyHitBoxBeginCursorOver(BoxName);
	if (BoxName == TEXT("panel")) { bOverPanel = true; } // lies behind the buttons of its window
	else { HoveredBox = BoxName; }
}

void AMMOHUD::NotifyHitBoxEndCursorOver(FName BoxName)
{
	Super::NotifyHitBoxEndCursorOver(BoxName);
	if (BoxName == TEXT("panel")) { bOverPanel = false; }
	else if (HoveredBox == BoxName) { HoveredBox = NAME_None; }
}

void AMMOHUD::DrawInventoryPanel(AMMOPlayerCharacter* Player)
{
	UMMOInventoryComponent* Inv = Player->GetInventory();
	if (!Inv || !Canvas)
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	const float PanelW = 520.f, PanelH = 360.f;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f;
	const float PanelY = (Canvas->ClipY - PanelH) * 0.4f;
	DrawPanel(FLinearColor(0.03f, 0.03f, 0.05f, 0.92f), PanelX, PanelY, PanelW, PanelH, TEXT("close_inventory"));
	if (Font)
	{
		DrawText(TEXT("Inventar"), FLinearColor::White, PanelX + 12.f, PanelY + 8.f, Font, 1.f);
	}

	// --- Equipment slots (left column) ---
	const float RowH = 34.f, RowW = 240.f, ColX = PanelX + 12.f;
	float RowY = PanelY + 44.f;
	for (int32 s = 0; s <= (int32)EMMOEquipSlot::Belt; ++s)
	{
		const EMMOEquipSlot Slot = (EMMOEquipSlot)s;
		const FName Id = Inv->GetEquippedId(Slot);
		const bool bFilled = !Id.IsNone();

		DrawRect(bFilled ? FLinearColor(0.15f, 0.18f, 0.12f, 1.f) : FLinearColor(0.1f, 0.1f, 0.12f, 1.f), ColX, RowY, RowW, RowH - 4.f);
		AddHitBox(FVector2D(ColX, RowY), FVector2D(RowW, RowH - 4.f), FName(*FString::Printf(TEXT("equip_%d"), s)), true);

		if (Font)
		{
			const FMMOItemDef Def = bFilled ? Inv->GetItemDef(Id) : FMMOItemDef();
			const FString ItemName = bFilled ? Def.DisplayName.ToString() : TEXT("- leer -");
			const FLinearColor NameColor = bFilled ? MMOGetRarityColor(Def.Rarity) : FLinearColor(0.5f, 0.5f, 0.5f, 1.f);
			// Slot label stays neutral; only the item name takes the rarity colour.
			DrawText(FString::Printf(TEXT("%s:"), SlotLabel(Slot)), FLinearColor(0.7f, 0.7f, 0.72f, 1.f), ColX + 6.f, RowY + 4.f, Font, 0.85f);
			DrawText(ItemName, NameColor, ColX + 110.f, RowY + 4.f, Font, 0.85f);
		}
		RowY += RowH;
	}

	// --- Bag grid (right column) ---
	const TArray<FName> Bag = Inv->GetBagItemIds();
	const float BagX = PanelX + 270.f;
	const float CellW = 230.f, CellH = 24.f;
	float BagY = PanelY + 44.f;
	if (Font)
	{
		DrawText(FString::Printf(TEXT("Tasche %d/%d"), Inv->GetBagCount(), Inv->GetBagCapacity()),
			FLinearColor(1.f, 0.9f, 0.6f, 1.f), BagX, BagY - 20.f, Font, 0.85f);
	}
	for (int32 i = 0; i < Bag.Num() && BagY < PanelY + PanelH - CellH; ++i)
	{
		DrawRect(FLinearColor(0.1f, 0.1f, 0.14f, 1.f), BagX, BagY, CellW, CellH - 3.f);
		AddHitBox(FVector2D(BagX, BagY), FVector2D(CellW, CellH - 3.f), FName(*FString::Printf(TEXT("bag_%d"), i)), true);
		if (Font)
		{
			const FMMOItemDef Def = Inv->GetItemDef(Bag[i]);
			DrawText(Def.DisplayName.ToString(), MMOGetRarityColor(Def.Rarity), BagX + 6.f, BagY + 3.f, Font, 0.8f);
		}
		BagY += CellH;
	}
}

void AMMOHUD::NotifyHitBoxClick(FName BoxName)
{
	Super::NotifyHitBoxClick(BoxName);

	AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	UMMOInventoryComponent* Inv = Player ? Player->GetInventory() : nullptr;
	AMMOPlayerController* PC = GetMMOController();
	if (!Inv || !PC)
	{
		return;
	}

	FMMOControls& Controls = FMMOControls::Get();
	const FString Name = BoxName.ToString();
	if (Name.StartsWith(TEXT("cmd_")))
	{
		Menu = EMenu::None;
		PC->RunCommand(EMMOCommand(FCString::Atoi(*Name.RightChop(4))));
		return;
	}
	if (Name.StartsWith(TEXT("bind_"))) { PC->WaitForKey(EMMOCommand(FCString::Atoi(*Name.RightChop(5)))); return; }
	if (Name.StartsWith(TEXT("ability_"))) { Player->ActivateAbilitySlot(FCString::Atoi(*Name.RightChop(8))); return; }
	if (Name == TEXT("menu_toggle"))   { ToggleMenu(); return; }
	if (Name == TEXT("menu_controls")) { Menu = EMenu::Controls; return; }
	if (Name == TEXT("menu_back"))     { Menu = EMenu::Main; PC->WaitForKey(EMMOCommand::Count); return; }
	if (Name == TEXT("menu_quit"))     { UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false); return; }
	if (Name == TEXT("ctl_invertx"))   { Controls.bInvertX = !Controls.bInvertX; Controls.Save(); return; }
	if (Name == TEXT("ctl_inverty"))   { Controls.bInvertY = !Controls.bInvertY; Controls.Save(); return; }
	if (Name == TEXT("ctl_slower") || Name == TEXT("ctl_faster"))
	{
		Controls.Sensitivity = FMath::Clamp(Controls.Sensitivity + (Name == TEXT("ctl_faster") ? 0.1f : -0.1f), 0.1f, 5.f);
		Controls.Save();
		return;
	}
	if (Name == TEXT("ctl_reset"))          { Controls.ResetToDefaults(); return; }
	if (Name == TEXT("close_inventory"))    { bInventoryOpen = false; return; }
	if (Name == TEXT("close_store"))        { bStoreOpen = false; return; }
	if (Name == TEXT("close_quests"))       { bQuestLogOpen = false; return; }
	if (Name == TEXT("close_talents"))      { bTalentsOpen = false; return; }
	if (Name == TEXT("close_achievements")) { bAchievementsOpen = false; return; }
	if (Name == TEXT("close_guild"))        { bGuildOpen = false; return; }
	if (Name.StartsWith(TEXT("equip_")))
	{
		const int32 SlotIdx = FCString::Atoi(*Name.RightChop(6));
		Inv->Server_UnequipSlot((EMMOEquipSlot)SlotIdx); // click an equipped slot -> unequip to bag
	}
	else if (Name.StartsWith(TEXT("bag_")))
	{
		const int32 BagIdx = FCString::Atoi(*Name.RightChop(4));
		Inv->Server_EquipFromBag(BagIdx); // click a bag item -> equip it
	}
	else if (Name.StartsWith(TEXT("buy_")))
	{
		const int32 SaleIdx = FCString::Atoi(*Name.RightChop(4));
		if (const AMMOVendor* Vendor = Player->GetCurrentVendor())
		{
			if (Vendor->GetItemsForSale().IsValidIndex(SaleIdx))
			{
				Inv->Server_BuyItem(Vendor->GetItemsForSale()[SaleIdx]); // click a store item -> buy it
			}
		}
	}
	else if (Name.StartsWith(TEXT("sell_")))
	{
		Inv->Server_SellBagItem(FCString::Atoi(*Name.RightChop(5))); // click a bag item in the store -> sell it
	}
	else if (Name.StartsWith(TEXT("buypotion_")))
	{
		Inv->Server_BuyPotion(FCString::Atoi(*Name.RightChop(10)) == 0); // 0 = heal, 1 = mana
	}
	else if (Name.StartsWith(TEXT("accept_")))
	{
		if (UMMOQuestComponent* Q = Player->GetQuests())
		{
			Q->Server_AcceptQuest(FName(*Name.RightChop(7)));
		}
	}
	else if (Name.StartsWith(TEXT("turnin_")))
	{
		if (UMMOQuestComponent* Q = Player->GetQuests())
		{
			Q->Server_TurnInQuest(FName(*Name.RightChop(7)), -1); // single fixed reward
		}
	}
	else if (Name == TEXT("talent_reset"))
	{
		if (UMMOTalentComponent* T = Player->GetTalents()) { T->Server_ResetTalents(); }
	}
	else if (Name.StartsWith(TEXT("spec_save_")))
	{
		if (UMMOTalentComponent* T = Player->GetTalents()) { T->Server_SaveSpecToSlot(FCString::Atoi(*Name.RightChop(10))); }
	}
	else if (Name.StartsWith(TEXT("spec_apply_")))
	{
		if (UMMOTalentComponent* T = Player->GetTalents()) { T->Server_ApplySpecSlot(FCString::Atoi(*Name.RightChop(11))); }
	}
	else if (Name.StartsWith(TEXT("talent_")))
	{
		if (UMMOTalentComponent* T = Player->GetTalents())
		{
			T->Server_InvestTalent((EMMOTalent)FCString::Atoi(*Name.RightChop(7)));
		}
	}
	else if (Name.StartsWith(TEXT("title_")))
	{
		if (UMMOAchievementComponent* Ach = Player->GetAchievements())
		{
			Ach->Server_SetActiveTitle((EMMOAchievement)FCString::Atoi(*Name.RightChop(6)));
		}
	}
	else if (Name == TEXT("loot_mode"))
	{
		if (UMMOPartyComponent* Pa = Player->GetParty())
		{
			Pa->Server_SetLootMode(Pa->GetLootMode() == EMMOLootMode::RoundRobin ? EMMOLootMode::FreeForAll : EMMOLootMode::RoundRobin);
		}
	}
	else if (Name.StartsWith(TEXT("guild_")))
	{
		if (UMMOGuildComponent* G = Player->GetGuild())
		{
			const FString Sub = Name.RightChop(6);
			if (Sub == TEXT("create"))
			{
				const FString Nm = FString::Printf(TEXT("Gilde von %s"),
					(Player->GetPlayerState() && !Player->GetPlayerState()->GetPlayerName().IsEmpty()) ? *Player->GetPlayerState()->GetPlayerName() : *Player->GetName());
				G->Server_CreateGuild(Nm);
			}
			else if (Sub == TEXT("invite"))  { G->Server_InviteNearest(); }
			else if (Sub == TEXT("promote")) { G->Server_PromoteNearest(); }
			else if (Sub == TEXT("leave"))   { G->Server_LeaveGuild(); }
		}
	}
	else if (Name.StartsWith(TEXT("trade_")))
	{
		if (UMMOTradeComponent* Tr = Player->GetTrade())
		{
			const FString Sub = Name.RightChop(6);
			if (Sub.StartsWith(TEXT("add_")))         { Tr->Server_AddOfferItem(FCString::Atoi(*Sub.RightChop(4))); }
			else if (Sub.StartsWith(TEXT("remove_"))) { Tr->Server_RemoveOfferItem(FCString::Atoi(*Sub.RightChop(7))); }
			else if (Sub == TEXT("gold_plus"))        { Tr->Server_SetOfferGold(Tr->GetOfferGold() + 10); }
			else if (Sub == TEXT("gold_minus"))       { Tr->Server_SetOfferGold(FMath::Max(0, Tr->GetOfferGold() - 10)); }
			else if (Sub == TEXT("confirm"))          { Tr->Server_ConfirmTrade(); }
			else if (Sub == TEXT("cancel"))           { Tr->Server_CancelTrade(); }
		}
	}
	else if (Name.StartsWith(TEXT("qc")))
	{
		// "qc<index>_<questid>" — turn in choosing reward index.
		const FString Rest = Name.RightChop(2);
		int32 Underscore = INDEX_NONE;
		if (Rest.FindChar(TEXT('_'), Underscore) && Underscore > 0)
		{
			const int32 Choice = FCString::Atoi(*Rest.Left(Underscore));
			const FName QuestId(*Rest.RightChop(Underscore + 1));
			if (UMMOQuestComponent* Q = Player->GetQuests())
			{
				Q->Server_TurnInQuest(QuestId, Choice);
			}
		}
	}
}

bool AMMOHUD::ResolveBoxItem(FName BoxName, AMMOPlayerCharacter* Player, FMMOItemDef& OutItem, bool& bOutIsStore) const
{
	bOutIsStore = false;
	UMMOInventoryComponent* Inv = Player ? Player->GetInventory() : nullptr;
	if (!Inv || BoxName.IsNone())
	{
		return false;
	}
	const FString Name = BoxName.ToString();
	FName Id = NAME_None;
	if (Name.StartsWith(TEXT("equip_")))
	{
		Id = Inv->GetEquippedId((EMMOEquipSlot)FCString::Atoi(*Name.RightChop(6)));
	}
	else if (Name.StartsWith(TEXT("bag_")))
	{
		const TArray<FName> Bag = Inv->GetBagItemIds();
		const int32 Idx = FCString::Atoi(*Name.RightChop(4));
		Id = Bag.IsValidIndex(Idx) ? Bag[Idx] : NAME_None;
	}
	else if (Name.StartsWith(TEXT("sell_")))
	{
		const TArray<FName> Bag = Inv->GetBagItemIds();
		const int32 Idx = FCString::Atoi(*Name.RightChop(5));
		Id = Bag.IsValidIndex(Idx) ? Bag[Idx] : NAME_None;
	}
	else if (Name.StartsWith(TEXT("buy_")))
	{
		bOutIsStore = true;
		if (const AMMOVendor* Vendor = Player->GetCurrentVendor())
		{
			const int32 Idx = FCString::Atoi(*Name.RightChop(4));
			Id = Vendor->GetItemsForSale().IsValidIndex(Idx) ? Vendor->GetItemsForSale()[Idx] : NAME_None;
		}
	}
	if (Id.IsNone())
	{
		return false;
	}
	OutItem = Inv->GetItemDef(Id);
	return OutItem.IsValid();
}

void AMMOHUD::DrawItemTooltip(AMMOPlayerCharacter* Player)
{
	FMMOItemDef Item;
	bool bIsStore = false;
	if (!ResolveBoxItem(HoveredBox, Player, Item, bIsStore))
	{
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (!Font || !Canvas)
	{
		return;
	}

	float MX = 0.f, MY = 0.f;
	if (APlayerController* PC = GetOwningPlayerController())
	{
		PC->GetMousePosition(MX, MY);
	}

	// Level gate check for a red "requires level" line.
	int32 PlayerLevel = 1;
	if (const UMMOProgressionComponent* Prog = Player->GetProgression()) { PlayerLevel = Prog->Level; }
	const bool bLevelLocked = Item.RequiredLevel > PlayerLevel;

	// Build the lines first so the box can size to them. Each line carries its own colour.
	TArray<TPair<FString, FLinearColor>> Lines;
	const FLinearColor Neutral(0.82f, 0.82f, 0.85f, 1.f);
	Lines.Add({ Item.DisplayName.ToString(), MMOGetRarityColor(Item.Rarity) });
	Lines.Add({ FString::Printf(TEXT("%s  |  %s"), *MMOGetRarityName(Item.Rarity).ToString(), SlotLabel(Item.Slot)), Neutral });
	if (Item.BonusHealth != 0.f) { Lines.Add({ FString::Printf(TEXT("+%.0f Leben"), Item.BonusHealth), Neutral }); }
	if (Item.BonusMana != 0.f)   { Lines.Add({ FString::Printf(TEXT("+%.0f Mana"), Item.BonusMana), Neutral }); }
	if (Item.ExtraBagSlots != 0) { Lines.Add({ FString::Printf(TEXT("+%d Taschenplaetze"), Item.ExtraBagSlots), Neutral }); }
	if (Item.RequiredLevel > 1)
	{
		Lines.Add({ FString::Printf(TEXT("Benoetigt Level %d"), Item.RequiredLevel),
			bLevelLocked ? FLinearColor(0.95f, 0.25f, 0.2f, 1.f) : FLinearColor(0.5f, 0.75f, 0.5f, 1.f) });
	}
	if (bIsStore) { Lines.Add({ FString::Printf(TEXT("Preis: %d Gold"), FMath::Max(0, Item.Price)), FLinearColor(1.f, 0.85f, 0.3f, 1.f) }); }

	const float LineH = 18.f, PadX = 10.f, PadY = 8.f, BoxW = 260.f;
	const float BoxH = PadY * 2.f + Lines.Num() * LineH;
	// Keep the tooltip on screen (flip left/up near the edges).
	float BX = MX + 18.f, BY = MY + 8.f;
	if (BX + BoxW > Canvas->ClipX) { BX = MX - BoxW - 8.f; }
	if (BY + BoxH > Canvas->ClipY) { BY = Canvas->ClipY - BoxH - 4.f; }

	DrawRect(FLinearColor(0.02f, 0.02f, 0.03f, 0.94f), BX, BY, BoxW, BoxH);
	// Rarity-coloured border strip on the left edge.
	DrawRect(MMOGetRarityColor(Item.Rarity), BX, BY, 4.f, BoxH);

	float LY = BY + PadY;
	for (int32 i = 0; i < Lines.Num(); ++i)
	{
		DrawText(Lines[i].Key, Lines[i].Value, BX + PadX, LY, Font, i == 0 ? 0.95f : 0.82f);
		LY += LineH;
	}
}

void AMMOHUD::DrawVendorPrompt(AMMOPlayerCharacter* Player)
{
	// What the interact key would do right now.
	const AActor* Thing = Canvas ? Player->FindInteractable() : nullptr;
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (!Thing || !Font)
	{
		return;
	}
	FString Msg;
	FLinearColor Color(1.f, 0.9f, 0.5f, 1.f);
	if (const AMMOMount* Mount = Cast<AMMOMount>(Thing))
	{
		if (Player->GetMount() != Mount)
		{
			Msg = FString::Printf(TEXT("[%s] %s: %s"), *KeyOf(EMMOCommand::Interact), *Mount->DisplayName.ToString(), Mount->GetRider(0) ? TEXT("mitfahren") : TEXT("aufsteigen"));
		}
		else if (Mount->bCanFly && !Player->IsPassenger())
		{
			Msg = FString::Printf(TEXT("[%s] steigen   [%s] sinken   [%s] absteigen"), *KeyOf(EMMOCommand::Jump), *KeyOf(EMMOCommand::Crouch), *KeyOf(EMMOCommand::Interact));
		}
		else { Msg = FString::Printf(TEXT("[%s] absteigen"), *KeyOf(EMMOCommand::Interact)); }
	}
	else if (const AMMOItemPickup* Pickup = Cast<AMMOItemPickup>(Thing))
	{
		const FMMOItemDef Item = Player->GetInventory() ? Player->GetInventory()->GetItemDef(Pickup->ItemId) : FMMOItemDef();
		Msg = FString::Printf(TEXT("[%s] %s aufheben"), *KeyOf(EMMOCommand::Interact), *Item.DisplayName.ToString());
		Color = MMOGetRarityColor(Item.Rarity);
	}
	else { Msg = FString::Printf(TEXT("[%s] Handeln"), *KeyOf(EMMOCommand::Interact)); }

	float TW = 0.f, TH = 0.f;
	GetTextSize(Msg, TW, TH, Font, 1.f);
	DrawText(Msg, Color, (Canvas->ClipX - TW) * 0.5f, Canvas->ClipY * 0.72f, Font, 1.f);
}

void AMMOHUD::DrawStorePanel(AMMOPlayerCharacter* Player)
{
	const AMMOVendor* Vendor = Player->GetCurrentVendor();
	UMMOInventoryComponent* Inv = Player->GetInventory();
	if (!Vendor || !Inv || !Canvas)
	{
		// Walked out of range with the panel open — close it.
		bStoreOpen = false;
		return;
	}
	UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr;

	const int32 Gold = Player->GetWeaponComponent() ? Player->GetWeaponComponent()->GetGold() : 0;

	const float PanelW = 380.f, PanelH = 460.f;
	const float PanelX = (Canvas->ClipX - PanelW) * 0.5f + 300.f; // offset right so it can sit beside the inventory
	const float PanelY = (Canvas->ClipY - PanelH) * 0.35f;
	DrawPanel(FLinearColor(0.03f, 0.04f, 0.06f, 0.92f), PanelX, PanelY, PanelW, PanelH, TEXT("close_store"));
	if (Font)
	{
		DrawText(FString::Printf(TEXT("%s"), *Vendor->VendorName.ToString()),
			FLinearColor::White, PanelX + 12.f, PanelY + 8.f, Font, 1.f);
		DrawText(FString::Printf(TEXT("Gold: %d"), Gold), FLinearColor(1.f, 0.85f, 0.3f, 1.f), PanelX + 12.f, PanelY + 28.f, Font, 0.9f);
	}

	const float RowH = 28.f, RowW = PanelW - 24.f, ColX = PanelX + 12.f;

	// --- Buy: the vendor's stock ---
	if (Font)
	{
		DrawText(TEXT("Kaufen"), FLinearColor(0.7f, 0.85f, 1.f, 1.f), ColX, PanelY + 50.f, Font, 0.8f);
	}
	const TArray<FName>& Sale = Vendor->GetItemsForSale();
	float RowY = PanelY + 70.f;
	const float BuyLimitY = PanelY + PanelH * 0.55f;
	for (int32 i = 0; i < Sale.Num() && RowY < BuyLimitY; ++i)
	{
		const FMMOItemDef Def = Inv->GetItemDef(Sale[i]);
		if (!Def.IsValid())
		{
			continue;
		}
		const bool bAfford = Gold >= FMath::Max(0, Def.Price);
		DrawRect(FLinearColor(0.1f, 0.1f, 0.14f, 1.f), ColX, RowY, RowW, RowH - 4.f);
		AddHitBox(FVector2D(ColX, RowY), FVector2D(RowW, RowH - 4.f), FName(*FString::Printf(TEXT("buy_%d"), i)), true);
		if (Font)
		{
			DrawText(Def.DisplayName.ToString(), MMOGetRarityColor(Def.Rarity), ColX + 6.f, RowY + 3.f, Font, 0.8f);
			DrawText(FString::Printf(TEXT("%d G"), FMath::Max(0, Def.Price)),
				bAfford ? FLinearColor(1.f, 0.85f, 0.3f, 1.f) : FLinearColor(0.6f, 0.3f, 0.3f, 1.f),
				ColX + RowW - 60.f, RowY + 3.f, Font, 0.8f);
		}
		RowY += RowH;
	}

	// --- Consumables: potions (if this vendor sells them) ---
	auto DrawPotionRow = [&](bool bHeal, int32 Price, int32 Have, const TCHAR* Label, int32 Which)
	{
		if (Price <= 0 || RowY >= BuyLimitY)
		{
			return;
		}
		const bool bAfford = Gold >= Price;
		DrawRect(FLinearColor(0.08f, 0.12f, 0.12f, 1.f), ColX, RowY, RowW, RowH - 4.f);
		AddHitBox(FVector2D(ColX, RowY), FVector2D(RowW, RowH - 4.f), FName(*FString::Printf(TEXT("buypotion_%d"), Which)), true);
		if (Font)
		{
			DrawText(FString::Printf(TEXT("%s  (x%d)"), Label, Have),
				bHeal ? FLinearColor(0.4f, 0.9f, 0.5f, 1.f) : FLinearColor(0.4f, 0.6f, 1.f, 1.f), ColX + 6.f, RowY + 3.f, Font, 0.8f);
			DrawText(FString::Printf(TEXT("%d G"), Price),
				bAfford ? FLinearColor(1.f, 0.85f, 0.3f, 1.f) : FLinearColor(0.6f, 0.3f, 0.3f, 1.f), ColX + RowW - 60.f, RowY + 3.f, Font, 0.8f);
		}
		RowY += RowH;
	};
	UWeaponComponent* Wallet = Player->GetWeaponComponent();
	DrawPotionRow(true, Vendor->HealPotionPrice, Wallet ? Wallet->GetHealPotions() : 0, TEXT("Heiltrank"), 0);
	DrawPotionRow(false, Vendor->ManaPotionPrice, Wallet ? Wallet->GetManaPotions() : 0, TEXT("Manatrank"), 1);

	// --- Sell: the player's bag (click to sell for SellPriceFraction of the price) ---
	float SellY = PanelY + PanelH * 0.55f + 4.f;
	if (Font)
	{
		DrawText(TEXT("Verkaufen"), FLinearColor(1.f, 0.8f, 0.7f, 1.f), ColX, SellY, Font, 0.8f);
	}
	SellY += 20.f;
	const TArray<FName> Bag = Inv->GetBagItemIds();
	for (int32 i = 0; i < Bag.Num() && SellY < PanelY + PanelH - RowH; ++i)
	{
		const FMMOItemDef Def = Inv->GetItemDef(Bag[i]);
		DrawRect(FLinearColor(0.12f, 0.1f, 0.1f, 1.f), ColX, SellY, RowW, RowH - 4.f);
		AddHitBox(FVector2D(ColX, SellY), FVector2D(RowW, RowH - 4.f), FName(*FString::Printf(TEXT("sell_%d"), i)), true);
		if (Font)
		{
			DrawText(Def.DisplayName.ToString(), MMOGetRarityColor(Def.Rarity), ColX + 6.f, SellY + 3.f, Font, 0.8f);
			DrawText(FString::Printf(TEXT("+%d G"), Inv->GetSellValue(i)),
				FLinearColor(0.9f, 0.75f, 0.35f, 1.f), ColX + RowW - 60.f, SellY + 3.f, Font, 0.8f);
		}
		SellY += RowH;
	}
}

void AMMOHUD::DrawCastBar(AMMOPlayerCharacter* Player)
{
	if (!Player->IsCasting() || !Canvas)
	{
		return;
	}
	const float Pct = Player->GetCastProgress();
	const float BarW = 320.f, BarH = 20.f;
	const float X = (Canvas->ClipX - BarW) * 0.5f;
	const float Y = Canvas->ClipY * 0.62f; // above the action bar, below screen centre

	DrawValueBar(X, Y, BarW, BarH, Pct, CastBarColor);

	if (UFont* Font = GEngine ? GEngine->GetMediumFont() : nullptr)
	{
		const FString Name = Player->GetCastAbilityName().ToString();
		float TW = 0.f, TH = 0.f;
		GetTextSize(Name, TW, TH, Font, 1.f);
		DrawText(Name, FLinearColor::Black, (Canvas->ClipX - TW) * 0.5f, Y + (BarH - TH) * 0.5f, Font, 1.f);
	}
}

void AMMOHUD::DrawEnemyNameplates(AMMOPlayerCharacter* Player)
{
	const AUnitBase* SelfUnit = Cast<AUnitBase>(Player);
	if (!SelfUnit || !Canvas)
	{
		return;
	}
	const int32 SelfTeam = SelfUnit->TeamId;
	const FVector Origin = Player->GetActorLocation();
	const float RangeSq = NameplateRange * NameplateRange;
	AActor* CurrentTarget = Player->GetCurrentTarget();

	UFont* Font = GEngine ? GEngine->GetSmallFont() : nullptr;

	for (TActorIterator<AUnitBase> It(GetWorld()); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!Unit || Unit == Player || Unit == CurrentTarget) // the target already has the big frame
		{
			continue;
		}
		if (Unit->TeamId == SelfTeam || !Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f)
		{
			continue;
		}
		if (FVector::DistSquared(Origin, Unit->GetActorLocation()) > RangeSq)
		{
			continue;
		}

		FVector Origin3, Extent3;
		Unit->GetActorBounds(false, Origin3, Extent3);
		const FVector Head = Project(Origin3 + FVector(0.f, 0.f, Extent3.Z + 20.f));
		if (Head.Z <= 0.f)
		{
			continue; // behind camera
		}

		const float BarW = 64.f, BarH = 6.f;
		const float Pct = Unit->Attributes->GetHealth() / FMath::Max(1.f, Unit->Attributes->GetMaxHealth());
		DrawValueBar(Head.X - BarW * 0.5f, Head.Y, BarW, BarH, Pct, HealthColor);

		if (Font)
		{
			const FString Name = UnitLabel(Unit);
			float TW = 0.f, TH = 0.f;
			GetTextSize(Name, TW, TH, Font, 0.8f);
			DrawText(Name, FLinearColor(1.f, 0.8f, 0.8f, 1.f), Head.X - TW * 0.5f, Head.Y - TH - 1.f, Font, 0.8f);
		}
	}
}
