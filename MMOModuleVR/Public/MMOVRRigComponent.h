// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOVRRigComponent.generated.h"

class AMMOPlayerCharacter;
class AMMOPlayerController;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class UMotionControllerComponent;
class UStaticMeshComponent;
class UTextureRenderTarget2D;
struct FInputActionValue;

/** Every button and stick the rig listens to. */
UENUM()
enum class EMMOVRInput : uint8
{
	Move, Turn, RightTrigger, RightGrip, RightLower, RightUpper, LeftTrigger, LeftGrip, LeftLower, LeftUpper, LeftStick, RightStick, Count
};

/**
 * The actions and their buttons on the usual controllers. OpenXR has to know them before a session starts, so they are
 * made once, when the engine is ready, and live as long as the module.
 */
struct FMMOVRInput
{
	static FMMOVRInput& Get();
	void Create();
	/** Hands the actions to OpenXR. Has no effect while a session is running. */
	void Attach();
	void Release();

	TObjectPtr<UInputMappingContext> Context;
	TArray<TObjectPtr<UInputAction>> Actions;
};

/**
 * Head, hands and the panel with the user interface for a player in VR. Exists only on the machine of that player and
 * only while in VR: AMMOPlayerCharacter::SetViewMode makes and removes it.
 *
 * Left stick walks (a treadmill that calls AMMOPlayerController::SetExternalMoveInput has priority), right stick turns
 * in steps, jumps (up) and changes the ability bar (down). Triggers, grips and buttons use the five abilities; the left trigger selects what the right hand
 * points at; the panel is used with the right trigger.
 */
UCLASS(ClassGroup = (MMO))
class MMOMODULEVR_API UMMOVRRigComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOVRRigComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Degrees per flick of the right stick. */
	UPROPERTY(EditAnywhere, Category = "MMO|VR") float SnapTurn = 45.f;
	/** The head may wander this far off the body before the body follows. */
	UPROPERTY(EditAnywhere, Category = "MMO|VR", meta = (Units = "cm")) float FollowDistance = 35.f;
	UPROPERTY(EditAnywhere, Category = "MMO|VR", meta = (Units = "cm")) float PanelDistance = 150.f;
	UPROPERTY(EditAnywhere, Category = "MMO|VR", meta = (Units = "cm")) float PanelWidth = 190.f;
	/** How often the panel is drawn. */
	UPROPERTY(EditAnywhere, Category = "MMO|VR", meta = (ClampMin = "5", Units = "Hz")) float PanelRate = 30.f;

	/** For development without a headset: head and hands are where this says, relative to the floor under the player. */
	bool bSimulated = false;
	FTransform SimulatedHead, SimulatedHands[2];

	/** For tests. */
	const FVector2D& GetPanelPointer() const { return PanelPointer; }
	bool IsPanelOpen() const { return bPanelBig; }
	UTextureRenderTarget2D* GetPanelTexture(int32 Index) const { return PanelTextures[Index]; }

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

private:
	void Start();
	void Stop();
	void BindInput();
	void OnButton(EMMOVRInput Button, bool bDown);
	void OnMove(const FInputActionValue& Value);
	void OnTurn(const FInputActionValue& Value);
	void Turn(float Degrees);
	void UpdatePanel(float DeltaTime);
	void UpdateWalk();
	void SendPose();
	FTransform HandTransform(int32 Side, bool bAim) const;

	UPROPERTY(Transient) TObjectPtr<AMMOPlayerCharacter> Me;
	UPROPERTY(Transient) TObjectPtr<AMMOPlayerController> PC;
	/** The floor of the room, in the world. */
	UPROPERTY(Transient) TObjectPtr<USceneComponent> Room;
	UPROPERTY(Transient) TObjectPtr<UCameraComponent> Head;
	/** Left grip, right grip, right aim. */
	UPROPERTY(Transient) TObjectPtr<UMotionControllerComponent> Hands[3];
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Panel;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Beam;
	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Marker;
	/** The interface before black and before white. The difference is its opacity, whatever the blending of a widget was. */
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> PanelTextures[2];

	/** Of the room against the body. */
	FVector2D RoomOffset = FVector2D::ZeroVector;
	FVector LastBody = FVector::ZeroVector;
	FVector2f Stick = FVector2f::ZeroVector;
	FVector2D PanelPointer = FVector2D(-1.0, -1.0);
	float RoomYaw = 0.f, PanelTime = 0.f, PanelYaw = 0.f;
	bool bStarted = false, bTurned = false, bSwitched = false, bJumping = false, bFollowing = false, bPanelBig = false, bPanelPlaced = false;
	TArray<uint32> Bindings;
};
