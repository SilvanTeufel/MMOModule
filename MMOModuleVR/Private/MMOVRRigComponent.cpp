// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "MMOVRRigComponent.h"
#include "Camera/CameraComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Combat/MMOTargetingComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Features/IModularFeatures.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "IMotionController.h"
#include "Input/MMOControls.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "MMOModuleVR.h"
#include "MotionControllerComponent.h"
#include "UI/MMOHUD.h"

namespace
{
	constexpr int32 PanelX = 1600, PanelY = 1000;

	struct FButtonInfo { const TCHAR* Name; const TCHAR* Description; const TCHAR* Keys; };
	/** Controllers without a second button per hand use their trackpad or menu button. */
	const FButtonInfo Buttons[int32(EMMOVRInput::Count)] =
	{
		{ TEXT("mmo_move"), TEXT("Walk"), TEXT("") },
		{ TEXT("mmo_turn"), TEXT("Turn, jump and change bar"), TEXT("") },
		{ TEXT("mmo_right_trigger"), TEXT("Ability 1 or click"), TEXT("OculusTouch_Right_Trigger_Click,ValveIndex_Right_Trigger_Click,Vive_Right_Trigger_Click,MixedReality_Right_Trigger_Click") },
		{ TEXT("mmo_right_grip"), TEXT("Ability 2"), TEXT("OculusTouch_Right_Grip_Click,ValveIndex_Right_Grip_Axis,Vive_Right_Grip_Click,MixedReality_Right_Grip_Click") },
		{ TEXT("mmo_right_lower"), TEXT("Ability 3"), TEXT("OculusTouch_Right_A_Click,ValveIndex_Right_A_Click,Vive_Right_Trackpad_Down,MixedReality_Right_Trackpad_Down") },
		{ TEXT("mmo_right_upper"), TEXT("Ability 4"), TEXT("OculusTouch_Right_B_Click,ValveIndex_Right_B_Click,Vive_Right_Menu_Click,MixedReality_Right_Menu_Click") },
		{ TEXT("mmo_left_trigger"), TEXT("Select target"), TEXT("OculusTouch_Left_Trigger_Click,ValveIndex_Left_Trigger_Click,Vive_Left_Trigger_Click,MixedReality_Left_Trigger_Click") },
		{ TEXT("mmo_left_grip"), TEXT("Ability 5"), TEXT("OculusTouch_Left_Grip_Click,ValveIndex_Left_Grip_Axis,Vive_Left_Grip_Click,MixedReality_Left_Grip_Click") },
		{ TEXT("mmo_left_lower"), TEXT("Interact"), TEXT("OculusTouch_Left_X_Click,ValveIndex_Left_A_Click,Vive_Left_Trackpad_Down,MixedReality_Left_Trackpad_Down") },
		{ TEXT("mmo_left_upper"), TEXT("Menu"), TEXT("OculusTouch_Left_Y_Click,ValveIndex_Left_B_Click,Vive_Left_Menu_Click,MixedReality_Left_Menu_Click") },
		{ TEXT("mmo_left_stick"), TEXT("Sprint"), TEXT("OculusTouch_Left_Thumbstick_Click,ValveIndex_Left_Thumbstick_Click,MixedReality_Left_Thumbstick_Click") },
		{ TEXT("mmo_right_stick"), TEXT("Next target"), TEXT("OculusTouch_Right_Thumbstick_Click,ValveIndex_Right_Thumbstick_Click,MixedReality_Right_Thumbstick_Click") },
	};
	EMMOCommand CommandOf(EMMOVRInput Button)
	{
		switch (Button)
		{
		case EMMOVRInput::RightTrigger: return EMMOCommand::Ability1;
		case EMMOVRInput::RightGrip:    return EMMOCommand::Ability2;
		case EMMOVRInput::RightLower:   return EMMOCommand::Ability3;
		case EMMOVRInput::RightUpper:   return EMMOCommand::Ability4;
		case EMMOVRInput::LeftGrip:     return EMMOCommand::Ability5;
		case EMMOVRInput::LeftLower:    return EMMOCommand::Interact;
		case EMMOVRInput::LeftUpper:    return EMMOCommand::Menu;
		case EMMOVRInput::LeftStick:    return EMMOCommand::Sprint;
		case EMMOVRInput::RightStick:   return EMMOCommand::NextTarget;
		default:                        return EMMOCommand::Count;
		}
	}
}

