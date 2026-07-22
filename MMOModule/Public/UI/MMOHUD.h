// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "MMOHUD.generated.h"

class AMMOPlayerCharacter;
class AUnitBase;

/**
 * Canvas HUD that marks the tab target, in the spirit of RTSUnitTemplate's HUDBase selection draw
 * but for a single WoW-style target frame: corner brackets around the target, a name plate, and a
 * floating health bar. Purely presentational and local — it reads the (replicated) CurrentTarget off
 * the owning player and draws each frame. Set as the zone game mode's HUDClass.
 */
UCLASS()
class MMOMODULE_API AMMOHUD : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;

	/** Toggle the inventory/equipment panel (and the mouse cursor). Called from the controller. */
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

	/** AHUD click routing for the inventory/store hitboxes ("equip_<slot>" / "bag_<index>" / "buy_<index>"). */
	virtual void NotifyHitBoxClick(FName BoxName) override;

	/** Hover tracking for item tooltips. */
	virtual void NotifyHitBoxBeginCursorOver(FName BoxName) override;
	virtual void NotifyHitBoxEndCursorOver(FName BoxName) override;

	// --- Tunables ---------------------------------------------------------------------------
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor TargetColor = FLinearColor(1.f, 0.25f, 0.2f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor HealthColor = FLinearColor(0.85f, 0.15f, 0.12f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor HealthBackColor = FLinearColor(0.f, 0.f, 0.f, 0.6f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float BracketThickness = 2.5f;
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float HealthBarWidth = 120.f;
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float HealthBarHeight = 10.f;

	// --- Action bar ---
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float SlotSize = 56.f;
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float SlotGap = 8.f;
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float ActionBarBottomMargin = 24.f;
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor SlotColor = FLinearColor(0.05f, 0.05f, 0.07f, 0.75f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor SlotBorderColor = FLinearColor(0.6f, 0.6f, 0.65f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor CooldownColor = FLinearColor(0.f, 0.f, 0.f, 0.7f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor CastBarColor = FLinearColor(0.95f, 0.8f, 0.25f, 1.f);

	// --- Player vitals + enemy nameplates ---
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor ManaColor = FLinearColor(0.2f, 0.4f, 0.95f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor PlayerHealthColor = FLinearColor(0.2f, 0.8f, 0.25f, 1.f);
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") FLinearColor XPColor = FLinearColor(0.7f, 0.5f, 0.95f, 1.f);
	/** Enemies within this distance get a floating nameplate/health bar. */
	UPROPERTY(EditAnywhere, Category = "MMO|HUD") float NameplateRange = 4000.f;

private:
	AMMOPlayerCharacter* GetOwningMMOCharacter() const;

	/** Draws the corner-bracket reticle around a screen-space box. */
	void DrawBrackets(float X, float Y, float W, float H, const FLinearColor& Color);

	/** Draws the target's name + health bar anchored at screen (CenterX, TopY). */
	void DrawTargetFrame(AUnitBase* Target, float CenterX, float TopY, float BoxW);

	/** Draws the ability action bar (keys 1..N) with names + cooldown sweeps at the bottom centre. */
	void DrawActionBar(AMMOPlayerCharacter* Player);

	/** Draws the local player's own health + mana bars (bottom-left). */
	void DrawPlayerVitals(AMMOPlayerCharacter* Player);

	/** Draws the cast bar (centre, above the action bar) while the player is casting. */
	void DrawCastBar(AMMOPlayerCharacter* Player);

	/** Draws the inventory/equipment window (equipment slots + bag grid) with clickable hitboxes. */
	void DrawInventoryPanel(AMMOPlayerCharacter* Player);

	/** Draws the vendor store window (items for sale + prices + player gold) with buy hitboxes. */
	void DrawStorePanel(AMMOPlayerCharacter* Player);

	/** Draws a small "press B to trade" prompt when the player is at a vendor and the store is closed. */
	void DrawVendorPrompt(AMMOPlayerCharacter* Player);

	/** Draws the tooltip for whatever item hitbox the cursor is over (name/rarity/stats/price). */
	void DrawItemTooltip(AMMOPlayerCharacter* Player);

	/** Draws the quest log: active quests (progress/turn-in) + quests offered by the vendor in range. */
	void DrawQuestLogPanel(AMMOPlayerCharacter* Player);

	/** Draws on-screen / screen-edge compass markers pointing at each active quest's world target. */
	void DrawQuestMarkers(AMMOPlayerCharacter* Player);

	/** Draws the talent panel (5 lines, invest/reset) when open. */
	void DrawTalentPanel(AMMOPlayerCharacter* Player);

	/** Always-on: party member frames (name/level/HP/mana) + incoming-invite prompt. */
	void DrawPartyFrames(AMMOPlayerCharacter* Player);

	/** The achievements/titles panel (unlocked status + click a title to wear it). */
	void DrawAchievementsPanel(AMMOPlayerCharacter* Player);

	/** Always-on: duel challenge prompt / active-duel banner / last-result banner. */
	void DrawDuelBanner(AMMOPlayerCharacter* Player);

	/** Always-on: achievement-unlock toast. */
	void DrawAchievementToast(AMMOPlayerCharacter* Player);

	/** The guild panel (roster + create/invite/promote/leave). */
	void DrawGuildPanel(AMMOPlayerCharacter* Player);

	/** Always-on: the trade window (both offers + controls) while trading, + guild/trade prompts. */
	void DrawTradeWindow(AMMOPlayerCharacter* Player);
	void DrawGuildTradePrompts(AMMOPlayerCharacter* Player);

	/** Resolve the item id + whether it's a store entry for a hovered/clicked box name. */
	bool ResolveBoxItem(FName BoxName, AMMOPlayerCharacter* Player, struct FMMOItemDef& OutItem, bool& bOutIsStore) const;

	/** Push cursor/input-mode changes based on whether any UI panel is open. */
	void UpdateUIInputMode();

	bool bInventoryOpen = false;
	bool bStoreOpen = false;
	bool bQuestLogOpen = false;
	bool bTalentsOpen = false;
	bool bAchievementsOpen = false;
	bool bGuildOpen = false;

	/** Hitbox the cursor is currently over (for the tooltip), or NAME_None. */
	FName HoveredBox = NAME_None;

	/** Draws floating health bars + names over nearby hostile units. */
	void DrawEnemyNameplates(AMMOPlayerCharacter* Player);

	/** Shared helper: a labelled value bar (backing + fill) at a screen rect. */
	void DrawValueBar(float X, float Y, float W, float H, float Pct, const FLinearColor& Fill);
};
