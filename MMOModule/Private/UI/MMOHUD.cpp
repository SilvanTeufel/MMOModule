// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOHUD.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Combat/MMODuelComponent.h"
#include "Components/WeaponComponent.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Canvas.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "Guild/MMOGuildComponent.h"
#include "Input/MMOControls.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Items/MMOItemTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Party/MMOPartyComponent.h"
#include "Progression/MMOProgressionComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Store/MMOVendor.h"
#include "Talents/MMOTalentComponent.h"
#include "Trade/MMOTradeComponent.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOIcons.h"
#include "UI/MMOPreviewStage.h"
#include "World/MMOItemPickup.h"
#include "World/MMOMount.h"

using namespace MMOHUDText;

AMMOPlayerCharacter* AMMOHUD::GetOwningMMOCharacter() const
{
	const APlayerController* PC = GetOwningPlayerController();
	return PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
}

AMMOPlayerController* AMMOHUD::GetMMOController() const
{
	return Cast<AMMOPlayerController>(GetOwningPlayerController());
}

void AMMOHUD::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Preview) { Preview->Destroy(); }
	Super::EndPlay(Reason);
}

void AMMOHUD::ShowNotice(const FText& Text)
{
	Notice = Text.ToString();
	NoticeTime = GetWorld()->GetRealTimeSeconds();
}

void AMMOHUD::DrawHUD()
{
	Super::DrawHUD();
	AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	if (!Canvas || !Player || Canvas->ClipY < 10.f) { return; }

	UnitScale = FMath::Clamp(FMath::Min(Canvas->ClipY / 900.f, Canvas->ClipX / 1360.f), 0.4f, 3.f) * InterfaceScale;
	ViewW = Canvas->ClipX / UnitScale;
	ViewH = Canvas->ClipY / UnitScale;
	float X = 0.f, Y = 0.f;
	if (GetOwningPlayerController()->GetMousePosition(X, Y)) { Pointer = FVector2D(X, Y) / UnitScale; }

	DrawNameplates(Player);
	DrawQuestMarkers(Player);
	DrawTarget(Player);
	DrawActionBar(Player);
	DrawPlayerFrame(Player);
	DrawPartyFrames(Player);
	DrawCastBar(Player);
	DrawMenuBar(Player);
	DrawMessages(Player);

	if (bStoreOpen) { DrawStore(Player); } else { DrawPrompt(Player); }
	if (bInventoryOpen) { DrawInventory(Player); }
	if (bQuestLogOpen) { DrawQuestLog(Player); }
	if (bTalentsOpen) { DrawTalents(Player); }
	if (bAchievementsOpen) { DrawAchievements(Player); }
	if (bGuildOpen) { DrawGuild(Player); }
	DrawTrade(Player); // while trading
	if (Menu == EMenu::Main) { DrawMenu(); }
	else if (Menu == EMenu::Controls) { DrawControls(); }
	DrawTooltip(Player);
	LastPointerX = Pointer.X;
}

// ---- Always visible ----------------------------------------------------------------------------

