// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOHUD.h"
#include "Engine/Texture2D.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Status/MMOStatusComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "Combat/MMODuelComponent.h"
#include "Components/WeaponComponent.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Canvas.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "Guild/MMOGuildComponent.h"
#include "Quests/MMOContracts.h"
#include "Input/MMOControls.h"
#include "Engine/Canvas.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Combat/MMOTargetingComponent.h"
#include "Instances/MMOArenaComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Party/MMOGroupFinder.h"
#include "Instances/MMOInstance.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Items/MMOItemTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Party/MMOPartyComponent.h"
#include "Progression/MMOProgressionComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Professions/MMOResourceNode.h"
#include "Store/MMOVendor.h"
#include "Talents/MMOTalentComponent.h"
#include "Trade/MMOTradeComponent.h"
#include "UI/MMOCastBarWidget.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOLanguage.h"
#include "UI/MMOLook.h"
#include "UI/MMOBestiary.h"
#include "Components/WidgetComponent.h"
#include "UI/MMOIcons.h"
#include "UI/MMOPreviewStage.h"
#include "World/MMOItemPickup.h"
#include "World/MMOMount.h"
#include "World/MMOTrain.h"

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

void AMMOHUD::BeginPlay()
{
	Super::BeginPlay();
	FMMOLanguage::Apply();
	if (!IsRunningDedicatedServer())
	{
		UMMOLookComponent* Look = NewObject<UMMOLookComponent>(this, TEXT("Look"));
		Look->RegisterComponent();
	}
}

void AMMOHUD::EndPlay(const EEndPlayReason::Type Reason)
{
	FMMOLanguage::Leave();
	if (Preview) { Preview->Destroy(); }
	if (CastBar) { CastBar->RemoveFromParent(); CastBar = nullptr; }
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
	StatusTips.Reset();
	float X = 0.f, Y = 0.f;
	if (!bDrawingOffscreen && GetOwningPlayerController()->GetMousePosition(X, Y)) { Pointer = FVector2D(X, Y) / UnitScale; }

	if (!bDrawingOffscreen)
	{
		DrawNameplates(Player);
		DrawQuestMarkers(Player);
	}
	DrawTarget(Player);
	DrawActionBar(Player);
	DrawPlayerFrame(Player);
	DrawPartyFrames(Player);
	DrawCastBar(Player);
	DrawMenuBar(Player);
	if (!bInventoryOpen) { DrawMinimap(Player); }
	DrawMessages(Player);
	DrawGains(Player);

	if (bStoreOpen) { DrawStore(Player); } else { DrawPrompt(Player); }
	if (bInventoryOpen) { DrawInventory(Player); }
	if (bQuestLogOpen) { DrawQuestLog(Player); }
	if (bTalentsOpen) { DrawTalents(Player); }
	if (bAchievementsOpen) { DrawAchievements(Player); }
	if (bGuildOpen) { DrawGuild(Player); }
	DrawInstance(Player);
	if (bArenaOpen) { DrawArena(Player); }
	if (bMapOpen) { DrawMap(Player); }
	if (bGroupsOpen) { DrawGroups(Player); }
	if (bContractsOpen) { DrawContracts(Player); }
	if (bCharactersOpen) { DrawCharacters(Player); }
	if (bProfessionsOpen) { DrawProfessions(Player); }
	if (bAuctionOpen) { DrawAuction(Player); }
	DrawTrade(Player); // while trading
	if (Menu == EMenu::Main) { DrawMenu(); }
	else if (Menu == EMenu::Controls) { DrawControls(); }
	DrawTooltip(Player);
	LastPointerX = Pointer.X;
}

void AMMOHUD::PostRender()
{
	if (!bOffscreen) { Super::PostRender(); }
}

void AMMOHUD::DrawTo(UTextureRenderTarget2D& Texture, const FLinearColor& Background, const FVector2D& PointerAt)
{
	UKismetRenderingLibrary::ClearRenderTarget2D(this, &Texture, Background);
	UCanvas* Target = nullptr;
	FVector2D Size;
	FDrawToRenderTargetContext Context;
	UKismetRenderingLibrary::BeginDrawCanvasToRenderTarget(this, &Texture, Target, Size, Context);
	if (!Target) { return; }
	UCanvas* Before = Canvas;
	SetCanvas(Target, DebugCanvas);
	bDrawingOffscreen = true;
	Pointer = PointerAt / FMath::Max(0.01f, UnitScale);
	DrawHUD();
	bDrawingOffscreen = false;
	UpdateHitBoxCandidates({ PointerAt });
	SetCanvas(Before, DebugCanvas);
	UKismetRenderingLibrary::EndDrawCanvasToRenderTarget(this, Context);
}

bool AMMOHUD::ClickPointer()
{
	if (HoveredBox.IsNone()) { return bOverPanel; }
	NotifyHitBoxClick(HoveredBox);
	return true;
}

FString AMMOHUD::KeyOf(EMMOCommand Command) const
{
	const FString* Label = KeyLabels.Find(Command);
	return Label ? *Label : FMMOControls::Get().KeyText(Command);
}

// ---- Always visible ----------------------------------------------------------------------------

