// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/UnitTimerWidget.h"
#include "MMOCastBarWidget.generated.h"

/**
 * The cast bar of the RTSUnitTemplate, for one player and on the screen instead of above a unit. It shows spells,
 * scrolls, meals and crafting, moves with every frame and turns red for a moment when something was interrupted.
 *
 * It needs no asset. For a look of your own make a widget Blueprint with this parent, with a progress bar TimerBar (and
 * if you like the images BarFrame and SpellIcon and the texts SpellName and TimeLeft), and enter it in the HUD under Cast Bar Class.
 * FrameStyles, DefaultFrameMaterial and DefaultFillMaterial work as in the parent.
 */
UCLASS()
class MMOMODULE_API UMMOCastBarWidget : public UUnitTimerWidget
{
	GENERATED_BODY()

public:
	/** Upper left corner and size in pixels of the window. */
	void Place(const FVector2D& Corner, float Scale);

	/** What it was made for, without the outside scale. */
	static constexpr float Width = 360.f;
	static constexpr float Height = 34.f;

	bool IsBarShown() const { return bShown; }
	/** For tests: no part of it can be seen. */
	bool IsAllHidden() const;
	float GetShownProgress() const { return Shown; }

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cast Bar") FLinearColor InterruptedColor = FLinearColor(0.8f, 0.06f, 0.04f);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;

	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> SpellName;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UTextBlock> TimeLeft;
	UPROPERTY(meta = (BindWidgetOptional)) TObjectPtr<UImage> SpellIcon;

private:
	void BuildTree();
	void Show(bool bShow);

	// Shown at first, so that the first frame without a cast hides every part.
	bool bShown = true, bWasBusy = false;
	float Shown = 0.f, LastProgress = 0.f, Fade = 0.f;
	float LastSecondsLeft = 0.f;
};