void AMMOHUD::DrawActionBar(AMMOPlayerCharacter* Player)
{
	const int32 Count = Player->GetAbilityCount();
	const float Size = 62.f, Gap = 8.f, W = Count * Size + (Count - 1) * Gap, X0 = (ViewW - W) * 0.5f, Y = ViewH - Size - 34.f;
	Tile(PanelMaterial, X0 - 14.f, Y - 12.f, W + 28.f, Size + 24.f, FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
	const float Mana = Player->Attributes ? Player->Attributes->GetMana() : 0.f;
	for (int32 i = 0; i < Count; ++i)
	{
		const float X = X0 + i * (Size + Gap);
		const FString Name = FString::Printf(TEXT("ability_%d"), i);
		const UMMOGameplayAbility* Info = Player->GetAbilityInfo(i);
		const bool bReady = !Player->GetMount() && Info && Mana >= Info->ManaCost;
		Tile(SlotMaterial, X, Y, Size, Size, FLinearColor(0.75f, 0.55f, 0.25f), (IsHovered(Name) ? 1 : 0) + 2 + (bReady ? 0 : 4));
		Box(Name, X, Y, Size, Size);
		if (Info && Info->Icon) { Picture(Info->Icon, X + 6.f, Y + 6.f, Size - 12.f, Size - 12.f); }
		else if (Info) { Icon(EMMOIcon(Info->Symbol), X + 6.f, Y + 6.f, Size - 12.f, Info->SymbolColor, !bReady); }

		const float Left = Player->GetAbilityCooldownRemaining(i), Whole = Player->GetAbilityCooldownDuration(i), Shared = Player->GetGCDRemaining();
		if (FMath::Max(Left, Shared) > 0.f)
		{
			const float Fraction = Left > Shared && Whole > 0.f ? Left / Whole : Shared;
			Tile(CooldownMaterial, X + 4.f, Y + 4.f, Size - 8.f, Size - 8.f, FLinearColor(0.f, 0.f, 0.f, 0.78f), FMath::RoundToInt(FMath::Clamp(Fraction, 0.f, 1.f) * 1000.f));
			if (Left > 0.3f) { Text(FString::Printf(TEXT("%.0f"), FMath::CeilToFloat(Left)), X + Size * 0.5f, Y + 15.f, 18.f, FLinearColor::White, 0.5f, true); }
		}
		if (i < 5) { Text(KeyOf(EMMOCommand(int32(EMMOCommand::Ability1) + i)), X + 7.f, Y + 3.f, 9.f, FLinearColor(1.f, 0.9f, 0.55f), 0.f, true); }
		if (Info && Info->ManaCost > 0.f) { Text(FString::Printf(TEXT("%.0f"), Info->ManaCost), X + Size - 7.f, Y + Size - 18.f, 8.f, FLinearColor(0.5f, 0.75f, 1.f), 1.f, true); }
	}

	const UMMOProgressionComponent* Prog = Player->GetProgression();
	if (Prog && Prog->XPToNext > 0)
	{
		const float BarW = FMath::Max(W + 28.f, 460.f);
		Bar((ViewW - BarW) * 0.5f, ViewH - 16.f, BarW, 11.f, float(Prog->CurrentXP) / Prog->XPToNext, XPColor);
		if (Pointer.Y > ViewH - 24.f) { Text(FString::Printf(TEXT("%d / %d Erfahrung"), Prog->CurrentXP, Prog->XPToNext), ViewW * 0.5f, ViewH - 34.f, 9.f, FLinearColor(0.85f, 0.75f, 1.f), 0.5f, true); }
	}
}

void AMMOHUD::DrawPlayerFrame(AMMOPlayerCharacter* Player)
{
	if (!Player->Attributes) { return; }
	const UAttributeSetBase& A = *Player->Attributes;
	const float X = 18.f, Y = 18.f, W = 300.f;
	const int32 Level = Player->GetProgression() ? Player->GetProgression()->Level : 1;
	Tile(PanelMaterial, X, Y, W, 82.f, FLinearColor(1.f, 1.f, 1.f, 0.92f), 1);
	Tile(SlotMaterial, X + 9.f, Y + 9.f, 64.f, 64.f, FLinearColor(0.75f, 0.55f, 0.25f), 2);
	const EMMOWeaponStyle Style = Player->GetWeaponStyle();
	Icon(Player->GetMount() ? EMMOIcon::Horse : Style == EMMOWeaponStyle::Bow ? EMMOIcon::Bow : Style == EMMOWeaponStyle::Staff ? EMMOIcon::Staff
		: Style == EMMOWeaponStyle::Gun ? EMMOIcon::Gun : Style == EMMOWeaponStyle::Sword ? EMMOIcon::Sword : EMMOIcon::Fist, X + 17.f, Y + 15.f, 48.f, FLinearColor(0.75f, 0.8f, 0.9f));
	Text(FString::FromInt(Level), X + 68.f, Y + 55.f, 10.f, FLinearColor(1.f, 0.85f, 0.4f), 1.f, true);
	Text(Fit(UnitLabel(Player), 11.f, 200.f, true), X + 84.f, Y + 7.f, 11.f, FLinearColor(1.f, 0.93f, 0.78f), 0.f, true);
	const float MaxHealth = FMath::Max(1.f, A.GetMaxHealth()), MaxMana = FMath::Max(1.f, A.GetMaxMana());
	Bar(X + 82.f, Y + 29.f, W - 94.f, 21.f, A.GetHealth() / MaxHealth, PlayerHealthColor, FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(A.GetHealth()), FMath::CeilToInt(MaxHealth)));
	Bar(X + 82.f, Y + 53.f, W - 94.f, 17.f, A.GetMana() / MaxMana, ManaColor, FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(A.GetMana()), FMath::CeilToInt(MaxMana)));
}

