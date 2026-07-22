// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Controller/PlayerController/CustomControllerBase.h"
#include "Core/MMOTypes.h"
#include "MMOPlayerController.generated.h"

class UInputConfig;
class UInputMappingContext;
class AMMOPlayerCharacter;
class UMMOTargetingComponent;
struct FInputActionValue;

/**
 * The MMO player controller.
 *
 * Derives ACustomControllerBase, not ACameraControllerBase: CustomControllerBase is the
 * Mass-aware order layer (batch moves, UnitIndex-keyed client prediction, ability handling),
 * while the level above it is the RTS camera state machine plus fog and minimap — pure ballast
 * for an RPG.
 *
 * IMPORTANT — this class does NOT call Super::BeginPlay or Super::Tick.
 *
 * Verified 2026-07-17 by reading the chain: nothing RTS-specific happens in a constructor, so
 * overriding is enough. But AControllerBase::Tick calls GetHitResultUnderCursor() with no
 * IsLocalController() gate (ControllerBase.cpp:187), plus a Dijkstra loop over every enemy. On
 * a dedicated server with 250 controllers that is 250 world traces per frame for a cursor that
 * does not exist there. Harmless in an 8-player RTS, untenable in a zone.
 *
 * So BeginPlay and Tick jump straight to APlayerController via a qualified call, skipping four
 * RTS levels. Their RPCs, formation solvers and prediction helpers stay fully usable — only the
 * per-frame and startup bodies are skipped.
 *
 * The cost is coupling to base-class internals: if AControllerBase::BeginPlay ever starts doing
 * something we need, nothing here will tell us. That is the deliberate price of not being
 * allowed to touch the plugin.
 */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOPlayerController : public ACustomControllerBase
{
	GENERATED_BODY()

public:
	AMMOPlayerController();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;

	/** Reused from RTSUnitTemplate: a tag -> UInputAction map. Read-only use, no changes. */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Input")
	TObjectPtr<UInputConfig> InputConfig;

	/** Keyboard/mouse and gamepad share this one — Enhanced Input resolves both. */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Input")
	TObjectPtr<UInputMappingContext> FlatMappingContext;

	UPROPERTY(EditDefaultsOnly, Category = "MMO|Input")
	int32 MappingPriority = 0;

	UPROPERTY(EditDefaultsOnly, Category = "MMO|Input")
	float LookSensitivity = 1.f;

	/**
	 * Optional external locomotion override (e.g. a Virtualizer omnidirectional treadmill). A source
	 * calls this every tick it wants to drive movement; it is consumed and cleared in Tick, so a tick
	 * without a call falls back to keyboard/gamepad. Deliberately generic — MMOModule has no knowledge
	 * of the Virtualizer plugin, which keeps that plugin fully optional (it depends on MMOModule, not
	 * the other way round). Move is the local strafe/forward intent; ViewYaw is its reference frame.
	 */
	void SetExternalMoveInput(FVector2f Move, float ViewYaw);

protected:
	void Input_Move(const FInputActionValue& Value);
	void Input_Look(const FInputActionValue& Value);
	void Input_Jump(const FInputActionValue& Value);
	void Input_Sprint(const FInputActionValue& Value);
	void Input_Crouch(const FInputActionValue& Value);
	void Input_ToggleViewMode(const FInputActionValue& Value);
	void Input_Zoom(const FInputActionValue& Value);
	void Input_Attack(const FInputActionValue& Value);
	void Input_CycleTarget(const FInputActionValue& Value);

	/** Ability-bar keys 1..5 — thin wrappers so each maps to a fixed slot with the tag-bind helper. */
	void Input_Ability1(const FInputActionValue& Value);
	void Input_Ability2(const FInputActionValue& Value);
	void Input_Ability3(const FInputActionValue& Value);
	void Input_Ability4(const FInputActionValue& Value);
	void Input_Ability5(const FInputActionValue& Value);
	void Input_ToggleInventory(const FInputActionValue& Value);
	void Input_ToggleStore(const FInputActionValue& Value);
	void Input_ToggleQuestLog(const FInputActionValue& Value);
	void Input_ToggleTalents(const FInputActionValue& Value);
	void Input_PartyInvite(const FInputActionValue& Value);
	void Input_PartyAccept(const FInputActionValue& Value);
	void Input_PartyLeave(const FInputActionValue& Value);
	void Input_DuelChallenge(const FInputActionValue& Value);
	void Input_ToggleAchievements(const FInputActionValue& Value);
	void Input_ToggleGuild(const FInputActionValue& Value);
	void Input_TradeRequest(const FInputActionValue& Value);

	/** Tab targeting (client-side selection). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Targeting")
	TObjectPtr<UMMOTargetingComponent> Targeting;

	UPROPERTY() TObjectPtr<AMMOPlayerCharacter> MMOCharacter;

	/** Keep MMOCharacter current from GetPawn(). Needed because OnPossess is authority-only. */
	void ResolveMMOCharacter();

	/**
	 * Latest move axis, flushed to the entity once per Tick.
	 *
	 * Enhanced Input only fires Triggered while a key is held, so writing straight from the
	 * handler would never deliver the "key released" edge and the entity would walk forever on
	 * the last non-zero vector.
	 */
	FVector2f CachedMoveInput = FVector2f::ZeroVector;

	/** External override state (see SetExternalMoveInput). Consumed + cleared each Tick. */
	FVector2f ExternalMove = FVector2f::ZeroVector;
	float ExternalViewYaw = 0.f;
	bool bExternalMoveActive = false;

private:
	void BindTaggedAction(class UEnhancedInputComponent* EIC, const struct FGameplayTag& Tag,
		ETriggerEvent Event, void (AMMOPlayerController::*Func)(const FInputActionValue&));
};