// ---- Input -------------------------------------------------------------------------------------

FMMOVRInput& FMMOVRInput::Get()
{
	static FMMOVRInput Input;
	return Input;
}

void FMMOVRInput::Create()
{
	if (Context) { return; }
	Context = NewObject<UInputMappingContext>(GetTransientPackage(), TEXT("mmo_vr"), RF_Transient);
	Context->AddToRoot();
	Context->ContextDescription = FText::FromString(TEXT("MMO"));
	for (int32 i = 0; i < int32(EMMOVRInput::Count); ++i)
	{
		UInputAction* Action = NewObject<UInputAction>(GetTransientPackage(), Buttons[i].Name, RF_Transient);
		Action->AddToRoot();
		Action->ActionDescription = FText::FromString(Buttons[i].Description);
		Action->ValueType = i <= int32(EMMOVRInput::Turn) ? EInputActionValueType::Axis2D : EInputActionValueType::Boolean;
		Actions.Add(Action);
		TArray<FString> Keys;
		FString(Buttons[i].Keys).ParseIntoArray(Keys, TEXT(","));
		for (const FString& Key : Keys) { Context->MapKey(Action, FKey(*Key)); }
	}
	auto MapStick = [this](EMMOVRInput Which, const TCHAR* Side)
	{
		for (const TCHAR* Pad : { TEXT("OculusTouch_%s_Thumbstick_%s"), TEXT("ValveIndex_%s_Thumbstick_%s"), TEXT("Vive_%s_Trackpad_%s"), TEXT("MixedReality_%s_Thumbstick_%s") })
		{
			const FString Format = Pad;
			auto Key = [&](const TCHAR* Axis) { return FKey(*Format.Replace(TEXT("%s_T"), *FString::Printf(TEXT("%s_T"), Side)).Replace(TEXT("%s"), Axis)); };
			Context->MapKey(Actions[int32(Which)], Key(TEXT("X")));
			FEnhancedActionKeyMapping& Y = Context->MapKey(Actions[int32(Which)], Key(TEXT("Y")));
			UInputModifierSwizzleAxis* Swizzle = NewObject<UInputModifierSwizzleAxis>(Context);
			Swizzle->Order = EInputAxisSwizzle::YXZ;
			Y.Modifiers.Add(Swizzle);
		}
	};
	MapStick(EMMOVRInput::Move, TEXT("Left"));
	MapStick(EMMOVRInput::Turn, TEXT("Right"));
}

void FMMOVRInput::Attach()
{
	if (!Context || UHeadMountedDisplayFunctionLibrary::IsHeadMountedDisplayEnabled()) { return; }
	for (IMotionController* Controller : IModularFeatures::Get().GetModularFeatureImplementations<IMotionController>(IMotionController::GetModularFeatureName()))
	{
		if (Controller) { Controller->AttachInputMappingContexts({ Context }); }
	}
}

void FMMOVRInput::Release()
{
	if (!Context || !UObjectInitialized()) { return; }
	for (UInputAction* Action : Actions) { Action->RemoveFromRoot(); }
	Context->RemoveFromRoot();
	Actions.Reset();
	Context = nullptr;
}

// ---- Life --------------------------------------------------------------------------------------

UMMOVRRigComponent::UMMOVRRigComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void UMMOVRRigComponent::OnRegister()
{
	Super::OnRegister();
	Start();
}

void UMMOVRRigComponent::OnUnregister()
{
	Stop();
	Super::OnUnregister();
}

