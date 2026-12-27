// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Input/MMOControls.h"
#include "GameFramework/HUD.h"
#include "Economy/MMOAuctionTypes.h"
#include "Characters/MMOAppearance.h"
#include "MMOHUD.generated.h"

class AMMOPlayerCharacter;
class AUnitBase;
class UMMOClassComponent;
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

	/**
	 * For VR, where there is no screen to draw on: draws everything that is not bound to a place in the world into a
	 * texture. The pointer is in pixels of that texture. While this is used, the screen itself stays empty.
	 */
	void DrawTo(class UTextureRenderTarget2D& Texture, const FLinearColor& Background, const FVector2D& PointerAt);
	void SetOffscreen(bool bNew) { bOffscreen = bNew; }
	bool IsOffscreen() const { return bOffscreen; }
	/** Clicks what the pointer is on. False if there is nothing. */
	bool ClickPointer();
	/** What to print instead of the keys of a keyboard. */
	TMap<EMMOCommand, FString> KeyLabels;
	virtual void PostRender() override;

	/** The arena window. Only opens at an arena portal. */
	void ToggleArena();

	/** The notices of the inn. Only at a board. */
	void ToggleGroups();
	/** The quest board: contracts for the mobs of every area, by rank. */
	void ToggleContracts();
	bool IsContractsOpen() const { return bContractsOpen; }
	bool IsGroupsOpen() const { return bGroupsOpen; }

	/** The characters of the account: play another one, make a new one. */
	void ToggleCharacters();
	bool IsCharactersOpen() const { return bCharactersOpen; }
	/** The character creator is open. */
	bool IsCreating() const;
	/** The figure in it. Positive: closer. */
	void ZoomFigure(float Steps);
	const FMMOAppearance& GetPickedLook() const { return PickedLook; }
	const struct FMMORace* GetPickedRace() const;
	/** A name is being typed: every key goes to it. */
	bool IsTyping() const { return Typing != ETyping::Nothing && (Typing == ETyping::Price ? bAuctionOpen : bCharactersOpen); }
	void OnTyped(const FKey& Key, bool bShift);

	/** What the player can make, and at the craft master what can be learned. */
	void ToggleProfessions();
	bool IsProfessionsOpen() const { return bProfessionsOpen; }
	/** Only at the counter of an auction house. */
	void ToggleAuction();
	bool IsAuctionOpen() const { return bAuctionOpen; }

	void ToggleMap();
	bool IsMapOpen() const { return bMapOpen; }
	/** Positive: closer. */
	void ZoomMap(float Steps);
	bool IsArenaOpen() const { return bArenaOpen; }

	/** Toggle the guild panel. */
	void ToggleGuild();

	bool IsGuildOpen() const { return bGuildOpen; }

	/** Escape: cancels, goes back or closes what is open; with nothing open it shows the menu. */
	void OnEscape();
	void ToggleMenu();
	bool IsMenuOpen() const { return Menu != EMenu::None; }
	bool IsControlsOpen() const { return Menu == EMenu::Controls; }
	bool IsAnyWindowOpen() const { return bInventoryOpen || bStoreOpen || bQuestLogOpen || bTalentsOpen || bAchievementsOpen || bGuildOpen || bArenaOpen || bMapOpen || bGroupsOpen || bContractsOpen || bCharactersOpen || bProfessionsOpen || bAuctionOpen; }

	/** The pointer is over a window or a button, so a click is not meant for the world. */
	/** Everything that can be clicked in the last picture. */
	TArray<FName> GetBoxNames() const { TArray<FName> Names; for (const FHUDHitBox& Each : HitBoxMap) { Names.AddUnique(Each.GetName()); } return Names; }
	bool IsPointerOnUI() const { return bOverPanel || !HoveredBox.IsNone(); }

	/** A short message in the middle of the screen, e.g. why an ability did not work. */
	void ShowNotice(const FText& Text);

	/** The figure in the inventory window, for tests. */
	class AMMOPreviewStage* GetPreview() const { return Preview; }

	AMMOHUD();
	virtual void BeginPlay() override;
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
	/** The bar for casts, meals and crafting. None = drawn by the HUD itself, as in VR. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") TSubclassOf<class UMMOCastBarWidget> CastBarClass;
	/** Enemies within this distance get a floating name plate. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float NameplateRange = 4000.f;

	class UMMOCastBarWidget* GetCastBar() const { return CastBar; }

private:
	UPROPERTY(Transient) TObjectPtr<UMMOCastBarWidget> CastBar;
	AMMOPlayerCharacter* GetOwningMMOCharacter() const;
	class AMMOPlayerController* GetMMOController() const;

	// --- Drawing, all in interface units (MMOHUDDraw.cpp) ---
	void Tile(UMaterialInterface* Material, float X, float Y, float W, float H, const FLinearColor& Color, int32 U = 0, int32 V = -1);
	void Picture(class UTexture* Texture, float X, float Y, float W, float H, const FLinearColor& Color = FLinearColor::White);
	/** Align: 0 left, 0.5 centred, 1 right. Returns the width. */
	float Text(const FString& String, float X, float Y, float Size, const FLinearColor& Color = FLinearColor::White, float Align = 0.f, bool bBold = false);
	float TextWidth(const FString& String, float Size, bool bBold = false) const;
	/** Shortens with dots until it fits. */
	FString Fit(const FString& String, float Size, float Width, bool bBold = false) const;
	void Box(const FString& Name, float X, float Y, float W, float H, int32 Priority = 1);
	bool IsHovered(const FString& Name) const { return HoveredBox == FName(*Name); }
	void Icon(EMMOIcon Symbol, float X, float Y, float Size, const FLinearColor& Color = FLinearColor::White, bool bGrey = false);
	/** The picture of an ability, or its symbol while it has none. */
	void AbilityIcon(class UTexture2D* Texture, uint8 Symbol, float X, float Y, float Size, const FLinearColor& Color, bool bGrey = false);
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
	void DrawArena(AMMOPlayerCharacter* Player);
	/** Progress of a dungeon, teams and clock of an arena, waiting time in the queue. */
	void DrawInstance(AMMOPlayerCharacter* Player);
	/** Talents every class has. */
	void DrawGeneralTalents(AMMOPlayerCharacter* Player, float X, float Y, float W);
	/** The three subclasses of a class, side by side. */
	void DrawClassTree(AMMOPlayerCharacter* Player, int32 Class, float X, float Y, float W, float H);
	/** What is the matter with a unit, as a row of symbols. Returns its height. */
	/** Wanted: -1 all, 0 only helpful ones, 1 only harmful ones. Returns the height used. */
	float DrawStatuses(const AUnitBase* Unit, float X, float Y, float Size, float Align = 0.f, bool bTime = true, int32 Wanted = -1, int32 PerRow = 12);
	/** Statuses under the pointer explain themselves. */
	struct FStatusTip { FName Name; TWeakObjectPtr<const AUnitBase> Unit; int32 Index = 0; };
	TArray<FStatusTip> StatusTips;
	UPROPERTY(Transient) TObjectPtr<class UMMOBestiary> Bestiary;
	/** Open page of the talent window: a class, or the number of classes for the general ones. -1 = the current class. */
	int32 TalentPage = -1;
	void DrawAchievements(AMMOPlayerCharacter* Player);
	void DrawGuild(AMMOPlayerCharacter* Player);
	void DrawTrade(AMMOPlayerCharacter* Player);
	void DrawMenu();
	void DrawControls();
	void DrawTooltip(AMMOPlayerCharacter* Player);
	void OwnBuffs(AMMOPlayerCharacter* Player);
	void DrawMinimap(AMMOPlayerCharacter* Player);
	void DrawMap(AMMOPlayerCharacter* Player);
	void DrawGroups(AMMOPlayerCharacter* Player);
	void DrawContracts(AMMOPlayerCharacter* Player);
	void DrawCharacters(AMMOPlayerCharacter* Player);
	void OnCharactersClick(AMMOPlayerCharacter* Player, const FString& Name);
	void DrawMapView(AMMOPlayerCharacter* Player, const struct FMMOMapView& View, bool bNames);
	void DrawArrow(const FVector2D& At, float Yaw, float Size, const FLinearColor& Color);
	/** The bag as a grid of square slots, as large as the space allows. */
	void BagGrid(const class UMMOInventoryComponent& Bag, const TCHAR* Prefix, float X, float Y, float W, float H, const TCHAR* Materials = nullptr, const TCHAR* Supplies = nullptr);

	// --- Professions and auction house (MMOHUDEconomy.cpp) ---
	void DrawProfessions(AMMOPlayerCharacter* Player);
	void OnProfessionsClick(AMMOPlayerCharacter* Player, const FString& Name);
	void DrawAuction(AMMOPlayerCharacter* Player);
	void OnAuctionClick(AMMOPlayerCharacter* Player, const FString& Name);
	void OnPriceTyped(const FKey& Key);
	/** What has just been gathered or made. */
	void DrawGains(AMMOPlayerCharacter* Player);
	TArray<FName> ShownRecipes(const class UMMOProfessionComponent& Work) const;
	/** The item behind a box of these windows, or none. */
	FName EconomyItem(const FString& Name, const AMMOPlayerCharacter& Player) const;
	int32 HaveToSell(const AMMOPlayerCharacter& Player) const;
	bool bProfessionsOpen = false, bAuctionOpen = false, bForgetAsk = false, bPriceFresh = false;
	int32 RecipeTier = 0;
	FName PickedRecipe;
	EMMOAuctionPage AuctionPage = EMMOAuctionPage::All;
	int32 AuctionIndex = 0;
	double AuctionRead = 0.0;
	/** Buying asks once more. */
	FGuid BuyAsk;
	EMMOAuctionSource SellFrom = EMMOAuctionSource::Bag;
	FName SellItem;
	int32 SellIndex = 0, SellCount = 1, SellPrice = 1;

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
	bool bOffscreen = false, bDrawingOffscreen = false;
	FString KeyOf(EMMOCommand Command) const;
	bool bGuildOpen = false;
	bool bArenaOpen = false;
	bool bMapOpen = false;
	bool bGroupsOpen = false;
	bool bContractsOpen = false;
	bool bCharactersOpen = false;
	enum class ETyping : uint8 { Nothing, NewName, Rename, Price };
	ETyping Typing = ETyping::Nothing;
	/** Whether the class of the player may use it. */
	bool Suits(const FMMOItemDef& Item) const;
	FString Typed;
	/** For the new character. */
	int32 PickedClass = -1, PickedRace = 0;
	/** Above the middle of a unit. */
	static float TopOf(const AActor& Unit);

	// --- Character creator (MMOHUDCreator.cpp) ---
	void BeginCreator(const AMMOPlayerCharacter& Player);
	/** True if it was one of its buttons. */
	bool OnCreatorClick(const FString& What, const FString& Id);
	void DrawCreator(AMMOPlayerCharacter* Player);
	void DrawFigure(AMMOPlayerCharacter* Player, float X, float Y, float W, float H);
	/** The list on the left at X, the explanation on the right at RX. */
	void DrawRaceStep(const UMMOClassComponent& Classes, float X, float Y, float W, float RX, float RW, float H);
	void DrawLookStep(float X, float Y, float W, float RX, float RW, float H);
	void DrawClassStep(const UMMOClassComponent& Classes, float X, float Y, float W, float RX, float RW, float H);
	void Stepper(const FString& Label, const FString& Field, const FString& Shown, int32 Value, int32 Num, float X, float Y, float W);
	void Swatches(const FString& Label, const FString& Field, const TArray<FLinearColor>& Colors, int32 Value, float X, float Y, float W);
	void Slider(const FString& Label, const FString& Field, const FString& Low, const FString& High, int32 Value, float X, float Y, float W);
	/** Breaks lines. Returns the height. */
	float Paragraph(const FString& String, float X, float Y, float W, float Size, const FLinearColor& Color, int32 MaxLines);
	/** 0 race and body, 1 looks, 2 class and name. */
	int32 CreatorStep = 0;
	FMMOAppearance PickedLook;
	/** 0 the whole figure, 1 the face. */
	float FigureZoom = 0.f, FigureWanted = 0.f;
	/** What the figure wears to show a class. */
	const class UMMOClassData* ShowcaseOf = nullptr;
	TArray<FName> Showcase;
	/** Deleting asks once more. */
	FGuid DeleteAsk;
	int32 ContractPage = 0;
	static constexpr int32 ContractsPerPage = 7;
	/** Which goal is picked in the search for a group. */
	int32 GroupGoal = 0;
	double GroupsRead = 0.0;
	float MapZoom = 1.f;
	FVector2D MapCenter = FVector2D::ZeroVector;
	UPROPERTY(Transient) TObjectPtr<UMaterialInterface> MapMaterial;
	/** Round for the minimap, square for the map. */
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> MapLooks[2];

	/** Hitbox the cursor is currently over (for the tooltip), or NAME_None. */
	FName HoveredBox = NAME_None;
	bool bOverPanel = false;

	FString Notice;
	double NoticeTime = -100.0;

	UPROPERTY(Transient) TObjectPtr<class AMMOPreviewStage> Preview;
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> Figure;
	float LastPointerX = 0.f;
};