void AMMOHUD::DrawTarget(AMMOPlayerCharacter* Player)
{
	const AUnitBase* Target = Cast<AUnitBase>(Player->GetCurrentTarget());
	if (!Target || !Target->Attributes || Target->Attributes->GetHealth() <= 0.f) { return; }
	const float Health = Target->Attributes->GetHealth(), Max = FMath::Max(1.f, Target->Attributes->GetMaxHealth());
	const bool bFoe = UMMOGameplayAbility::IsHostile(Player, Target);
	const float X = 334.f, Y = 18.f, W = 270.f;
	Tile(PanelMaterial, X, Y, W, 60.f, FLinearColor(1.f, 1.f, 1.f, 0.92f), 1);
	Icon(bFoe ? EMMOIcon::Skull : EMMOIcon::Party, X + 9.f, Y + 9.f, 42.f, bFoe ? FLinearColor(0.95f, 0.3f, 0.2f) : FLinearColor(0.3f, 0.85f, 0.4f));
	Text(Fit(UnitLabel(Target), 11.f, 150.f, true), X + 60.f, Y + 7.f, 11.f, bFoe ? FLinearColor(1.f, 0.65f, 0.55f) : FLinearColor(0.7f, 1.f, 0.75f), 0.f, true);
	Text(FString::Printf(TEXT("%.0f m"), FVector::Dist(Player->GetActorLocation(), Target->GetActorLocation()) / 100.0), X + W - 12.f, Y + 9.f, 9.f, FLinearColor(0.75f, 0.78f, 0.85f), 1.f);
	Bar(X + 58.f, Y + 30.f, W - 70.f, 20.f, Health / Max, bFoe ? HealthColor : PlayerHealthColor, FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(Health), FMath::CeilToInt(Max)));

	// Not the bounds: they contain whatever else hangs on the unit.
	const FVector Center = Target->GetActorLocation();
	const FVector Middle = Project(Center), Top = Project(Center + FVector(0.0, 0.0, FMath::Clamp(Target->GetSimpleCollisionHalfHeight(), 40.f, 300.f)));
	if (Middle.Z <= 0.f) { return; } // behind the camera
	const float Size = FMath::Clamp(FMath::Abs(Middle.Y - Top.Y) / UnitScale * 2.3f, 34.f, 200.f);
	Tile(ReticleMaterial, Middle.X / UnitScale - Size * 0.5f, Middle.Y / UnitScale - Size * 0.5f, Size, Size, bFoe ? FLinearColor(1.f, 0.16f, 0.08f) : FLinearColor(0.2f, 0.9f, 0.3f));
}

void AMMOHUD::DrawCastBar(AMMOPlayerCharacter* Player)
{
	if (!Player->IsCasting()) { return; }
	const float W = 340.f, X = (ViewW - W) * 0.5f, Y = ViewH - 152.f;
	Bar(X, Y, W, 24.f, Player->GetCastProgress(), CastBarColor, Player->GetCastAbilityName().ToString());
}