void UMMOVRRigComponent::Start()
{
	Me = Cast<AMMOPlayerCharacter>(GetOwner());
	PC = Me ? Cast<AMMOPlayerController>(Me->GetController()) : nullptr;
	if (bStarted || !PC || !PC->IsLocalController()) { return; }
	bStarted = true;
	UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::LocalFloor);
	RoomYaw = Me->GetActorRotation().Yaw;
	LastBody = Me->GetActorLocation();

	auto Make = [this]<typename T>(T*, const TCHAR* Name, USceneComponent* Parent)
	{
		T* Part = NewObject<T>(Me, Name, RF_Transient);
		if (Parent) { Part->SetupAttachment(Parent); }
		Part->RegisterComponent();
		return Part;
	};
	Room = Make((USceneComponent*)nullptr, TEXT("VRRoom"), nullptr);
	Head = Make((UCameraComponent*)nullptr, TEXT("VRHead"), Room);
	Head->bLockToHmd = true;
	Head->bUsePawnControlRotation = false;
	const TCHAR* Sources[3] = { TEXT("LeftGrip"), TEXT("RightGrip"), TEXT("RightAim") };
	for (int32 i = 0; i < 3; ++i)
	{
		Hands[i] = Make((UMotionControllerComponent*)nullptr, *FString::Printf(TEXT("VRHand%d"), i), Room);
		Hands[i]->SetTrackingMotionSource(Sources[i]);
	}
	Me->GetCamera()->Deactivate();
	Head->Activate();

	// Nobody wants to look into their own head. What sits on it goes with it.
	if (USkeletalMeshComponent* Body = Me->GetMesh()) { Body->SetOwnerNoSee(false); Body->HideBoneByName(TEXT("neck_01"), PBO_None); }

	const TCHAR* Folder = TEXT("/MMOModule/MMOModule/VR/Materials/");
	UMaterialInterface* PanelMaterial = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%sM_MMO_VR_Panel.M_MMO_VR_Panel"), Folder));
	UMaterialInterface* BeamMaterial = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%sM_MMO_VR_Beam.M_MMO_VR_Beam"), Folder));
	auto Shape = [&](const TCHAR* Name, const TCHAR* Mesh, UMaterialInterface* Material)
	{
		UStaticMeshComponent* Part = Make((UStaticMeshComponent*)nullptr, Name, nullptr);
		Part->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, Mesh));
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCastShadow(false);
		Part->SetOnlyOwnerSee(true);
		if (Material) { Part->SetMaterial(0, Material); }
		return Part;
	};
	Panel = Shape(TEXT("VRPanel"), TEXT("/Engine/BasicShapes/Plane.Plane"), PanelMaterial);
	Beam = Shape(TEXT("VRBeam"), TEXT("/Engine/BasicShapes/Cylinder.Cylinder"), BeamMaterial);
	Marker = Shape(TEXT("VRMarker"), TEXT("/Engine/BasicShapes/Plane.Plane"), LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%sM_MMO_VR_Marker.M_MMO_VR_Marker"), Folder)));
	for (int32 i = 0; i < 2; ++i) { PanelTextures[i] = UKismetRenderingLibrary::CreateRenderTarget2D(this, PanelX, PanelY, RTF_RGBA8); }
	if (PanelMaterial)
	{
		UMaterialInstanceDynamic* Look = Panel->CreateDynamicMaterialInstance(0, PanelMaterial);
		Look->SetTextureParameterValue(TEXT("OnBlack"), PanelTextures[0]);
		Look->SetTextureParameterValue(TEXT("OnWhite"), PanelTextures[1]);
	}
	else { UE_LOG(LogMMOVR, Warning, TEXT("The material of the VR panel is missing: %sM_MMO_VR_Panel"), Folder); }

	if (AMMOHUD* Hud = Cast<AMMOHUD>(PC->GetHUD()))
	{
		Hud->SetOffscreen(true);
		Hud->KeyLabels = { { EMMOCommand::Ability1, TEXT("RT") }, { EMMOCommand::Ability2, TEXT("RG") }, { EMMOCommand::Ability3, TEXT("A") }, { EMMOCommand::Ability4, TEXT("B") },
			{ EMMOCommand::Ability5, TEXT("LG") }, { EMMOCommand::Interact, TEXT("X") }, { EMMOCommand::Menu, TEXT("Y") } };
	}
	BindInput();
	UE_LOG(LogMMOVR, Log, TEXT("VR rig ready. Headset: %s, controllers: %s."), *UHeadMountedDisplayFunctionLibrary::GetHMDDeviceName().ToString(),
		Hands[0]->IsTracked() || Hands[1]->IsTracked() ? TEXT("tracked") : TEXT("not tracked yet"));
}