void AMMOHUD::DrawActionBar(AMMOPlayerCharacter* Player)
{
	const AMMOPlayerController* PC = Cast<AMMOPlayerController>(GetOwningPlayerController());
	const int32 Page = PC ? PC->GetAbilityBar() : 0, First = Page * UMMOClassData::MaxSpells;
	const int32 Count = Player->GetAbilityCount(Page);
	const float Size = 62.f, Gap = 8.f, W = Count * Size + (Count - 1) * Gap, X0 = (ViewW - W) * 0.5f, Y = ViewH - Size - 34.f;
	Tile(PanelMaterial, X0 - 14.f, Y - 12.f, W + 28.f, Size + 24.f, FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
	// The other bars, small, with their cooldowns: left what the wheel brings upwards, right what it brings downwards.
	const FString Names[] = { Say(NSLOCTEXT("MMOHUD", "Attack", "Attack")), Say(NSLOCTEXT("MMOHUD", "Buffs", "Buffs")), Say(NSLOCTEXT("MMOHUD", "Supplies", "Supplies")) };
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const int32 Bar = (Page + (Side ? 1 : AMMOPlayerCharacter::NumBars - 1)) % AMMOPlayerCharacter::NumBars;
		const int32 Other = Player->GetAbilityCount(Bar);
		if (Other <= 0) { continue; }
		const float Small = Other > 6 ? 19.f : 26.f, SW = Other * (Small + 4.f) - 4.f, FullW = FMath::Max(88.f, SW);
		const float SX = Side ? X0 + W + 24.f : X0 - 24.f - FullW;
		for (int32 i = 0; i < Other; ++i)
		{
			FMMOSlotInfo Slot;
			const int32 Index = Bar * UMMOClassData::MaxSpells + i;
			if (!Player->GetSlotInfo(Index, Slot)) { continue; }
			const float X = SX + i * (Small + 4.f), Left = Player->GetAbilityCooldownRemaining(Index);
			Tile(SlotMaterial, X, Y + 32.f, Small, Small, FLinearColor(0.45f, 0.36f, 0.22f), 2);
			AbilityIcon(Slot.Icon, Slot.Symbol, X + 3.f, Y + 35.f, Small - 6.f, Slot.Color, Left > 0.f || Slot.Count == 0);
			if (Slot.Count >= 0) { Text(FString::FromInt(Slot.Count), X + Small - 2.f, Y + 45.f, 8.f, FLinearColor::White, 1.f, true); }
		}
		const FString Name = FString::Printf(TEXT("switch_bar_%d"), Bar);
		Tile(ButtonMaterial, SX, Y + 2.f, FullW, 24.f, FLinearColor(0.35f, 0.28f, 0.16f), IsHovered(Name) ? 1 : 0);
		Icon(EMMOIcon::Swap, SX + 5.f, Y + 5.f, 18.f, FLinearColor(0.9f, 0.85f, 0.7f));
		Text(Names[Bar], SX + 28.f, Y + 7.f, 9.f, FLinearColor(1.f, 0.9f, 0.7f), 0.f, true);
		Box(Name, SX, Y + 2.f, FullW, 56.f);
	}
	const float Mana = Player->Attributes ? Player->Attributes->GetMana() : 0.f;
	for (int32 i = 0; i < Count; ++i)
	{
		const float X = X0 + i * (Size + Gap);
		const FString Name = FString::Printf(TEXT("ability_%d"), First + i);
		FMMOSlotInfo Slot;
		const FMMOSlotInfo* Info = Player->GetSlotInfo(First + i, Slot) ? &Slot : nullptr;
		const bool bPotion = Info && Info->Count >= 0;
		const bool bReady = (!Player->GetMount() || bPotion) && !Player->IsIncapacitated() && Info && Mana >= Info->ManaCost && Info->Count != 0;
		const bool bLoaded = Info && Info->Charges > 0; // the next press fires
		const float Glow = 1.4f + 0.5f * FMath::Sin(float(GetWorld()->GetTimeSeconds()) * 6.f);
		Tile(SlotMaterial, X, Y, Size, Size, bLoaded ? Info->Color * Glow : FLinearColor(0.75f, 0.55f, 0.25f), (IsHovered(Name) || bLoaded ? 1 : 0) + 2 + (bReady ? 0 : 4));
		Box(Name, X, Y, Size, Size);
		if (Info) { AbilityIcon(Info->Icon, Info->Symbol, X + 6.f, Y + 6.f, Size - 12.f, Info->Color, !bReady); }

		const float Left = Player->GetAbilityCooldownRemaining(First + i), Whole = Player->GetAbilityCooldownDuration(First + i), Shared = bPotion ? 0.f : Player->GetGCDRemaining();
		if (FMath::Max(Left, Shared) > 0.f)
		{
			const float Fraction = Left > Shared && Whole > 0.f ? Left / Whole : Shared;
			Tile(CooldownMaterial, X + 4.f, Y + 4.f, Size - 8.f, Size - 8.f, FLinearColor(0.f, 0.f, 0.f, 0.78f), FMath::RoundToInt(FMath::Clamp(Fraction, 0.f, 1.f) * 1000.f));
			if (Left > 0.3f) { Text(FString::Printf(TEXT("%.0f"), FMath::CeilToFloat(Left)), X + Size * 0.5f, Y + 15.f, 18.f, FLinearColor::White, 0.5f, true); }
		}
		if (i < UMMOClassData::MaxSpells) { Text(KeyOf(EMMOCommand(int32(EMMOCommand::Ability1) + i)), X + 7.f, Y + 3.f, 9.f, FLinearColor(1.f, 0.9f, 0.55f), 0.f, true); }
		if (First + i == 0) { Icon(EMMOIcon::Mouse, X + 17.f, Y + 2.f, 15.f, FLinearColor(1.f, 0.9f, 0.55f)); } // a click does the same
		if (Info && Info->Charges > 0) { Text(FString::FromInt(Info->Charges), X + Size - 8.f, Y + 3.f, 13.f, FLinearColor::White, 1.f, true); }
		if (Info && Info->Count >= 0) { Text(FString::FromInt(Info->Count), X + Size - 7.f, Y + Size - 22.f, 12.f, Info->Count > 0 ? FLinearColor::White : FLinearColor(1.f, 0.35f, 0.3f), 1.f, true); }
		if (Info && Info->ManaCost > 0.f) { Text(FString::Printf(TEXT("%.0f"), Info->ManaCost), X + Size - 7.f, Y + Size - 18.f, 8.f, FLinearColor(0.5f, 0.75f, 1.f), 1.f, true); }
	}

	const UMMOProgressionComponent* Prog = Player->GetProgression();
	if (Prog && Prog->XPToNext > 0)
	{
		const float BarW = FMath::Max(W + 28.f, 460.f);
		Bar((ViewW - BarW) * 0.5f, ViewH - 16.f, BarW, 11.f, float(Prog->CurrentXP) / Prog->XPToNext, XPColor);
		if (Pointer.Y > ViewH - 24.f) { Text(Say(NSLOCTEXT("MMOHUD", "NNExperience", "{0} / {1} experience"), Prog->CurrentXP, Prog->XPToNext), ViewW * 0.5f, ViewH - 34.f, 9.f, FLinearColor(0.85f, 0.75f, 1.f), 0.5f, true); }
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
	const UMMOClassComponent* Classes = Player->GetClasses();
	const UMMOClassData* Class = Classes ? Classes->GetCurrentClass() : nullptr;
	Icon(Player->GetMount() ? EMMOIcon::Horse : Class ? EMMOIcon(Class->Symbol) : MMOWeaponIcon(Player->GetWeaponStyle()), X + 17.f, Y + 15.f, 48.f,
		Class ? Class->Color : FLinearColor(0.75f, 0.8f, 0.9f));
	if (Class)
	{
		// The subclass with the most points gives the title.
		const int32 Branch = Classes->GetMainBranch(Classes->GetCurrentIndex());
		const FString Title = Branch == INDEX_NONE ? Class->DisplayName.ToString() : FString::Printf(TEXT("%s · %s"), *Class->DisplayName.ToString(), *Class->Branches[Branch].DisplayName.ToString());
		Text(Title, X + 10.f, Y + 85.f, 9.f, Class->Color, 0.f, true);
	}
	DrawStatuses(Player, X, Y + 104.f, 30.f, 0.f, true, 1, 9);
	OwnBuffs(Player);
	Text(FString::FromInt(Level), X + 68.f, Y + 55.f, 10.f, FLinearColor(1.f, 0.85f, 0.4f), 1.f, true);
	Text(Fit(UnitLabel(Player), 11.f, 200.f, true), X + 84.f, Y + 7.f, 11.f, FLinearColor(1.f, 0.93f, 0.78f), 0.f, true);
	const float MaxHealth = FMath::Max(1.f, A.GetMaxHealth()), MaxMana = FMath::Max(1.f, A.GetMaxMana());
	Bar(X + 82.f, Y + 29.f, W - 94.f, 21.f, A.GetHealth() / MaxHealth, PlayerHealthColor, FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(A.GetHealth()), FMath::CeilToInt(MaxHealth)));
	Bar(X + 82.f, Y + 53.f, W - 94.f, 17.f, A.GetMana() / MaxMana, ManaColor, FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(A.GetMana()), FMath::CeilToInt(MaxMana)));
}