void AMMOHUD::DrawNameplates(AMMOPlayerCharacter* Player)
{
	const FVector From = Player->GetActorLocation();
	for (TActorIterator<AUnitBase> It(GetWorld()); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (Unit == Player || !Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f) { continue; }
		const double Distance = FVector::Dist(From, Unit->GetActorLocation());
		if (Distance > NameplateRange) { continue; }
		const bool bFoe = Unit->TeamId != Player->TeamId;
		if (!bFoe && !Unit->IsA<AMMOPlayerCharacter>()) { continue; }

		const FVector Head = Project(Unit->GetActorLocation() + FVector(0.0, 0.0, FMath::Clamp(Unit->GetSimpleCollisionHalfHeight(), 40.f, 300.f) + 24.f));
		if (Head.Z <= 0.f) { continue; }
		const float X = Head.X / UnitScale, Y = Head.Y / UnitScale, Fade = FMath::Clamp(float(1.25 - Distance / NameplateRange), 0.2f, 1.f);
		FLinearColor Name = bFoe ? FLinearColor(1.f, 0.62f, 0.52f, Fade) : FLinearColor(0.6f, 0.85f, 1.f, Fade);
		FString Label = UnitLabel(Unit);
		if (const AMMOPlayerCharacter* Other = Cast<AMMOPlayerCharacter>(Unit); Other && Other->GetAchievements() && !Other->GetAchievements()->GetActiveTitle().IsEmpty())
		{
			Label += TEXT(" ") + Other->GetAchievements()->GetActiveTitle().ToString();
		}
		Text(Label, X, Y - 15.f, 8.5f, Name, 0.5f, true);
		if (bFoe)
		{
			FLinearColor Fill = HealthColor;
			Fill.A = Fade;
			Bar(X - 38.f, Y, 76.f, 9.f, Unit->Attributes->GetHealth() / FMath::Max(1.f, Unit->Attributes->GetMaxHealth()), Fill);
		}
	}
}

void AMMOHUD::DrawPrompt(AMMOPlayerCharacter* Player)
{
	// What the interact key would do right now.
	const AActor* Thing = Player->FindInteractable();
	if (!Thing) { return; }
	FString Message;
	EMMOIcon Symbol = EMMOIcon::Bag;
	FLinearColor Color(1.f, 0.9f, 0.6f);
	const FString Key = KeyOf(EMMOCommand::Interact);
	if (const AMMOMount* Mount = Cast<AMMOMount>(Thing))
	{
		Symbol = EMMOIcon::Horse;
		if (Player->GetMount() != Mount) { Message = FString::Printf(TEXT("[%s]  %s: %s"), *Key, *Mount->DisplayName.ToString(), Mount->GetRider(0) ? TEXT("mitfahren") : TEXT("aufsteigen")); }
		else if (Mount->bCanFly && !Player->IsPassenger()) { Message = FString::Printf(TEXT("[%s] steigen    [%s] sinken    [%s] absteigen"), *KeyOf(EMMOCommand::Jump), *KeyOf(EMMOCommand::Crouch), *Key); }
		else { Message = FString::Printf(TEXT("[%s]  absteigen"), *Key); }
	}
	else if (const AMMOItemPickup* Pickup = Cast<AMMOItemPickup>(Thing))
	{
		const FMMOItemDef Item = Player->GetInventory() ? Player->GetInventory()->GetItemDef(Pickup->ItemId) : FMMOItemDef();
		Message = FString::Printf(TEXT("[%s]  %s aufheben"), *Key, *Item.DisplayName.ToString());
		Color = MMOGetRarityColor(Item.Rarity);
	}
	else { Symbol = EMMOIcon::Coin; Message = FString::Printf(TEXT("[%s]  Handeln"), *Key); }
	const float W = TextWidth(Message, 12.f, true) + 62.f, X = (ViewW - W) * 0.5f, Y = ViewH - 205.f;
	Tile(PanelMaterial, X, Y, W, 38.f, FLinearColor(1.f, 1.f, 1.f, 0.88f), 1);
	Icon(Symbol, X + 10.f, Y + 6.f, 26.f, FLinearColor(1.f, 0.72f, 0.3f));
	Text(Message, X + 46.f, Y + 9.f, 12.f, Color, 0.f, true);
}