void UMMOVRRigComponent::Stop()
{
	if (!bStarted) { return; }
	bStarted = false;
	if (PC)
	{
		if (UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PC->InputComponent)) { for (const uint32 Handle : Bindings) { Input->RemoveBindingByHandle(Handle); } }
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer()))
		{
			Subsystem->RemoveMappingContext(FMMOVRInput::Get().Context);
		}
		if (AMMOHUD* Hud = Cast<AMMOHUD>(PC->GetHUD())) { Hud->SetOffscreen(false); Hud->KeyLabels.Reset(); }
	}
	Bindings.Reset();
	if (IsValid(Me) && !Me->IsActorBeingDestroyed())
	{
		if (USkeletalMeshComponent* Body = Me->GetMesh()) { Body->UnHideBoneByName(TEXT("neck_01")); }
		if (Me->GetCamera()) { Me->GetCamera()->Activate(); }
	}
	for (USceneComponent* Part : TArray<USceneComponent*>{ Marker, Beam, Panel, Hands[0], Hands[1], Hands[2], Head, Room }) { if (Part) { Part->DestroyComponent(); } }
}

void UMMOVRRigComponent::BindInput()
{
	UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PC->GetLocalPlayer());
	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PC->InputComponent);
	FMMOVRInput& Shared = FMMOVRInput::Get();
	Shared.Create();
	if (!Subsystem || !Input) { return; }
	Subsystem->AddMappingContext(Shared.Context, 20);
	for (int32 i = 0; i < Shared.Actions.Num(); ++i)
	{
		const EMMOVRInput Which = EMMOVRInput(i);
		if (Which == EMMOVRInput::Move || Which == EMMOVRInput::Turn)
		{
			void (UMMOVRRigComponent::*Handler)(const FInputActionValue&) = Which == EMMOVRInput::Move ? &UMMOVRRigComponent::OnMove : &UMMOVRRigComponent::OnTurn;
			for (const ETriggerEvent Event : { ETriggerEvent::Triggered, ETriggerEvent::Completed, ETriggerEvent::Canceled })
			{
				Bindings.Add(Input->BindAction(Shared.Actions[i], Event, this, Handler).GetHandle());
			}
			continue;
		}
		Bindings.Add(Input->BindAction(Shared.Actions[i], ETriggerEvent::Started, this, &UMMOVRRigComponent::OnButton, Which, true).GetHandle());
		Bindings.Add(Input->BindAction(Shared.Actions[i], ETriggerEvent::Completed, this, &UMMOVRRigComponent::OnButton, Which, false).GetHandle());
		Bindings.Add(Input->BindAction(Shared.Actions[i], ETriggerEvent::Canceled, this, &UMMOVRRigComponent::OnButton, Which, false).GetHandle());
	}
}

// ---- Buttons -----------------------------------------------------------------------------------

void UMMOVRRigComponent::OnMove(const FInputActionValue& Value)
{
	Stick = FVector2f(Value.Get<FVector2D>());
	if (Stick.SizeSquared() < 0.04f) { Stick = FVector2f::ZeroVector; }
}

void UMMOVRRigComponent::OnTurn(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	if (FMath::Abs(Axis.X) < 0.4) { bTurned = false; }
	else if (!bTurned && FMath::Abs(Axis.X) > 0.7) { bTurned = true; Turn(Axis.X > 0.0 ? SnapTurn : -SnapTurn); }
	if (Axis.Y > -0.4) { bSwitched = false; }
	else if (!bSwitched && Axis.Y < -0.75) { bSwitched = true; PC->SwitchAbilityBar(); }
	const bool bJump = Axis.Y > 0.75 || (bJumping && Axis.Y > 0.4);
	if (bJump != bJumping)
	{
		bJumping = bJump;
		PC->PressCommand(EMMOCommand::Jump, bJump);
	}
}