void AMMOHUD::OwnBuffs(AMMOPlayerCharacter* Player)
{
	// Top right, from the edge inwards, where they are out of the way for hours.
	DrawStatuses(Player, ViewW - 232.f, 18.f, 34.f, 1.f, true, 0, 10);
}

void AMMOHUD::DrawTarget(AMMOPlayerCharacter* Player)
{
	const AUnitBase* Target = Cast<AUnitBase>(Player->GetCurrentTarget());
	if (!Target || !Target->Attributes || Target->Attributes->GetHealth() <= 0.f) { return; }
	const UAttributeSetBase& A = *Target->Attributes;
	const bool bFoe = UMMOGameplayAbility::IsHostile(Player, Target);
	const float X = 334.f, Y = 18.f, W = 330.f;

	// Who is it? A player with class and subclass, or a monster from the bestiary.
	const FLinearColor Foe(0.95f, 0.3f, 0.2f), Friend(0.3f, 0.85f, 0.4f);
	FString Label = UnitLabel(Target), What;
	EMMOIcon Symbol = bFoe ? EMMOIcon::Skull : EMMOIcon::Party;
	FLinearColor Color = bFoe ? Foe : Friend, Frame(0.55f, 0.42f, 0.22f);
	UTexture2D* Portrait = nullptr;
	int32 Level = Target->GetCharacterLevel();
	if (const AMMOPlayerCharacter* Other = Cast<AMMOPlayerCharacter>(Target))
	{
		Level = Other->GetProgression() ? Other->GetProgression()->Level : 1;
		Symbol = EMMOIcon::Person;
		Portrait = nullptr;
		if (const UMMOClassData* Class = Other->GetClasses() ? Other->GetClasses()->GetCurrentClass() : nullptr)
		{
			const int32 Branch = Other->GetClasses()->GetMainBranch(Other->GetClasses()->GetCurrentIndex());
			Symbol = EMMOIcon(Class->Symbol);
			Color = Class->Color;
			What = Class->DisplayName.ToString();
			if (Class->Branches.IsValidIndex(Branch)) { What += TEXT(" · ") + Class->Branches[Branch].DisplayName.ToString(); }
		}
	}
	else if (const FMMOMobInfo* Mob = Bestiary ? Bestiary->Find(Target) : nullptr)
	{
		if (!Mob->Name.IsEmpty()) { Label = Mob->Name.ToString(); }
		What = Mob->Kind.ToString();
		Symbol = EMMOIcon(Mob->Symbol);
		Color = Mob->Color;
		Portrait = Mob->Portrait;
		if (Mob->Rank == EMMOMobRank::Elite) { What += Say(NSLOCTEXT("MMOHUD", "Elite", " · Elite")); Frame = FLinearColor(0.8f, 0.8f, 0.9f); }
		if (Mob->Rank == EMMOMobRank::Boss) { What += Say(NSLOCTEXT("MMOHUD", "Boss", " · Boss")); Frame = FLinearColor(1.f, 0.72f, 0.15f); }
	}
	else { Portrait = Target->UnitIcon; }
	const bool bMana = A.GetMaxMana() > 1.f;
	Tile(PanelMaterial, X, Y, W, 84.f, FLinearColor(1.f, 1.f, 1.f, 0.92f), 1);
	Tile(SlotMaterial, X + 9.f, Y + 9.f, 66.f, 66.f, Frame, 2);
	if (Portrait) { Picture(Portrait, X + 14.f, Y + 14.f, 56.f, 56.f); }
	else { Icon(Symbol, X + 16.f, Y + 16.f, 52.f, Color); }
	Tile(SlotMaterial, X + 54.f, Y + 56.f, 26.f, 22.f, Frame, 2);
	Text(FString::FromInt(FMath::Max(1, Level)), X + 67.f, Y + 59.f, 9.5f, FLinearColor(1.f, 0.85f, 0.4f), 0.5f, true);
	Text(Fit(Label, 11.f, 182.f, true), X + 84.f, Y + 6.f, 11.f, bFoe ? FLinearColor(1.f, 0.65f, 0.55f) : FLinearColor(0.7f, 1.f, 0.75f), 0.f, true);
	Text(FString::Printf(TEXT("%.0f m"), FVector::Dist(Player->GetActorLocation(), Target->GetActorLocation()) / 100.0), X + W - 12.f, Y + 8.f, 9.f, FLinearColor(0.75f, 0.78f, 0.85f), 1.f);
	Text(Fit(What, 9.f, W - 98.f), X + 84.f, Y + 23.f, 9.f, FLinearColor(0.85f, 0.8f, 0.7f));
	const float MaxHealth = FMath::Max(1.f, A.GetMaxHealth()), Health = A.GetHealth();
	Bar(X + 82.f, Y + 38.f, W - 94.f, bMana ? 19.f : 24.f, Health / MaxHealth, bFoe ? HealthColor : PlayerHealthColor,
		A.GetShield() > 1.f
			? FString::Printf(TEXT("%d (+%d) / %d"), FMath::CeilToInt(Health), FMath::CeilToInt(A.GetShield()), FMath::CeilToInt(MaxHealth))
			: FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(Health), FMath::CeilToInt(MaxHealth)));
	if (bMana) { Bar(X + 82.f, Y + 59.f, W - 94.f, 15.f, A.GetMana() / A.GetMaxMana(), ManaColor, FString::Printf(TEXT("%d / %d"), FMath::CeilToInt(A.GetMana()), FMath::CeilToInt(A.GetMaxMana()))); }

	// Whom it is after, as soon as there is more than one.
	if (const TArray<FMMOThreatLine>& Angry = Player->GetTargetThreat(); Angry.Num() > 1)
	{
		const float TX = X + W + 8.f, TW = 176.f, Row = 21.f;
		Tile(PanelMaterial, TX, Y, TW, 25.f + Row * Angry.Num(), FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
		Text(Say(NSLOCTEXT("MMOHUD", "Threat", "Threat")), TX + 10.f, Y + 5.f, 9.f, FLinearColor(1.f, 0.85f, 0.5f), 0.f, true);
		for (int32 i = 0; i < Angry.Num(); ++i)
		{
			const FMMOThreatLine& One = Angry[i];
			const float RY = Y + 22.f + i * Row;
			const FLinearColor Danger = One.bVictim ? FLinearColor(0.7f, 0.06f, 0.04f) : One.Percent >= 80 ? FLinearColor(0.75f, 0.35f, 0.03f) : FLinearColor(0.16f, 0.3f, 0.12f);
			Bar(TX + 7.f, RY, TW - 14.f, 18.f, One.Percent / 100.f, Danger);
			Text(Fit(One.Player ? UnitLabel(One.Player) : FString(TEXT("?")), 8.5f, TW - 66.f, One.Player == Player), TX + 13.f, RY + 2.f, 8.5f, One.Player == Player ? FLinearColor(1.f, 0.92f, 0.6f) : FLinearColor::White, 0.f, One.Player == Player);
			Text(FString::Printf(TEXT("%d %%"), One.Percent), TX + TW - 13.f, RY + 2.f, 8.5f, FLinearColor::White, 1.f, true);
		}
	}

	// What harms it first, then what helps it.
	float Below = Y + 88.f;
	if (const float Used = DrawStatuses(Target, X + 2.f, Below, 30.f, 0.f, true, 1, 9); Used > 0.f) { Below += Used + 14.f; }
	DrawStatuses(Target, X + 2.f, Below, 26.f, 0.f, true, 0, 10);

	if (bDrawingOffscreen) { return; }
	// Not the bounds: they contain whatever else hangs on the unit.
	const FVector Center = Target->GetActorLocation();
	const FVector Middle = Project(Center), Top = Project(Center + FVector(0.0, 0.0, TopOf(*Target)));
	if (Middle.Z <= 0.f) { return; } // behind the camera
	const float Size = FMath::Clamp(FMath::Abs(Middle.Y - Top.Y) / UnitScale * 2.3f, 34.f, 200.f);
	Tile(ReticleMaterial, Middle.X / UnitScale - Size * 0.5f, Middle.Y / UnitScale - Size * 0.5f, Size, Size, bFoe ? FLinearColor(1.f, 0.16f, 0.08f) : FLinearColor(0.2f, 0.9f, 0.3f));
}

