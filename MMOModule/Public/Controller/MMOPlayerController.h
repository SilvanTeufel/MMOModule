// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Controller/PlayerController/CustomControllerBase.h"
#include "Core/MMOTypes.h"
#include "MMOPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
enum class EMMOCommand : uint8;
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

	virtual void PostInitializeComponents() override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Print-string output has no place on a player's screen. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "MMO|UI")
	bool bHideDebugMessages = true;
	bool bHadDebugMessages = false;

	virtual void Tick(float DeltaSeconds) override;
	virtual void SetupInputComponent() override;
	virtual void OnPossess(APawn* InPawn) override;

	UPROPERTY(EditDefaultsOnly, Category = "MMO|Input")
	int32 MappingPriority = 0;

	/** Degrees per second while a turn key is held. */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Input")
	float TurnRate = 170.f;

	/** How fast the camera swings back behind the character once the mouse button is up. */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Input")
	float CameraReturnSpeed = 6.f;

	virtual bool InputKey(const FInputKeyEventArgs& Params) override;

	/** What the key does, also for the buttons of the menu. */
	void RunCommand(EMMOCommand Command);

	/** An attack turns the character to the selected enemy, or to where the camera looks, and then goes off. */
	/** Clicked: whoever was just selected, the server confirms it a moment later. */
	void UseAbility(int32 Slot, const AActor* Clicked = nullptr);

	/** The next key pressed is bound to this command. Escape cancels. */
	void WaitForKey(EMMOCommand Command);
	/** The command waiting for a key, or Count. */
	EMMOCommand GetWaitingCommand() const { return Waiting; }

	/** The living enemy under the mouse pointer. */
	class AUnitBase* FindUnitUnderCursor() const;
	/** Gives the target up. False if there was none. */
	bool DropTarget();

	UMMOTargetingComponent* GetTargeting() const { return Targeting; }
	/** The unit closest to this ray, by shape. */
	class AUnitBase* FindUnitOnRay(const FVector& From, const FVector& Direction, double Tolerance = 20.0, double PerDistance = 0.008) const;
	/** A key was pressed or let go by something else than the keyboard. */
	/** 0 abilities, 1 buffs and curses. */
	int32 GetAbilityBar() const;
	/** To the next bar that has something in it; -1 = back. */
	void SwitchAbilityBar(int32 Step = 1);
	void SetAbilityBar(int32 Bar) { AbilityBar = Bar; }
	void PressCommand(EMMOCommand Command, bool bPressed) { if (bPressed) { OnCommandDown(Command); } else { OnCommandUp(Command); } }
	/** A treadmill or a stick has already given a direction for this frame. */
	bool HasExternalMove() const { return bExternalMoveActive; }

	/** Left mouse button held: the camera goes round the character. */
	bool IsTurningCamera() const { return bTurningCamera; }
	/** Right mouse button held: the mouse turns the character. With the left one as well he runs. */
	bool IsSteering() const { return bSteering; }

	/**
	 * Optional external locomotion override (e.g. a Virtualizer omnidirectional treadmill). A source
	 * calls this every tick it wants to drive movement; it is consumed and cleared in Tick, so a tick
	 * without a call falls back to keyboard/gamepad. Deliberately generic — MMOModule has no knowledge
	 * of the Virtualizer plugin, which keeps that plugin fully optional (it depends on MMOModule, not
	 * the other way round). Move is the local strafe/forward intent; ViewYaw is its reference frame.
	 */
	void SetExternalMoveInput(FVector2f Move, float ViewYaw);

	/** How far the player has turned the room with the stick, in degrees. A treadmill knows only the real room and adds this. */
	float ExternalTurn = 0.f;

protected:
	void OnCommandDown(EMMOCommand Command);
	void OnCommandUp(EMMOCommand Command);
	void OnLook(const FInputActionValue& Value);
	/** The wheel changes the ability bar, with Ctrl it moves the camera. */
	void OnZoom(const FInputActionValue& Value);
	void OnCameraDown();
	void OnCameraUp();
	void OnSteerDown();
	void OnSteerUp();
	/** The pointer disappears while a mouse button turns something and comes back where it was. */
	void HoldPointer();
	void ReleasePointer();
	/** One "accept" key for every kind of request. */
	void AcceptInvitation();

	/** Tab targeting (client-side selection). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Targeting")
	TObjectPtr<UMMOTargetingComponent> Targeting;

	UPROPERTY() TObjectPtr<AMMOPlayerCharacter> MMOCharacter;

	/** Keep MMOCharacter current from GetPawn(). Needed because OnPossess is authority-only. */
	void ResolveMMOCharacter();

	/** External override state (see SetExternalMoveInput). Consumed + cleared each Tick. */
	FVector2f ExternalMove = FVector2f::ZeroVector;
	float ExternalViewYaw = 0.f;
	bool bExternalMoveActive = false;
	bool bInHeadset = false;
	/** The effects of all classes have been shown to the graphics card. */
	bool bEffectsWarm = false;
	void WarmEffects();

private:
	/** Maps the current keys. Built here and not from an asset, because the player can change every one of them. */
	void BuildMapping();
	void ShowCursor(bool bShow);
	void UpdateView(float DeltaSeconds);
	FVector2f GetMoveKeys() const;
	bool IsHeld(EMMOCommand Command) const { return (HeldCommands & (1ull << uint8(Command))) != 0; }

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UInputAction>> CommandActions;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ZoomAction;
	int32 AbilityBar = 0;
	double WheelTime = 0.0;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> CameraAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SteerAction;
	bool bSteering = false;
	float SteerTravel = 0.f;
	double SteerDownTime = 0.0;
	int32 MappedRevision = 0;
	uint64 HeldCommands = 0;
	EMMOCommand Waiting;

	/** Where the character faces. The camera looks along it, plus the orbit while the mouse turns it. */
	float Heading = 0.f;
	/** Turns the body, not the camera. */
	void FaceTo(const FVector& Where);
	float Orbit = 0.f;
	float ViewPitch = -14.f;
	FRotator LastView = FRotator(-1000.f, 0.f, 0.f);

	bool bTurningCamera = false;
	float CameraTravel = 0.f;
	double CameraDownTime = 0.0;
	FVector2D CursorBefore = FVector2D::ZeroVector;
};