void UMMOVRRigComponent::OnButton(EMMOVRInput Button, bool bDown)
{
	AMMOHUD* Hud = Cast<AMMOHUD>(PC->GetHUD());
	// The panel comes first for the hand that points at it.
	if (Button == EMMOVRInput::RightTrigger && bDown && Hud && PanelPointer.X >= 0.0 && Hud->ClickPointer()) { return; }
	const EMMOCommand Command = CommandOf(Button);
	const FTransform Aim = HandTransform(1, true);
	AUnitBase* Aimed = bDown ? PC->FindUnitOnRay(Aim.GetLocation(), Aim.GetRotation().GetForwardVector(), 30.0, 0.06) : nullptr;
	if (Button == EMMOVRInput::LeftTrigger)
	{
		if (bDown && PC->GetTargeting()) { if (Aimed) { PC->GetTargeting()->SelectTarget(Aimed); } else { PC->GetTargeting()->CycleTarget(); } }
		return;
	}
	// Who has nobody selected means the one they point at.
	if (bDown && Command >= EMMOCommand::Ability1 && Command <= EMMOCommand::Ability5 && !Me->GetCurrentTarget() && Aimed && PC->GetTargeting()) { PC->GetTargeting()->SelectTarget(Aimed); }
	if (Command != EMMOCommand::Count) { PC->PressCommand(Command, bDown); }
}

void UMMOVRRigComponent::Turn(float Degrees)
{
	// Around the head, not around the middle of the room.
	const FVector Pivot = Head->GetComponentLocation() - Me->GetActorLocation();
	const FVector2D FromHead = RoomOffset - FVector2D(Pivot);
	RoomOffset = FVector2D(Pivot) + FromHead.GetRotated(Degrees);
	RoomYaw = FRotator::NormalizeAxis(RoomYaw + Degrees);
	PanelYaw += Degrees;
	PC->ExternalTurn += Degrees;
}

// ---- Every frame -------------------------------------------------------------------------------

FTransform UMMOVRRigComponent::HandTransform(int32 Side, bool bAim) const
{
	if (bSimulated) { return SimulatedHands[Side] * Room->GetComponentTransform(); }
	const UMotionControllerComponent* Hand = Hands[bAim && Side == 1 && Hands[2]->IsTracked() ? 2 : Side];
	if (Hand->IsTracked()) { return Hand->GetComponentTransform(); }
	// No controller: beside the hip.
	const FRotator Yaw(0.f, Head->GetComponentRotation().Yaw, 0.f);
	return FTransform(Yaw, Head->GetComponentLocation() + Yaw.RotateVector(FVector(25.0, Side ? 28.0 : -28.0, -65.0)));
}

void UMMOVRRigComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!bStarted || !Me || !PC) { return; }

	// The room moves with the body, but it does not turn with it: the head turns the body, not the other way round.
	const FVector Body = Me->GetActorLocation();
	const FVector Moved = Body - LastBody;
	LastBody = Body;
	if (bFollowing) { RoomOffset -= FVector2D(Moved); }                       // the body comes to the head; the picture stays
	if (Moved.SizeSquared() > FMath::Square(500.0)) { bPanelPlaced = false; } // teleport
	const double Floor = Me->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	Room->SetWorldLocationAndRotation(Body + FVector(RoomOffset, -Floor), FRotator(0.f, RoomYaw, 0.f));
	if (bSimulated)
	{
		Head->bLockToHmd = false;
		Head->SetRelativeTransform(SimulatedHead);
	}

	UpdateWalk();
	SendPose();
	UpdatePanel(DeltaTime);
}