void AMMOHUD::DrawMessages(AMMOPlayerCharacter* Player)
{
	const float Middle = ViewW * 0.5f;
	const float Age = float(GetWorld()->GetRealTimeSeconds() - NoticeTime);
	if (Age < 2.2f)
	{
		Text(Notice, Middle, ViewH * 0.24f - 12.f * FMath::Min(1.f, Age * 4.f), 15.f, FLinearColor(1.f, 0.3f, 0.2f, FMath::Clamp((2.2f - Age) * 2.f, 0.f, 1.f)), 0.5f, true);
	}

	float Y = ViewH * 0.3f;
	auto Line = [&](EMMOIcon Symbol, const FString& Message, const FLinearColor& Color)
	{
		const float W = TextWidth(Message, 12.f, true) + 60.f;
		Tile(PanelMaterial, Middle - W * 0.5f, Y, W, 36.f, FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
		Icon(Symbol, Middle - W * 0.5f + 9.f, Y + 5.f, 26.f, Color);
		Text(Message, Middle - W * 0.5f + 44.f, Y + 8.f, 12.f, Color, 0.f, true);
		Y += 42.f;
	};
	const FString Accept = FString::Printf(TEXT("   [%s] annehmen"), *KeyOf(EMMOCommand::PartyAccept));
	if (const UMMODuelComponent* D = Player->GetDuel())
	{
		if (!D->GetLastResult().IsEmpty()) { Line(EMMOIcon::Duel, D->GetLastResult(), FLinearColor(1.f, 0.85f, 0.45f)); }
		else if (D->IsDueling()) { Line(EMMOIcon::Duel, FString::Printf(TEXT("Duell gegen %s"), D->GetOpponent() ? *UnitLabel(D->GetOpponent()) : TEXT("?")), FLinearColor(1.f, 0.4f, 0.3f)); }
		else if (D->HasPendingChallenge()) { Line(EMMOIcon::Duel, D->GetPendingChallengerName() + TEXT(" fordert dich zum Duell") + Accept, FLinearColor(1.f, 0.6f, 0.4f)); }
	}
	if (Player->GetGuild() && Player->GetGuild()->HasPendingInvite()) { Line(EMMOIcon::Shield, TEXT("Einladung in die Gilde ") + Player->GetGuild()->GetPendingGuildName() + Accept, FLinearColor(0.65f, 0.85f, 1.f)); }
	if (Player->GetTrade() && Player->GetTrade()->HasPendingRequest()) { Line(EMMOIcon::Trade, Player->GetTrade()->GetPendingTraderName() + TEXT(" möchte handeln") + Accept, FLinearColor(0.75f, 1.f, 0.65f)); }
	if (Player->GetParty() && Player->GetParty()->HasPendingInvite()) { Line(EMMOIcon::Party, Player->GetParty()->GetPendingInviterName() + TEXT(" lädt dich in die Gruppe ein") + Accept, FLinearColor(0.65f, 1.f, 0.65f)); }

	const FText Toast = Player->GetAchievements() ? Player->GetAchievements()->GetToast() : FText();
	if (!Toast.IsEmpty())
	{
		const FString Message = Toast.ToString();
		const float W = TextWidth(Message, 13.f, true) + 84.f;
		Tile(PanelMaterial, Middle - W * 0.5f, 96.f, W, 54.f, FLinearColor(1.f, 0.9f, 0.7f), 1);
		Icon(EMMOIcon::Trophy, Middle - W * 0.5f + 12.f, 104.f, 38.f, FLinearColor(1.f, 0.7f, 0.2f));
		Text(Message, Middle - W * 0.5f + 62.f, 111.f, 13.f, FLinearColor(1.f, 0.85f, 0.45f), 0.f, true);
	}
}

void AMMOHUD::DrawMenuBar(AMMOPlayerCharacter* Player)
{
	static const TPair<EMMOCommand, EMMOIcon> Entries[] = { { EMMOCommand::Inventory, EMMOIcon::Bag }, { EMMOCommand::QuestLog, EMMOIcon::Scroll },
		{ EMMOCommand::Talents, EMMOIcon::Star }, { EMMOCommand::Achievements, EMMOIcon::Trophy }, { EMMOCommand::Guild, EMMOIcon::Shield } };
	const float Size = 46.f, Gap = 6.f;
	const int32 Num = UE_ARRAY_COUNT(Entries) + 1;
	const float W = Num * Size + (Num - 1) * Gap;
	float X = ViewW - W - 24.f;
	const float Y = ViewH - Size - 24.f;
	Tile(PanelMaterial, X - 10.f, Y - 10.f, W + 20.f, Size + 20.f, FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
	for (int32 i = 0; i < Num; ++i, X += Size + Gap)
	{
		const bool bMenu = i == Num - 1;
		const EMMOCommand Command = bMenu ? EMMOCommand::Menu : Entries[i].Key;
		const FString Name = bMenu ? FString(TEXT("menu_toggle")) : FString::Printf(TEXT("cmd_%d"), int32(Command));
		Tile(SlotMaterial, X, Y, Size, Size, FLinearColor(0.6f, 0.45f, 0.22f), (IsHovered(Name) ? 1 : 0) + 2);
		Box(Name, X, Y, Size, Size);
		Icon(bMenu ? EMMOIcon::Gear : Entries[i].Value, X + 7.f, Y + 7.f, Size - 14.f, FLinearColor(0.95f, 0.78f, 0.5f));
		Text(KeyOf(Command), X + Size - 5.f, Y + Size - 16.f, 7.5f, FLinearColor(1.f, 0.9f, 0.6f), 1.f, true);
		const int32 Points = Command == EMMOCommand::Talents && Player->GetTalents() ? Player->GetTalents()->GetAvailablePoints() : 0;
		if (Points > 0)
		{
			Icon(EMMOIcon::Dot, X + Size - 18.f, Y - 6.f, 24.f, FLinearColor(0.9f, 0.1f, 0.05f));
			Text(FString::FromInt(Points), X + Size - 6.f, Y - 3.f, 9.f, FLinearColor::White, 0.5f, true);
		}
		if (IsHovered(Name)) { Text(FMMOControls::Info(Command).Label, X + Size * 0.5f, Y - 32.f, 10.f, FLinearColor(1.f, 0.9f, 0.7f), 0.5f, true); }
	}
	if (Player->GetWeaponComponent()) { Money(Player->GetWeaponComponent()->GetGold(), ViewW - 24.f, Y - 34.f - (bInventoryOpen ? 9999.f : 0.f), 11.f, 1.f); }
}

void AMMOHUD::DrawPartyFrames(AMMOPlayerCharacter* Player)
{
	const UMMOPartyComponent* Party = Player->GetParty();
	if (!Party || !Party->IsInParty()) { return; }
	float Y = 116.f;
	const float X = 18.f, W = 210.f;
	for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
	{
		if (!Member || Member == Player || !Member->Attributes) { continue; }
		const UAttributeSetBase& A = *Member->Attributes;
		Tile(PanelMaterial, X, Y, W, 56.f, FLinearColor(1.f, 1.f, 1.f, 0.85f), 1);
		Text(Fit(UnitLabel(Member), 9.5f, 140.f, true), X + 12.f, Y + 6.f, 9.5f, FLinearColor(0.8f, 0.9f, 1.f), 0.f, true);
		Text(FString::Printf(TEXT("Stufe %d"), Member->GetProgression() ? Member->GetProgression()->Level : 1), X + W - 12.f, Y + 7.f, 8.f, FLinearColor(1.f, 0.85f, 0.45f), 1.f);
		Bar(X + 10.f, Y + 24.f, W - 20.f, 13.f, A.GetHealth() / FMath::Max(1.f, A.GetMaxHealth()), PlayerHealthColor);
		Bar(X + 10.f, Y + 39.f, W - 20.f, 9.f, A.GetMana() / FMath::Max(1.f, A.GetMaxMana()), ManaColor);
		Y += 62.f;
	}
	if (Party->IsLeader())
	{
		Button(Party->GetLootMode() == EMMOLootMode::RoundRobin ? TEXT("Beute: reihum") : TEXT("Beute: jeder für sich"), X, Y, W, 26.f, TEXT("loot_mode"));
		Y += 30.f;
	}
	Text(FString::Printf(TEXT("[%s] einladen   [%s] verlassen"), *KeyOf(EMMOCommand::PartyInvite), *KeyOf(EMMOCommand::PartyLeave)), X + 4.f, Y, 8.f, FLinearColor(0.65f, 0.68f, 0.75f));
}

void AMMOHUD::DrawQuestMarkers(AMMOPlayerCharacter* Player)
{
	UMMOQuestComponent* Q = Player->GetQuests();
	if (!Q) { return; }
	const float Margin = 46.f;
	const FVector2D Center(ViewW * 0.5f, ViewH * 0.5f);
	for (int32 i = 0; i < Q->GetActiveQuestCount(); ++i)
	{
		const FMMOActiveQuest Quest = Q->GetActiveQuestAt(i);
		// Kill and collect quests have no fixed place.
		const AActor* Goal = Quest.State == EMMOQuestState::Completed ? nullptr : Q->GetQuestMarkerTarget(Quest);
		if (!Goal) { continue; }
		const bool bReady = Quest.State == EMMOQuestState::ReadyToTurnIn;
		const FLinearColor Color = bReady ? FLinearColor(1.f, 0.72f, 0.15f) : FLinearColor(0.35f, 0.7f, 1.f);
		const FString Way = FString::Printf(TEXT("%.0f m"), FVector::Dist(Player->GetActorLocation(), Goal->GetActorLocation()) / 100.0);
		const FVector Raw = Project(Goal->GetActorLocation() + FVector(0.0, 0.0, 150.0));
		FVector2D At(Raw.X / UnitScale, Raw.Y / UnitScale);
		const bool bBehind = Raw.Z <= 0.f;
		if (!bBehind && At.X >= Margin && At.X <= ViewW - Margin && At.Y >= Margin && At.Y <= ViewH - Margin)
		{
			Icon(EMMOIcon::Exclamation, At.X - 15.f, At.Y - 34.f, 30.f, Color);
			Text(Q->GetQuestTitle(Quest.QuestId).ToString(), At.X, At.Y - 2.f, 9.f, Color, 0.5f, true);
			Text(Way, At.X, At.Y + 11.f, 8.f, FLinearColor(0.85f, 0.87f, 0.92f), 0.5f);
			continue;
		}
		// At the edge of the screen, in the direction of the goal.
		FVector2D Way2D = (At - Center) * (bBehind ? -1.0 : 1.0);
		if (Way2D.IsNearlyZero()) { Way2D = FVector2D(0.0, 1.0); }
		Way2D.Normalize();
		const double Reach = FMath::Min((Center.X - Margin) / FMath::Max(1e-4, FMath::Abs(Way2D.X)), (Center.Y - Margin - 70.0) / FMath::Max(1e-4, FMath::Abs(Way2D.Y)));
		At = Center + Way2D * Reach;
		Icon(EMMOIcon::Exclamation, At.X - 13.f, At.Y - 13.f, 26.f, Color);
		Text(Way, At.X, At.Y + 13.f, 8.f, Color, 0.5f, true);
	}
}

// ---- Opening, closing, clicking ---------------------------------------------------------------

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
	if (bStoreOpen) { bQuestLogOpen = false; }
}

void AMMOHUD::ToggleQuestLog()
{
	bQuestLogOpen = !bQuestLogOpen;
	if (bQuestLogOpen) { bStoreOpen = false; } // both live on the left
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
	else if (Name.StartsWith(TEXT("trade_remove_")))
	{
		const TArray<FName> Offer = Player->GetTrade() ? Player->GetTrade()->GetOfferItems() : TArray<FName>();
		const int32 Idx = FCString::Atoi(*Name.RightChop(13));
		Id = Offer.IsValidIndex(Idx) ? Offer[Idx] : NAME_None;
	}
	else if (Name.StartsWith(TEXT("trade_other_")))
	{
		const UMMOTradeComponent* Other = Player->GetTrade() && Player->GetTrade()->GetPartner() ? Player->GetTrade()->GetPartner()->GetTrade() : nullptr;
		const TArray<FName> Offer = Other ? Other->GetOfferItems() : TArray<FName>();
		const int32 Idx = FCString::Atoi(*Name.RightChop(12));
		Id = Offer.IsValidIndex(Idx) ? Offer[Idx] : NAME_None;
	}
	else if (Name.StartsWith(TEXT("trade_add_")))
	{
		const TArray<FName> Bag = Inv->GetBagItemIds();
		const int32 Idx = FCString::Atoi(*Name.RightChop(10));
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