void AMMOHUD::DrawCastBar(AMMOPlayerCharacter* Player)
{
	const float W = UMMOCastBarWidget::Width, X = (ViewW - W) * 0.5f, Y = ViewH - 160.f;
	if (CastBarClass && !bDrawingOffscreen)
	{
		if (!CastBar)
		{
			CastBar = CreateWidget<UMMOCastBarWidget>(GetOwningPlayerController(), CastBarClass);
			if (CastBar) { CastBar->AddToViewport(1); }
		}
		if (CastBar) { CastBar->Place(FVector2D(X, Y) * UnitScale, UnitScale); }
		return;
	}
	if (CastBar) { CastBar->RemoveFromParent(); CastBar = nullptr; }
	FMMOCastView View;
	if (Player->GetCastView(View)) { Bar(X, Y, W, 26.f, View.Progress, View.Color, View.Name.ToString()); }
}

float AMMOHUD::TopOf(const AActor& Unit)
{
	const float Half = FMath::Clamp(Unit.GetSimpleCollisionHalfHeight(), 40.f, 300.f);
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(&Unit);
	return Player ? Player->ScaleHeight(Half) : Half;
}

void AMMOHUD::DrawNameplates(AMMOPlayerCharacter* Player)
{
	const FVector From = Player->GetActorLocation();
	for (TActorIterator<AUnitBase> It(GetWorld()); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (Unit == Player || !Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f) { continue; }
		// RTSUnitTemplate shows its own bar on units that were hurt; one is enough.
		if (Unit->HealthWidgetComp && !Unit->HealthWidgetComp->bHiddenInGame) { Unit->HealthWidgetComp->SetHiddenInGame(true); }
		const double Distance = FVector::Dist(From, Unit->GetActorLocation());
		if (Distance > NameplateRange) { continue; }
		const bool bFoe = Unit->TeamId != Player->TeamId || UMMOGameplayAbility::IsHostile(Player, Unit);
		if (!bFoe && !Unit->IsA<AMMOPlayerCharacter>()) { continue; }

		const FVector Head = Project(Unit->GetActorLocation() + FVector(0.0, 0.0, TopOf(*Unit) + 24.f));
		if (Head.Z <= 0.f) { continue; }
		const float X = Head.X / UnitScale, Y = Head.Y / UnitScale, Fade = FMath::Clamp(float(1.25 - Distance / NameplateRange), 0.2f, 1.f);
		FLinearColor Name = bFoe ? FLinearColor(1.f, 0.62f, 0.52f, Fade) : FLinearColor(0.6f, 0.85f, 1.f, Fade);
		FString Label = UnitLabel(Unit);
		if (const FMMOMobInfo* Mob = Bestiary ? Bestiary->Find(Unit) : nullptr; Mob && !Mob->Name.IsEmpty()) { Label = Mob->Name.ToString(); } // translated
		if (const AMMOPlayerCharacter* Other = Cast<AMMOPlayerCharacter>(Unit); Other && Other->GetAchievements() && !Other->GetAchievements()->GetActiveTitle().IsEmpty())
		{
			Label += TEXT(" ") + Other->GetAchievements()->GetActiveTitle().ToString();
		}
		Text(Label, X, Y - 15.f, 8.5f, Name, 0.5f, true);
		if (UMMOStatusComponent::Find(Unit)) { DrawStatuses(Unit, X, Y - 48.f, 30.f, 0.5f, false); }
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
	FVector Tree;
	const bool bTree = !Thing && Player->GetProfessions()->FindTree(Tree);
	if (!Thing && !bTree) { return; }
	FString Message;
	EMMOIcon Symbol = EMMOIcon::Bag;
	FLinearColor Color(1.f, 0.9f, 0.6f);
	const FString Key = KeyOf(EMMOCommand::Interact);
	const FString Fell = Say(NSLOCTEXT("MMOHUD", "NFellTheTree", "[{0}]  fell the tree"), *Key);
	if (bTree) { Symbol = EMMOIcon::Leaf; Message = Fell; }
	else if (const AMMOResourceNode* Node = Cast<AMMOResourceNode>(Thing))
	{
		Symbol = Node->Kind == EMMOWork::Mine ? EMMOIcon::Hammer : EMMOIcon::Leaf;
		Message = Node->Kind == EMMOWork::Chop ? Fell : Node->Kind == EMMOWork::Mine ? Say(NSLOCTEXT("MMOHUD", "NMineN", "[{0}]  mine {1}"), *Key, *Node->DisplayName.ToString()) : Say(NSLOCTEXT("MMOHUD", "NPickN", "[{0}]  pick {1}"), *Key, *Node->DisplayName.ToString());
		const UMMOProfessionComponent* Work = Player->GetProfessions();
		if (!MMOProfessions::CanDo(Work->GetProfession(), Node->Kind) || Work->GetSkill() < Node->Skill)
		{
			Color = FLinearColor(0.75f, 0.45f, 0.4f);
			if (Node->Skill > 0) { Message += Say(NSLOCTEXT("MMOHUD", "SkillNNeeded", "  (skill {0})"), Node->Skill); }
		}
	}
	else if (const AMMOMount* Mount = Cast<AMMOMount>(Thing))
	{
		Symbol = EMMOIcon::Horse;
		if (const AMMOTrain* Train = Cast<AMMOTrain>(Mount))
		{
			Symbol = EMMOIcon::Gear;
			const FString Station = Train->GetStationName().ToString();
			if (Player->GetMount() != Mount) { Message = Say(NSLOCTEXT("MMOHUD", "NNBoardDepartsInNS", "[{0}]  {1}: board   (departs in {2} s)"), *Key, *Mount->DisplayName.ToString(), FString::Printf(TEXT("%.0f"), Train->GetSecondsLeft())); }
			else if (Train->IsHalting()) { Message = Say(NSLOCTEXT("MMOHUD", "NNGetOffDepartsInNS", "{0}   [{1}]  get off   (departs in {2} s)"), *Station, *Key, FString::Printf(TEXT("%.0f"), Train->GetSecondsLeft())); }
			else { Message = Say(NSLOCTEXT("MMOHUD", "NextStopNInNSNJumpOff", "Next stop: {0} in {1} s   [{2}]  jump off"), *Station, FString::Printf(TEXT("%.0f"), Train->GetSecondsLeft()), *Key); }
		}
		else if (Player->GetMount() != Mount) { Message = Mount->GetRider(0) ? Say(NSLOCTEXT("MMOHUD", "NRideAlongN", "[{0}]  {1}: ride along"), *Key, *Mount->DisplayName.ToString()) : Say(NSLOCTEXT("MMOHUD", "NMountN", "[{0}]  {1}: mount"), *Key, *Mount->DisplayName.ToString()); }
		else if (Mount->bCanFly && !Player->IsPassenger()) { Message = Say(NSLOCTEXT("MMOHUD", "NAscendNDescendNDismount", "[{0}] ascend    [{1}] descend    [{2}] dismount"), *KeyOf(EMMOCommand::Jump), *KeyOf(EMMOCommand::Crouch), *Key); }
		else { Message = Say(NSLOCTEXT("MMOHUD", "NDismount", "[{0}]  dismount"), *Key); }
	}
	else if (const AMMOPortal* Portal = Cast<AMMOPortal>(Thing))
	{
		Symbol = EMMOIcon::Eye;
		Color = FLinearColor(0.7f, 0.85f, 1.f);
		const FString Verb = Portal->Kind == EMMOPortalKind::Exit ? Say(NSLOCTEXT("MMOHUD", "VerbLeave", "Leave")) : Portal->Kind == EMMOPortalKind::Arena ? Say(NSLOCTEXT("MMOHUD", "VerbSignUp", "Sign up")) : Portal->Kind == EMMOPortalKind::GroupBoard ? Say(NSLOCTEXT("MMOHUD", "VerbRead", "Read"))
			: Portal->Kind == EMMOPortalKind::Guild || Portal->Kind == EMMOPortalKind::Auction || Portal->Kind == EMMOPortalKind::Trainer ? Say(NSLOCTEXT("MMOHUD", "VerbTalk", "Talk")) : Say(NSLOCTEXT("MMOHUD", "VerbEnter", "Enter"));
		const AMMOInstance* Inside = Player->GetInstance();
		Message = Say(NSLOCTEXT("MMOHUD", "KeyVerbPlace", "[{0}]  {1}: {2}"), *Key, *Verb, Portal->Kind == EMMOPortalKind::Exit && Inside ? *Inside->DisplayName.ToString() : *Portal->DisplayName.ToString());
	}
	else if (const AMMOItemPickup* Pickup = Cast<AMMOItemPickup>(Thing))
	{
		const FMMOItemDef Item = Player->GetInventory() ? Player->GetInventory()->GetItemDef(Pickup->ItemId) : FMMOItemDef();
		Message = Say(NSLOCTEXT("MMOHUD", "NPickUpN", "[{0}]  pick up {1}"), *Key, *(Pickup->Count > 1 ? FString::Printf(TEXT("%d x %s"), Pickup->Count, *Item.DisplayName.ToString()) : Item.DisplayName.ToString()));
		Color = MMOGetRarityColor(Item.Rarity);
	}
	else if (const AMMOVendor* Board = Cast<AMMOVendor>(Thing); Board && Board->bContractBoard) { Symbol = EMMOIcon::Scroll; Message = Say(NSLOCTEXT("MMOHUD", "NViewContracts", "[{0}]  view contracts"), *Key); }
	else { Symbol = EMMOIcon::Coin; Message = Say(NSLOCTEXT("MMOHUD", "NTrade", "[{0}]  trade"), *Key); }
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
	const FString Accept = Say(NSLOCTEXT("MMOHUD", "NAccept", "   [{0}] accept"), *KeyOf(EMMOCommand::PartyAccept));
	if (const UMMODuelComponent* D = Player->GetDuel())
	{
		if (!D->GetLastResult().IsEmpty()) { Line(EMMOIcon::Duel, D->GetLastResult(), FLinearColor(1.f, 0.85f, 0.45f)); }
		else if (D->IsDueling()) { Line(EMMOIcon::Duel, Say(NSLOCTEXT("MMOHUD", "DuelAgainstN", "Duel against {0}"), D->GetOpponent() ? UnitLabel(D->GetOpponent()) : FString(TEXT("?"))), FLinearColor(1.f, 0.4f, 0.3f)); }
		else if (D->HasPendingChallenge()) { Line(EMMOIcon::Duel, D->GetPendingChallengerName() + Say(NSLOCTEXT("MMOHUD", "ChallengesYouToADuel", " challenges you to a duel")) + Accept, FLinearColor(1.f, 0.6f, 0.4f)); }
	}
	if (Player->GetGuild() && Player->GetGuild()->HasPendingInvite()) { Line(EMMOIcon::Shield, Say(NSLOCTEXT("MMOHUD", "InvitationToTheGuild", "Invitation to the guild ")) + Player->GetGuild()->GetPendingGuildName() + Accept, FLinearColor(0.65f, 0.85f, 1.f)); }
	if (Player->GetTrade() && Player->GetTrade()->HasPendingRequest()) { Line(EMMOIcon::Trade, Player->GetTrade()->GetPendingTraderName() + Say(NSLOCTEXT("MMOHUD", "WantsToTrade", " wants to trade")) + Accept, FLinearColor(0.75f, 1.f, 0.65f)); }
	if (Player->GetParty() && Player->GetParty()->HasPendingInvite()) { Line(EMMOIcon::Party, Player->GetParty()->GetPendingInviterName() + Say(NSLOCTEXT("MMOHUD", "InvitesYouToTheParty", " invites you to the party")) + Accept, FLinearColor(0.65f, 1.f, 0.65f)); }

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
		{ EMMOCommand::Talents, EMMOIcon::Star }, { EMMOCommand::Achievements, EMMOIcon::Trophy }, { EMMOCommand::Guild, EMMOIcon::Shield }, { EMMOCommand::Professions, EMMOIcon::Hammer }, { EMMOCommand::Map, EMMOIcon::Eye } };
	const bool bNarrow = ViewW < 1960.f; // 16:9 is always 1600 wide here: two rows, otherwise they would lie on the ability bars
	const float Size = bNarrow ? 38.f : 46.f, Gap = bNarrow ? 4.f : 6.f, Edge = bNarrow ? 12.f : 24.f, Rim = bNarrow ? 8.f : 10.f;
	const int32 Num = UE_ARRAY_COUNT(Entries) + 2; // and the characters and the menu, which have no command of their own
	const int32 Rows = bNarrow ? 2 : 1, PerRow = FMath::DivideAndRoundUp(Num, Rows);
	const float W = PerRow * Size + (PerRow - 1) * Gap, H = Rows * Size + (Rows - 1) * Gap;
	const float Left = ViewW - W - Edge, Top = ViewH - H - Edge;
	Tile(PanelMaterial, Left - Rim, Top - Rim, W + Rim * 2.f, H + Rim * 2.f, FLinearColor(1.f, 1.f, 1.f, 0.9f), 1);
	for (int32 i = 0; i < Num; ++i)
	{
		// A row that is not full ends at the right.
		const int32 Cell = i + Rows * PerRow - Num;
		const float X = Left + (Cell % PerRow) * (Size + Gap), Y = Top + (Cell / PerRow) * (Size + Gap);
		const bool bMenu = i == Num - 1;
		const bool bPeople = i == Num - 2;
		const EMMOCommand Command = bMenu ? EMMOCommand::Menu : bPeople ? EMMOCommand::Count : Entries[i].Key;
		const FString Name = bMenu ? FString(TEXT("menu_toggle")) : bPeople ? FString(TEXT("chars_toggle")) : FString::Printf(TEXT("cmd_%d"), int32(Command));
		Tile(SlotMaterial, X, Y, Size, Size, FLinearColor(0.6f, 0.45f, 0.22f), (IsHovered(Name) ? 1 : 0) + 2);
		Box(Name, X, Y, Size, Size);
		Icon(bMenu ? EMMOIcon::Gear : bPeople ? EMMOIcon::Person : Entries[i].Value, X + 7.f, Y + 7.f, Size - 14.f, FLinearColor(0.95f, 0.78f, 0.5f));
		if (!bPeople) { Text(KeyOf(Command), X + Size - 5.f, Y + Size - 16.f, 7.5f, FLinearColor(1.f, 0.9f, 0.6f), 1.f, true); }
		const int32 Points = Command == EMMOCommand::Talents && Player->GetTalents()
			? Player->GetTalents()->GetAvailablePoints() + (Player->GetClasses() ? Player->GetClasses()->GetFreePoints(Player->GetClasses()->GetCurrentIndex()) : 0) : 0;
		if (Points > 0)
		{
			Icon(EMMOIcon::Dot, X + Size - 18.f, Y - 6.f, 24.f, FLinearColor(0.9f, 0.1f, 0.05f));
			Text(FString::FromInt(Points), X + Size - 6.f, Y - 3.f, 9.f, FLinearColor::White, 0.5f, true);
		}
		if (IsHovered(Name)) { Text(bPeople ? Say(NSLOCTEXT("MMOHUD", "Characters", "Characters")) : FMMOControls::Info(Command).Label.ToString(), X + Size * 0.5f, Y - 32.f, 10.f, FLinearColor(1.f, 0.9f, 0.7f), 0.5f, true); }
	}
	if (Player->GetWeaponComponent()) { Money(Player->GetWeaponComponent()->GetGold(), ViewW - 24.f, Top - 34.f - (bInventoryOpen ? 9999.f : 0.f), 11.f, 1.f); }
}