void UMMOVRRigComponent::UpdateWalk()
{
	const float Look = Head->GetComponentRotation().Yaw;
	const FVector2D Away = FVector2D(Head->GetComponentLocation() - Me->GetActorLocation());
	bFollowing = !PC->HasExternalMove() && Stick.IsZero() && !Me->GetMount() && !Me->IsMMODead() && Away.Size() > (bFollowing ? 8.0 : FollowDistance);
	if (PC->HasExternalMove()) { return; } // the treadmill knows better
	if (!bFollowing) { PC->SetExternalMoveInput(Stick, Look); return; }
	const FVector2D Local = Away.GetRotated(-Look).GetSafeNormal() * FMath::Clamp(Away.Size() / 60.0, 0.15, 0.6);
	PC->SetExternalMoveInput(FVector2f(float(Local.Y), float(Local.X)), Look);
}

void UMMOVRRigComponent::SendPose()
{
	const FTransform Body = Me->GetActorTransform();
	const FTransform Left = HandTransform(0, false).GetRelativeTransform(Body), Right = HandTransform(1, false).GetRelativeTransform(Body), Eyes = Head->GetComponentTransform().GetRelativeTransform(Body);
	FMMOVRPoseState Pose;
	Pose.HeadLocation = Eyes.GetLocation();
	Pose.LeftHandLocation = Left.GetLocation();
	Pose.RightHandLocation = Right.GetLocation();
	Pose.PackedHeadRot = FMMOVRPoseState::PackRotator(Eyes.Rotator());
	Pose.PackedLeftHandRot = FMMOVRPoseState::PackRotator(Left.Rotator());
	Pose.PackedRightHandRot = FMMOVRPoseState::PackRotator(Right.Rotator());
	Me->SetVRPose(Pose);
}

void UMMOVRRigComponent::UpdatePanel(float DeltaTime)
{
	AMMOHUD* Hud = Cast<AMMOHUD>(PC->GetHUD());
	if (!Hud) { return; }

	// Low in front while playing, big in front of the eyes while a window is open. It follows a turning head late and stays
	// where it is while somebody works with it.
	const bool bBig = Hud->IsAnyWindowOpen();
	const float Look = Head->GetComponentRotation().Yaw;
	const float Off = FMath::FindDeltaAngleDegrees(PanelYaw, Look);
	if (!bPanelPlaced || bBig != bPanelBig) { PanelYaw = Look; }
	else if (FMath::Abs(Off) > (bBig ? 70.f : 35.f)) { PanelYaw += Off * FMath::Min(1.f, DeltaTime * 4.f); }
	bPanelPlaced = true;
	bPanelBig = bBig;
	const FRotator Yaw(0.f, PanelYaw, 0.f);
	const float Width = bBig ? PanelWidth : PanelWidth * 1.15f, Height = Width * PanelY / PanelX, Tilt = bBig ? 0.f : -18.f;
	const FVector Center = Head->GetComponentLocation() + Yaw.RotateVector(FVector(PanelDistance, 0.0, bBig ? -8.0 : -28.0));
	// The plane lies flat, its picture runs along +X and +Y. Stood up, X points right and Y down.
	const FRotator Stand(Tilt, PanelYaw, 0.f);
	const FVector Right = FRotationMatrix(Stand).GetScaledAxis(EAxis::Y), Down = -FRotationMatrix(Stand).GetScaledAxis(EAxis::Z);
	Panel->SetWorldTransform(FTransform(FRotationMatrix::MakeFromXY(Right, Down).ToQuat(), Center, FVector(Width / 100.0, Height / 100.0, 1.0)));

	// The right hand points.
	const FTransform Aim = HandTransform(1, true);
	const FVector From = Aim.GetLocation(), Way = Aim.GetRotation().GetForwardVector(), Normal = FVector::CrossProduct(Right, Down);
	const double Towards = FVector::DotProduct(Way, Normal), Along = FMath::Abs(Towards) > 0.01 ? FVector::DotProduct(Center - From, Normal) / Towards : -1.0;
	PanelPointer = FVector2D(-1.0, -1.0);
	double Length = 0.0;
	if (Along > 0.0 && Along < 500.0)
	{
		const FVector Hit = From + Way * Along - Center;
		const FVector2D At(FVector::DotProduct(Hit, Right) / Width + 0.5, FVector::DotProduct(Hit, Down) / Height + 0.5);
		if (At.X >= 0.0 && At.X <= 1.0 && At.Y >= 0.0 && At.Y <= 1.0) { PanelPointer = At * FVector2D(PanelX, PanelY); Length = Along; }
	}
	const bool bOnPanel = PanelPointer.X >= 0.0 && (bBig || Hud->IsPointerOnUI());
	const AUnitBase* Aimed = bOnPanel ? nullptr : PC->FindUnitOnRay(From, Way, 30.0, 0.06);
	if (Aimed) { Length = FVector::Dist(From, Aimed->GetActorLocation()); }
	Beam->SetVisibility(bOnPanel || Aimed);
	if (Beam->IsVisible()) { Beam->SetWorldTransform(FTransform(FRotationMatrix::MakeFromZ(Way).ToQuat(), From + Way * Length * 0.5, FVector(0.004, 0.004, Length / 100.0))); }

	const AUnitBase* Target = Cast<AUnitBase>(Me->GetCurrentTarget());
	Marker->SetVisibility(Target != nullptr);
	if (Target)
	{
		float Radius = 50.f, Half = 90.f;
		Target->GetSimpleCollisionCylinder(Radius, Half);
		Marker->SetWorldTransform(FTransform(FRotator(0.f, GetWorld()->GetTimeSeconds() * 40.f, 0.f), Target->GetActorLocation() - FVector(0.0, 0.0, Half - 4.0), FVector(FMath::Max(1.f, Radius / 25.f))));
	}

	PanelTime -= DeltaTime;
	if (PanelTime > 0.f) { return; }
	PanelTime = 1.f / FMath::Max(5.f, PanelRate);
	Hud->DrawTo(*PanelTextures[0], FLinearColor(0.f, 0.f, 0.f, 0.f), PanelPointer);
	Hud->DrawTo(*PanelTextures[1], FLinearColor(1.f, 1.f, 1.f, 0.f), PanelPointer);
}

