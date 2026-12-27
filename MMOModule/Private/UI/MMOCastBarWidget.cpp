// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOCastBarWidget.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ProgressBar.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"

void UMMOCastBarWidget::BuildTree()
{
	USizeBox* Size = WidgetTree->ConstructWidget<USizeBox>();
	Size->SetWidthOverride(Width);
	Size->SetHeightOverride(Height);
	WidgetTree->RootWidget = Size;
	UOverlay* All = WidgetTree->ConstructWidget<UOverlay>();
	Size->AddChild(All);
	auto Put = [All](UWidget* Widget, EHorizontalAlignment H, EVerticalAlignment V, const FMargin& Space)
	{
		UOverlaySlot* Where = All->AddChildToOverlay(Widget);
		Where->SetHorizontalAlignment(H);
		Where->SetVerticalAlignment(V);
		Where->SetPadding(Space);
		Widget->SetVisibility(ESlateVisibility::HitTestInvisible);
	};
	BarFrame = WidgetTree->ConstructWidget<UImage>();
	BarFrame->SetBrush(FSlateRoundedBoxBrush(FLinearColor(0.012f, 0.012f, 0.02f, 0.94f), 6.f, FLinearColor(0.55f, 0.38f, 0.14f), 1.5f));
	Put(BarFrame, HAlign_Fill, VAlign_Fill, FMargin(0.f));

	TimerBar = WidgetTree->ConstructWidget<UProgressBar>();
	FProgressBarStyle Style;
	Style.SetBackgroundImage(FSlateRoundedBoxBrush(FLinearColor(0.03f, 0.03f, 0.045f, 1.f), 3.f));
	Style.SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White, 3.f));
	Style.SetEnableFillAnimation(false);
	TimerBar->SetWidgetStyle(Style);
	Put(TimerBar, HAlign_Fill, VAlign_Fill, FMargin(Height + 1.f, 5.f, 6.f, 5.f));

	SpellIcon = WidgetTree->ConstructWidget<UImage>();
	Put(SpellIcon, HAlign_Left, VAlign_Center, FMargin(5.f, 0.f));

	auto Label = [this]()
	{
		UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>();
		FSlateFontInfo Font = Text->GetFont();
		Font.Size = 11;
		Font.OutlineSettings = FFontOutlineSettings(1, FLinearColor(0.f, 0.f, 0.f, 0.85f));
		Text->SetFont(Font);
		return Text;
	};
	SpellName = Label();
	Put(SpellName, HAlign_Center, VAlign_Center, FMargin(Height, 0.f, 44.f, 0.f));
	TimeLeft = Label();
	Put(TimeLeft, HAlign_Right, VAlign_Center, FMargin(0.f, 0.f, 13.f, 0.f));
}

TSharedRef<SWidget> UMMOCastBarWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget) { BuildTree(); }
	SetVisibility(ESlateVisibility::HitTestInvisible);
	return Super::RebuildWidget();
}

void UMMOCastBarWidget::Place(const FVector2D& Corner, float Scale)
{
	const float Dpi = FMath::Max(0.01f, UWidgetLayoutLibrary::GetViewportScale(this));
	SetPositionInViewport(Corner, true);
	SetDesiredSizeInViewport(FVector2D(Width, Height));
	SetRenderTransformPivot(FVector2D::ZeroVector);
	SetRenderScale(FVector2D(Scale / Dpi));
}

void UMMOCastBarWidget::Show(bool bShow)
{
	bShown = bShow;
	const ESlateVisibility Now = bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed;
	for (UWidget* Each : TArray<UWidget*>{ TimerBar, BarFrame, SpellName, TimeLeft }) { if (Each) { Each->SetVisibility(Now); } }
	if (SpellIcon && !bShow) { SpellIcon->SetVisibility(Now); }
}

bool UMMOCastBarWidget::IsAllHidden() const
{
	for (const UWidget* Each : TArray<const UWidget*>{ TimerBar, BarFrame, SpellName, TimeLeft, SpellIcon }) { if (Each && Each->IsVisible()) { return false; } }
	return true;
}

void UMMOCastBarWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);
	if (const UWorld* World = GetWorld()) { DeltaTime = World->GetDeltaSeconds(); } // casts run on the clock of the game, not on that of the interface
	const APlayerController* PC = GetOwningPlayer();
	AMMOPlayerCharacter* Player = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
	const AHUD* Hud = PC ? PC->GetHUD() : nullptr;
	if (!TimerBar) { return; }
	if (!Player || (Hud && !Hud->bShowHUD)) { bWasBusy = false; Fade = 0.f; Show(false); return; }
	if (OwnerCharacter.Get() != Player) { OwnerCharacter = Player; ApplyFrameStyle(); } // the parent's timer is not started: it reads the state of a unit

	FMMOCastView View;
	const bool bBusy = Player->GetCastView(View);
	if (bBusy)
	{
		// The end of the last one may still be fading.
		if (!bWasBusy || Fade > 0.f)
		{
			Fade = 0.f;
			SetRenderOpacity(1.f);
			Show(true);
		}
		Shown = LastProgress = View.Progress;
		LastSecondsLeft = View.SecondsLeft;
		TimerBar->SetPercent(Shown);
		TimerBar->SetFillColorAndOpacity(View.Color);
		if (SpellName) { SpellName->SetText(View.Name); }
		if (TimeLeft) { TimeLeft->SetText(FText::FromString(FString::Printf(TEXT("%.1f"), FMath::Max(0.f, View.SecondsLeft)))); }
		if (SpellIcon)
		{
			SpellIcon->SetVisibility(View.Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
			if (View.Icon) { SpellIcon->SetBrushFromTexture(View.Icon); SpellIcon->SetDesiredSizeOverride(FVector2D(Height - 10.f)); }
		}
	}
	else if (bWasBusy)
	{
		// The last picture before the end is a little short of it, on a client by the way of a packet, and by more the fewer pictures there are.
		const bool bDone = LastProgress > 0.93f || LastSecondsLeft <= DeltaTime * 1.5f + 0.02f;
		Fade = bDone ? 0.25f : 0.8f;
		if (bDone) { Shown = 1.f; TimerBar->SetPercent(1.f); }
		else
		{
			TimerBar->SetFillColorAndOpacity(InterruptedColor);
			if (SpellName) { SpellName->SetText(NSLOCTEXT("MMOHUD", "Interrupted", "Interrupted")); }
		}
		if (TimeLeft) { TimeLeft->SetText(FText::GetEmpty()); }
	}
	else if (Fade > 0.f)
	{
		Fade -= DeltaTime;
		SetRenderOpacity(FMath::Clamp(Fade / 0.25f, 0.f, 1.f));
		if (Fade <= 0.f) { Show(false); }
	}
	else if (bShown) { Show(false); }
	bWasBusy = bBusy;
}