void AMMOHUD::DrawPartyFrames(AMMOPlayerCharacter* Player)
{
	const UMMOPartyComponent* Party = Player->GetParty();
	if (!Party || !Party->IsInParty()) { return; }
	float Y = 170.f;
	const float X = 18.f, W = 210.f;
	for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
	{
		if (!Member || Member == Player || !Member->Attributes) { continue; }
		const UAttributeSetBase& A = *Member->Attributes;
		const FString Name = FString::Printf(TEXT("member_%d"), Member->GetUniqueID());
		Tile(PanelMaterial, X, Y, W, 56.f, FLinearColor(1.f, 1.f, 1.f, Member == Player->GetCurrentTarget() || IsHovered(Name) ? 1.f : 0.8f), 1);
		Box(Name, X, Y, W, 56.f);
		DrawStatuses(Member, X + W + 4.f, Y + 6.f, 24.f);
		Text(Fit(UnitLabel(Member), 9.5f, 140.f, true), X + 12.f, Y + 6.f, 9.5f, FLinearColor(0.8f, 0.9f, 1.f), 0.f, true);
		Text(Say(NSLOCTEXT("MMOHUD", "LevelN", "Level {0}"), Member->GetProgression() ? Member->GetProgression()->Level : 1), X + W - 12.f, Y + 7.f, 8.f, FLinearColor(1.f, 0.85f, 0.45f), 1.f);
		Bar(X + 10.f, Y + 24.f, W - 20.f, 13.f, A.GetHealth() / FMath::Max(1.f, A.GetMaxHealth()), PlayerHealthColor);
		Bar(X + 10.f, Y + 39.f, W - 20.f, 9.f, A.GetMana() / FMath::Max(1.f, A.GetMaxMana()), ManaColor);
		Y += 62.f;
	}
	if (Party->IsLeader())
	{
		Button(Party->GetLootMode() == EMMOLootMode::RoundRobin ? Say(NSLOCTEXT("MMOHUD", "LootTakeTurns", "Loot: take turns")) : Say(NSLOCTEXT("MMOHUD", "LootFreeForAll", "Loot: free for all")), X, Y, W, 26.f, TEXT("loot_mode"));
		Y += 30.f;
	}
	Text(Say(NSLOCTEXT("MMOHUD", "NInviteNLeave", "[{0}] invite   [{1}] leave"), *KeyOf(EMMOCommand::PartyInvite), *KeyOf(EMMOCommand::PartyLeave)), X + 4.f, Y, 8.f, FLinearColor(0.65f, 0.68f, 0.75f));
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
	bInventoryOpen = bStoreOpen = bQuestLogOpen = bTalentsOpen = bAchievementsOpen = bGuildOpen = bArenaOpen = bMapOpen = bGroupsOpen = bContractsOpen = bCharactersOpen = bProfessionsOpen = bAuctionOpen = false;
	Typing = ETyping::Nothing;
}

