// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MMOHUD.generated.h"

class AMMOPlayerCharacter;
class AUnitBase;
class UMaterialInterface;
class UFont;
struct FMMOItemDef;
enum class EMMOIcon : uint8;

/**
 * The whole interface, drawn on the canvas: frames for player, target and group, action bar, name plates and all
 * windows. Purely presentational and local; it reads replicated state and sends clicks as requests.
 *
 * Every surface is a user interface material, so a game changes the look by exchanging the materials below. They get
 * no parameters but the tile itself: the vertex colour is the tint, the whole number in front of the texture coordinate's
 * U carries a value (a symbol, flags or a fraction in thousandths) and the one in front of V the scale in percent.
 *
 * Positions are in units of a 900 high screen and scaled to the window.
 */
UCLASS()
class MMOMODULE_API AMMOHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	/** Toggle the inventory/equipment panel . Called from the controller. */
	void ToggleInventory();

	bool IsInventoryOpen() const { return bInventoryOpen; }

	/** Toggle the vendor store panel. No-op (stays closed) unless the player is at a vendor. */
	void ToggleStore();

	bool IsStoreOpen() const { return bStoreOpen; }

	/** Toggle the quest log panel. */
	void ToggleQuestLog();

	bool IsQuestLogOpen() const { return bQuestLogOpen; }

	/** Toggle the talent panel. */
	void ToggleTalents();

	bool IsTalentsOpen() const { return bTalentsOpen; }

	/** Toggle the achievements/titles panel. */
	void ToggleAchievements();

	bool IsAchievementsOpen() const { return bAchievementsOpen; }

	/** Toggle the guild panel. */
	void ToggleGuild();

	bool IsGuildOpen() const { return bGuildOpen; }

	/** Escape: cancels, goes back or closes what is open; with nothing open it shows the menu. */
	void OnEscape();
	void ToggleMenu();
	bool IsMenuOpen() const { return Menu != EMenu::None; }
	bool IsControlsOpen() const { return Menu == EMenu::Controls; }
	bool IsAnyWindowOpen() const { return bInventoryOpen || bStoreOpen || bQuestLogOpen || bTalentsOpen || bAchievementsOpen || bGuildOpen; }

	/** The pointer is over a window or a button, so a click is not meant for the world. */
	bool IsPointerOnUI() const { return bOverPanel || !HoveredBox.IsNone(); }

	/** A short message in the middle of the screen, e.g. why an ability did not work. */
	void ShowNotice(const FText& Text);

	/** The figure in the inventory window, for tests. */
	class AMMOPreviewStage* GetPreview() const { return Preview; }

	AMMOHUD();
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** AHUD click routing for the inventory/store hitboxes ("equip_<slot>" / "bag_<index>" / "buy_<index>"). */
	virtual void NotifyHitBoxClick(FName BoxName) override;

	/** Hover tracking for item tooltips. */
	virtual void NotifyHitBoxBeginCursorOver(FName BoxName) override;
	virtual void NotifyHitBoxEndCursorOver(FName BoxName) override;

	// --- Look -------------------------------------------------------------------------------
	/** Additional size, on top of the automatic scaling with the window. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD", meta = (ClampMin = "0.5", ClampMax = "2")) float InterfaceScale = 1.f;
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") TObjectPtr<UFont> TextFont;
	/** Window background. U: 0 window, 1 plain box, 2 heading. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> PanelMaterial;
	/** Square slot. Tint: rarity. U: 1 hovered + 2 filled + 4 not usable. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> SlotMaterial;
	/** Symbol U of the sheet, see EMMOIcon. V: 1 = grey. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> IconMaterial;
	/** U: thousandths still to wait. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> CooldownMaterial;
	/** U: thousandths filled. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> BarMaterial;
	/** U: 1 hovered. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> ButtonMaterial;
	/** Around the selected target. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> ReticleMaterial;
	/** Shows the figure in the inventory window. Texture parameter: Figure. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD|Materials") TObjectPtr<UMaterialInterface> FigureMaterial;

	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor HealthColor = FLinearColor(0.75f, 0.07f, 0.05f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor PlayerHealthColor = FLinearColor(0.12f, 0.6f, 0.12f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor ManaColor = FLinearColor(0.06f, 0.24f, 0.85f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor XPColor = FLinearColor(0.42f, 0.16f, 0.75f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor CastBarColor = FLinearColor(0.95f, 0.55f, 0.08f, 1.f);
	/** Enemies within this distance get a floating name plate. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float NameplateRange = 4000.f;

private:
	AMMOPlayerCharacter* GetOwningMMOCharacter() const;
	class AMMOPlayerController* GetMMOController() const;

	// --- Drawing, all in interface units (MMOHUDDraw.cpp) ---
	void Tile(UMaterialInterface* Material, float X, float Y, float W, float H, const FLinearColor& Color, int32 U = 0, int32 V = -1);
	void Picture(class UTexture* Texture, float X, float Y, float W, float H);
	/** Align: 0 left, 0.5 centred, 1 right. Returns the width. */
	float Text(const FString& String, float X, float Y, float Size, const FLinearColor& Color = FLinearColor::White, float Align = 0.f, bool bBold = false);
	float TextWidth(const FString& String, float Size, bool bBold = false) const;
	/** Shortens with dots until it fits. */
	FString Fit(const FString& String, float Size, float Width, bool bBold = false) const;
	void Box(const FString& Name, float X, float Y, float W, float H, int32 Priority = 1);
	bool IsHovered(const FString& Name) const { return HoveredBox == FName(*Name); }
	void Icon(EMMOIcon Symbol, float X, float Y, float Size, const FLinearColor& Color = FLinearColor::White, bool bGrey = false);
	void ItemIcon(const FMMOItemDef& Item, float X, float Y, float Size);
	void Bar(float X, float Y, float W, float H, float Fraction, const FLinearColor& Color, const FString& Label = FString());
	/** Background of a window. It keeps clicks from reaching the world and carries title and close button. */
	void Window(const FString& Title, EMMOIcon Symbol, float X, float Y, float W, float H, const TCHAR* CloseBox = nullptr);
	void Heading(const FString& Title, float X, float Y, float W);
	void Button(const FString& Label, float X, float Y, float W, float H, const FString& Name, const FLinearColor& Color = FLinearColor(0.05f, 0.11f, 0.2f, 1.f));
	void IconButton(EMMOIcon Symbol, float X, float Y, float Size, const FString& Name, const FLinearColor& Color);
	/** A square slot with an item, or with a faint symbol of what belongs there. */
	void ItemSlot(const FString& Name, float X, float Y, float Size, const FMMOItemDef* Item, EMMOIcon Empty, bool bUsable = true);
	void Money(int32 Amount, float X, float Y, float Size, float Align = 0.f, bool bEnough = true);
	/** Interface units per pixel of the window; the size of the window in interface units; the pointer. */
	float UnitScale = 1.f, ViewW = 1600.f, ViewH = 900.f;
	FVector2D Pointer = FVector2D::ZeroVector;

	// --- Always visible (MMOHUD.cpp) ---
	void DrawActionBar(AMMOPlayerCharacter* Player);
	void DrawPlayerFrame(AMMOPlayerCharacter* Player);
	void DrawTarget(AMMOPlayerCharacter* Player);
	void DrawCastBar(AMMOPlayerCharacter* Player);
	void DrawNameplates(AMMOPlayerCharacter* Player);
	void DrawPrompt(AMMOPlayerCharacter* Player);
	void DrawQuestMarkers(AMMOPlayerCharacter* Player);
	void DrawPartyFrames(AMMOPlayerCharacter* Player);
	void DrawMessages(AMMOPlayerCharacter* Player);
	void DrawMenuBar(AMMOPlayerCharacter* Player);

	// --- Windows (MMOHUDWindows.cpp) ---
	void DrawInventory(AMMOPlayerCharacter* Player);
	void DrawStore(AMMOPlayerCharacter* Player);
	void DrawQuestLog(AMMOPlayerCharacter* Player);
	void DrawTalents(AMMOPlayerCharacter* Player);
	void DrawAchievements(AMMOPlayerCharacter* Player);
	void DrawGuild(AMMOPlayerCharacter* Player);
	void DrawTrade(AMMOPlayerCharacter* Player);
	void DrawMenu();
	void DrawControls();
	void DrawTooltip(AMMOPlayerCharacter* Player);
	/** The bag as a grid of square slots, as large as the space allows. */
	void BagGrid(const class UMMOInventoryComponent& Bag, const TCHAR* Prefix, float X, float Y, float W, float H);

	/** Resolve the item id + whether it's a store entry for a hovered/clicked box name. */
	bool ResolveBoxItem(FName BoxName, AMMOPlayerCharacter* Player, FMMOItemDef& OutItem, bool& bOutIsStore) const;
	void CloseWindows();

	enum class EMenu : uint8 { None, Main, Controls };
	EMenu Menu = EMenu::None;

	bool bInventoryOpen = false;
	bool bStoreOpen = false;
	bool bQuestLogOpen = false;
	bool bTalentsOpen = false;
	bool bAchievementsOpen = false;
	bool bGuildOpen = false;

	/** Hitbox the cursor is currently over (for the tooltip), or NAME_None. */
	FName HoveredBox = NAME_None;
	bool bOverPanel = false;

	FString Notice;
	double NoticeTime = -100.0;

	UPROPERTY(Transient) TObjectPtr<class AMMOPreviewStage> Preview;
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> Figure;
	float LastPointerX = 0.f;
};