// ---- Development without a headset -------------------------------------------------------------

static FAutoConsoleCommandWithWorldAndArgs GMMOVRCommand(TEXT("MMO.VR"),
	TEXT("MMO.VR 1 switches to VR (starts the headset if there is one), 0 back. MMO.VR sim shows the VR view without a headset; 'MMO.VR sim <pitch> <yaw>' also aims the right hand."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		AMMOPlayerController* PC = World ? Cast<AMMOPlayerController>(World->GetFirstPlayerController()) : nullptr;
		AMMOPlayerCharacter* Me = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!Me) { return; }
		const FString What = Args.Num() ? Args[0] : TEXT("1");
		if (What == TEXT("0"))
		{
			UHeadMountedDisplayFunctionLibrary::EnableHMD(false);
			Me->SetViewMode(EMMOViewMode::ThirdPerson);
			return;
		}
		if (What != TEXT("sim"))
		{
			FMMOVRInput::Get().Attach();
			if (!UHeadMountedDisplayFunctionLibrary::EnableHMD(true)) { UE_LOG(LogMMOVR, Warning, TEXT("No headset. Is it connected, and is its software running? 'MMO.VR sim' shows the view without one.")); }
			return; // the controller switches as soon as the picture is stereoscopic
		}
		Me->SetViewMode(EMMOViewMode::VR);
		UMMOVRRigComponent* Rig = Me->FindComponentByClass<UMMOVRRigComponent>();
		if (!Rig) { return; }
		Rig->bSimulated = true;
		Rig->SimulatedHead = FTransform(FRotator(-6.f, 0.f, 0.f), FVector(0.0, 0.0, 168.0));
		const FRotator Aim(Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f, Args.Num() > 2 ? FCString::Atof(*Args[2]) : 0.f, 0.f);
		Rig->SimulatedHands[0] = FTransform(FRotator(20.f, 10.f, 0.f), FVector(38.0, -22.0, 125.0));
		Rig->SimulatedHands[1] = FTransform(Aim, FVector(42.0, 20.0, 128.0));
	}));