void AMMOHUD::ToggleMenu()
{
	Menu = Menu == EMenu::None ? EMenu::Main : EMenu::None;
}

void AMMOHUD::OnEscape()
{
	if (IsTyping()) { Typing = ETyping::Nothing; return; }
	if (Menu == EMenu::Controls) { Menu = EMenu::Main; }
	else if (Menu == EMenu::Main) { Menu = EMenu::None; }
	else if (IsAnyWindowOpen()) { CloseWindows(); }
	else if (AMMOPlayerController* PC = Cast<AMMOPlayerController>(GetOwningPlayerController()); PC && PC->DropTarget()) {}
	else { Menu = EMenu::Main; }
}

void AMMOHUD::ToggleCharacters()
{
	const bool bOpen = !bCharactersOpen;
	CloseWindows();
	Menu = EMenu::None;
	bCharactersOpen = bOpen;
	DeleteAsk.Invalidate();
}

void AMMOHUD::ToggleContracts()
{
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	const bool bOpen = !bContractsOpen && Player && Player->GetCurrentVendor() && Player->GetCurrentVendor()->bContractBoard;
	CloseWindows();
	bContractsOpen = bOpen;
	ContractPage = 0;
	if (!bOpen || !UMMOContractSubsystem::Get(this) || !Player->GetProgression()) { return; }
	// On the page with the work that fits the own level.
	const TArray<FMMOContract>& All = UMMOContractSubsystem::Get(this)->GetAll();
	for (int32 i = 0; i < All.Num() && All[i].GetLevel() < Player->GetProgression()->Level; ++i) { ContractPage = i / ContractsPerPage; }
}

void AMMOHUD::ToggleGroups()
{
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	const bool bOpen = !bGroupsOpen && Player && AMMOPortal::FindNear(*Player, EMMOPortalKind::GroupBoard, 0.f);
	CloseWindows();
	bGroupsOpen = bOpen;
	GroupsRead = 0.0;
}

void AMMOHUD::ToggleArena()
{
	const AMMOPlayerCharacter* Player = GetOwningMMOCharacter();
	bArenaOpen = !bArenaOpen && Player && AMMOPortal::FindNear(*Player, EMMOPortalKind::Arena, 0.f);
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
	TalentPage = -1;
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
	if (Name == TEXT("cmd_map")) { ToggleMap(); return; }
	if (Name.StartsWith(TEXT("cmd_")))
	{
		Menu = EMenu::None;
		PC->RunCommand(EMMOCommand(FCString::Atoi(*Name.RightChop(4))));
		return;
	}
	if (Name.StartsWith(TEXT("bind_"))) { PC->WaitForKey(EMMOCommand(FCString::Atoi(*Name.RightChop(5)))); return; }
	if (Name.StartsWith(TEXT("switch_bar_"))) { PC->SetAbilityBar(FCString::Atoi(*Name.RightChop(11))); return; }
	if (Name.StartsWith(TEXT("ability_"))) { const int32 Slot = FCString::Atoi(*Name.RightChop(8)); if (AMMOPlayerController* Mine = Cast<AMMOPlayerController>(PlayerOwner)) { Mine->UseAbility(Slot); } else { Player->ActivateAbilitySlot(Slot); } return; }
	if (Name == TEXT("menu_toggle"))   { ToggleMenu(); return; }
	if (Name.StartsWith(TEXT("prof_"))) { OnProfessionsClick(Player, Name); return; }
	if (Name.StartsWith(TEXT("auc_")))  { OnAuctionClick(Player, Name); return; }
	if (Name.StartsWith(TEXT("mat_")))  { return; }
	if (Name.StartsWith(TEXT("matsell_")))
	{
		const TArray<FMMOSupply>& All = Player->GetProfessions()->GetMaterials();
		const int32 Index = FCString::Atoi(*Name.RightChop(8));
		const bool bAll = PC->IsInputKeyDown(EKeys::LeftShift) || PC->IsInputKeyDown(EKeys::RightShift);
		if (All.IsValidIndex(Index)) { Player->GetProfessions()->Server_SellMaterial(All[Index].ItemId, bAll ? All[Index].Count : 1); }
		return;
	}
	if (Name.StartsWith(TEXT("chars_"))) { OnCharactersClick(Player, Name); return; }
	if (Name == TEXT("menu_controls")) { Menu = EMenu::Controls; return; }
	if (Name == TEXT("menu_language")) { FMMOLanguage::Next(); return; }
	if (Name == TEXT("menu_look"))     { UMMOLookComponent::Next(); return; }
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
	else if (Name.StartsWith(TEXT("arena_join_"))) { if (Player->GetArena()) { Player->GetArena()->Server_Join(FCString::Atoi(*Name.RightChop(11))); } }
	else if (Name == TEXT("arena_leave")) { if (Player->GetArena()) { Player->GetArena()->Server_Leave(); } }
	else if (Name.StartsWith(TEXT("group_goal_"))) { GroupGoal = FCString::Atoi(*Name.RightChop(11)); }
	else if (Name.StartsWith(TEXT("group_")) && Player->GetGroupFinder())
	{
		const TArray<TPair<FName, FText>> Goals = UMMOGroupFinderComponent::GetGoals(GetWorld());
		if (Goals.IsEmpty()) { return; }
		const FName Goal = Goals[FMath::Clamp(GroupGoal, 0, Goals.Num() - 1)].Key;
		UMMOGroupFinderComponent& Finder = *Player->GetGroupFinder();
		if (Name == TEXT("group_offer")) { Finder.Server_Offer(Goal); }
		else if (Name == TEXT("group_search")) { Finder.Server_Search(Goal); }
		else if (Name == TEXT("group_withdraw")) { Finder.Server_Withdraw(); }
		else if (Name.StartsWith(TEXT("group_join_"))) { Finder.Server_Join(FCString::Atoi(*Name.RightChop(11))); }
		GroupsRead = 0.0; // look again at once
	}
	else if (Name == TEXT("close_groups")) { bGroupsOpen = false; }
	else if (Name == TEXT("close_contracts")) { bContractsOpen = false; }
	else if (Name == TEXT("contracts_back")) { --ContractPage; }
	else if (Name == TEXT("contracts_next")) { ++ContractPage; }
	else if (Name == TEXT("close_map")) { bMapOpen = false; }
	else if (Name == TEXT("close_arena")) { bArenaOpen = false; }
	else if (Name.StartsWith(TEXT("member_")))
	{
		// Healers pick their friends here.
		const uint32 Id = uint32(FCString::Atoi64(*Name.RightChop(7)));
		for (AMMOPlayerCharacter* Member : Player->GetParty() ? Player->GetParty()->GetPartyMembers() : TArray<AMMOPlayerCharacter*>())
		{
			if (Member && Member->GetUniqueID() == Id && GetMMOController() && GetMMOController()->GetTargeting()) { GetMMOController()->GetTargeting()->SelectTarget(Member); }
		}
	}
	else if (Name.StartsWith(TEXT("tree_page_"))) { TalentPage = FCString::Atoi(*Name.RightChop(10)); }
	else if (Name.StartsWith(TEXT("tree_branch_")))
	{
		FString Class, Branch;
		if (Player->GetClasses() && Name.RightChop(12).Split(TEXT("_"), &Class, &Branch)) { Player->GetClasses()->Server_ChooseBranch(FCString::Atoi(*Class), FCString::Atoi(*Branch)); }
	}
	else if (Name.StartsWith(TEXT("tree_reset_"))) { if (Player->GetClasses()) { Player->GetClasses()->Server_ResetClass(FCString::Atoi(*Name.RightChop(11))); } }
	else if (Name.StartsWith(TEXT("tree_node_")))
	{
		FString Class, Talent;
		if (Player->GetClasses() && Name.RightChop(10).Split(TEXT("_"), &Class, &Talent)) { Player->GetClasses()->Server_Invest(FCString::Atoi(*Class), FCString::Atoi(*Talent)); }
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
				const FString Nm = Say(NSLOCTEXT("MMOHUD", "NSGuild", "{0}'s Guild"), (Player->GetPlayerState() && !Player->GetPlayerState()->GetPlayerName().IsEmpty()) ? *Player->GetPlayerState()->GetPlayerName() : *Player->GetName());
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
	FName Id = EconomyItem(Name, *Player);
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

