// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Controller/MMOPlayerController.h"
#include "Abilities/MMOGameplayAbility.h"
#include "StereoRendering.h"
#include "Classes/MMOClassComponent.h"
#include "Status/MMOStatusComponent.h"
#include "Visual/MMOEffects.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassTypes.h"
#include "Components/MMOCharacterRigComponent.h"
#include "Combat/MMOTargetingComponent.h"
#include "UI/MMOHUD.h"
#include "Party/MMOPartyComponent.h"
#include "Combat/MMODuelComponent.h"
#include "Guild/MMOGuildComponent.h"
#include "Store/MMOVendor.h"
#include "Trade/MMOTradeComponent.h"
#include "Input/MMOControls.h"
#include "Instances/MMOPortal.h"
#include "Professions/MMOProfessionComponent.h"
#include "Professions/MMOResourceNode.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/CapsuleComponent.h"
#include "GAS/AttributeSetBase.h"
#include "System/PlayerTeamSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "MMOLog.h"
#include "Visual/MMOSoundSet.h"

namespace MMOTestInputCVars
{
	// Controller-level input injection for headless net testing. Gated by IsLocalController in
	// Tick, so a process-global cvar naturally drives ONLY each machine's own pawn: on the
	// listen-server host it injects the host's pawn locally, and the remote client's pawn on the
	// server gets NOTHING here — it moves solely from the transported Server_SendInput. That
	// separation is what actually proves input transport (vs. the processor-level TestForward,
	// which would move the server's copy directly and prove nothing about the RPC).
	static float CtrlForward = 0.f;
	static FAutoConsoleVariableRef CVarCtrlForward(TEXT("MMO.Test.CtrlForward"), CtrlForward,
		TEXT("Non-zero: local controller injects this as forward input (flows through fragment + RPC)."),
		ECVF_Cheat);
}

AMMOPlayerController::AMMOPlayerController()
{
	PrimaryActorTick.bCanEverTick = true;

	Waiting = EMMOCommand::Count;

	// Client-side tab-target selection. Cheap component; only its owning client ever uses it.
	Targeting = CreateDefaultSubobject<UMMOTargetingComponent>(TEXT("Targeting"));
}

void AMMOPlayerController::PostInitializeComponents()
{
	Super::PostInitializeComponents();

	// UMassLODSubsystem keys its viewers by the 32-bit hash of the controller's name and asserts when two
	// match. For numbered names that hash is not unique: with 250 players about 3 % of all server starts
	// contain a colliding pair. Pick another name while nobody knows this one yet.
	if (GetNetMode() == NM_Client)
	{
		return;
	}
	auto Collides = [this]()
	{
		const uint32 Hash = GetTypeHash(GetFName());
		for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Other = It->Get();
			if (Other && Other != this && GetTypeHash(Other->GetFName()) == Hash) { return true; }
		}
		return false;
	};
	for (int32 Attempt = 0; Attempt < 16 && Collides(); ++Attempt)
	{
		Rename(*MakeUniqueObjectName(GetOuter(), GetClass()).ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
	}
}

void AMMOPlayerController::BeginPlay()
{
	// NOT Super::BeginPlay(). See the class comment: this skips AControllerBase,
	// AWidgetController, AExtendedControllerBase and ACustomControllerBase, whose BeginPlay
	// bodies set up RTS HUD/camera/minimap state we do not have and do not want.
	APlayerController::BeginPlay();

	// The one thing AControllerBase::BeginPlay did that we DO want, done here explicitly rather
	// than by inheriting the rest of it.
	if (HasAuthority())
	{
		if (UPlayerTeamSubsystem* TeamSubsystem = GetGameInstance()->GetSubsystem<UPlayerTeamSubsystem>())
		{
			AlliedTeamsMask = TeamSubsystem->GetAlliedTeamsMask(SelectableTeamId);
		}
	}

	if (IsLocalController())
	{
		// Tab targeting needs a pointer. It only disappears while the left button turns the camera.
		bEnableClickEvents = true;
		bEnableMouseOverEvents = true;
		ShowCursor(true);
		if (GEngine && bHideDebugMessages)
		{
			bHadDebugMessages = GEngine->bEnableOnScreenDebugMessages;
			GEngine->bEnableOnScreenDebugMessages = false; // the weapon Blueprints print their ammo
		}
	}
}

void AMMOPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GEngine && bHadDebugMessages) { GEngine->bEnableOnScreenDebugMessages = true; } // an editor setting outlives the game
	bHadDebugMessages = false;
	Super::EndPlay(Reason);
}

void AMMOPlayerController::Tick(float DeltaSeconds)
{
	// NOT Super::Tick(). AControllerBase::Tick traces under the cursor every frame with no
	// IsLocalController() gate — 250 controllers on a zone server means 250 pointless world
	// traces per frame. See the class comment.
	APlayerController::Tick(DeltaSeconds);

	// OnPossess is server-only, so the client owner's pawn must be resolved here every frame.
	ResolveMMOCharacter();

	if (IsLocalController() && MMOCharacter)
	{
		if (MappedRevision != FMMOControls::Get().GetRevision()) { BuildMapping(); }
		if (!bEffectsWarm && GetWorld()->GetTimeSeconds() > 1.0) { bEffectsWarm = true; WarmEffects(); }
		// The game was started in a headset, or it was put on.
		const bool bHeadset = GEngine && GEngine->XRSystem.IsValid() && GEngine->StereoRenderingDevice.IsValid() && GEngine->StereoRenderingDevice->IsStereoEnabled();
		if (bHeadset != bInHeadset)
		{
			bInHeadset = bHeadset;
			MMOCharacter->SetViewMode(bHeadset ? EMMOViewMode::VR : EMMOViewMode::ThirdPerson);
		}
		UpdateView(DeltaSeconds);
		FVector2f MoveInput = GetMoveKeys();
		float ViewYaw = Heading;

		if (MMOTestInputCVars::CtrlForward != 0.f)
		{
			MoveInput = FVector2f(0.f, MMOTestInputCVars::CtrlForward);
		}
		else if (bExternalMoveActive)
		{
			// A treadmill / Virtualizer drove movement this tick — it overrides keyboard input and
			// supplies its own reference frame (the ring/body yaw).
			MoveInput = ExternalMove;
			ViewYaw = ExternalViewYaw;
		}

		MMOCharacter->ApplyPlayerInput(MoveInput, ViewYaw);
		bExternalMoveActive = false; // require a fresh call next tick
	}
}

void AMMOPlayerController::SetExternalMoveInput(FVector2f Move, float ViewYaw)
{
	ExternalMove = Move;
	ExternalViewYaw = ViewYaw;
	bExternalMoveActive = true;
}

void AMMOPlayerController::WarmEffects()
{
	UMMOEffectSubsystem* Effects = GetWorld()->GetSubsystem<UMMOEffectSubsystem>();
	if (!Effects) { return; }
	TArray<const UMMOAbilityVisual*> All;
	if (const UMMOClassComponent* Classes = MMOCharacter->GetClasses())
	{
		auto Collect = [&All](const TArray<FMMOSpell>& Spells) { for (const FMMOSpell& Spell : Spells) { All.Add(Spell.Visual); } };
		for (int32 i = 0; i < Classes->NumClasses(); ++i)
		{
			const UMMOClassData* Class = Classes->GetClassData(i);
			if (!Class) { continue; }
			Collect(Class->Spells);
			Collect(Class->Buffs);
			for (const FMMOClassBranch& Branch : Class->Branches) { Collect(Branch.Buffs); }
		}
	}
	if (const UMMOStatusComponent* Status = UMMOStatusComponent::Find(MMOCharacter); Status && Status->GetVisuals())
	{
		for (const auto& Pair : Status->GetVisuals()->Visuals) { All.Add(Pair.Value); }
	}
	Effects->Warm(All, MMOCharacter);
}

void AMMOPlayerController::OnPossess(APawn* InPawn)
{
	// Server only — see ResolveMMOCharacter for why the client cannot rely on this.
	Super::OnPossess(InPawn);

	MMOCharacter = Cast<AMMOPlayerCharacter>(InPawn);
	if (!MMOCharacter && InPawn)
	{
		UE_LOG(LogMMO, Warning, TEXT("%s possessed %s, which is not an AMMOPlayerCharacter."),
			*GetName(), *InPawn->GetName());
	}
}

void AMMOPlayerController::ResolveMMOCharacter()
{
	// OnPossess is authority-only. On the owning client the pawn arrives through replication
	// (OnRep_Pawn / AcknowledgePossession), and OnPossess never runs there — so caching in
	// OnPossess alone leaves MMOCharacter null on the client, and neither test injection nor
	// real keyboard input would ever drive prediction (verified 2026-07-17: localCtrl=1
	// hasChar=0 on the client owner). Resolve from GetPawn() every frame instead; the cast is
	// cheap and the pawn can change (respawn, possession handoff).
	if (MMOCharacter && MMOCharacter == GetPawn())
	{
		return;
	}
	MMOCharacter = Cast<AMMOPlayerCharacter>(GetPawn());
}

void AMMOPlayerController::SetupInputComponent()
{
	// APlayerController::SetupInputComponent creates the component. AControllerBase's override
	// only calls Super, so going through it costs nothing — but staying consistent with
	// BeginPlay/Tick, we call the base we actually mean.
	APlayerController::SetupInputComponent();

	UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent);
	if (!EIC)
	{
		UE_LOG(LogMMO, Error, TEXT("%s: InputComponent is not a UEnhancedInputComponent."), *GetName());
		return;
	}

	auto MakeAction = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Action = NewObject<UInputAction>(this, Name, RF_Transient);
		Action->ValueType = Type;
		return Action;
	};
	CommandActions.Reset();
	for (int32 i = 0; i < int32(EMMOCommand::Count); ++i)
	{
		const EMMOCommand Command = EMMOCommand(i);
		UInputAction* Action = MakeAction(FMMOControls::Info(Command).Id, EInputActionValueType::Boolean);
		CommandActions.Add(Action);
		EIC->BindAction(Action, ETriggerEvent::Started, this, &AMMOPlayerController::OnCommandDown, Command);
		EIC->BindAction(Action, ETriggerEvent::Completed, this, &AMMOPlayerController::OnCommandUp, Command);
		EIC->BindAction(Action, ETriggerEvent::Canceled, this, &AMMOPlayerController::OnCommandUp, Command);
	}
	LookAction = MakeAction(TEXT("Look"), EInputActionValueType::Axis2D);
	ZoomAction = MakeAction(TEXT("Zoom"), EInputActionValueType::Axis1D);
	CameraAction = MakeAction(TEXT("TurnCamera"), EInputActionValueType::Boolean);
	SteerAction = MakeAction(TEXT("Steer"), EInputActionValueType::Boolean);
	EIC->BindAction(SteerAction, ETriggerEvent::Started, this, &AMMOPlayerController::OnSteerDown);
	EIC->BindAction(SteerAction, ETriggerEvent::Completed, this, &AMMOPlayerController::OnSteerUp);
	EIC->BindAction(SteerAction, ETriggerEvent::Canceled, this, &AMMOPlayerController::OnSteerUp);
	EIC->BindAction(LookAction, ETriggerEvent::Triggered, this, &AMMOPlayerController::OnLook);
	EIC->BindAction(ZoomAction, ETriggerEvent::Triggered, this, &AMMOPlayerController::OnZoom);
	EIC->BindAction(CameraAction, ETriggerEvent::Started, this, &AMMOPlayerController::OnCameraDown);
	EIC->BindAction(CameraAction, ETriggerEvent::Completed, this, &AMMOPlayerController::OnCameraUp);
	EIC->BindAction(CameraAction, ETriggerEvent::Canceled, this, &AMMOPlayerController::OnCameraUp);
}

void AMMOPlayerController::BuildMapping()
{
	UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer());
	if (!Subsystem || CommandActions.IsEmpty()) { return; }
	if (Mapping) { Subsystem->RemoveMappingContext(Mapping); }
	Mapping = NewObject<UInputMappingContext>(this, NAME_None, RF_Transient);
	const FMMOControls& Controls = FMMOControls::Get();
	for (int32 i = 0; i < CommandActions.Num(); ++i)
	{
		const FKey Key = Controls.GetKey(EMMOCommand(i));
		// The right button steers while it is held. OnSteerUp runs the command it carries after a short click.
		if (Key.IsValid() && Key != EKeys::RightMouseButton) { Mapping->MapKey(CommandActions[i], Key); }
	}
	Mapping->MapKey(LookAction, EKeys::Mouse2D);
	Mapping->MapKey(ZoomAction, EKeys::MouseWheelAxis);
	Mapping->MapKey(CameraAction, EKeys::LeftMouseButton);
	Mapping->MapKey(SteerAction, EKeys::RightMouseButton);
	Subsystem->AddMappingContext(Mapping, MappingPriority);
	MappedRevision = Controls.GetRevision();
	HeldCommands = 0;
}

bool AMMOPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD());
	if (Params.Event == IE_Pressed && Waiting != EMMOCommand::Count)
	{
		if (Params.Key == EKeys::Escape || FMMOControls::CanBind(Params.Key))
		{
			if (Params.Key != EKeys::Escape) { FMMOControls::Get().SetKey(Waiting, Params.Key); }
			Waiting = EMMOCommand::Count;
			return true;
		}
	}
	else if (Hud && Hud->IsTyping() && (Params.Event == IE_Pressed || Params.Event == IE_Repeat) && Params.Key != EKeys::Escape && !Params.Key.IsMouseButton() && !Params.Key.IsAnalog()
		&& Params.Key != EKeys::MouseScrollUp && Params.Key != EKeys::MouseScrollDown && Params.Key != EKeys::LeftShift && Params.Key != EKeys::RightShift)
	{
		Hud->OnTyped(Params.Key, IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift));
		return true;
	}
	else if (Params.Event == IE_Pressed && Params.Key == EKeys::Escape && Hud)
	{
		Hud->OnEscape();
		return true;
	}
	return Super::InputKey(Params);
}

void AMMOPlayerController::WaitForKey(EMMOCommand Command)
{
	Waiting = Command;
}

void AMMOPlayerController::ShowCursor(bool bShow)
{
	SetShowMouseCursor(bShow);
	if (bShow)
	{
		FInputModeGameAndUI Mode;
		Mode.SetHideCursorDuringCapture(false);
		Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(Mode);
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
	}
}

FVector2f AMMOPlayerController::GetMoveKeys() const
{
	auto Axis = [this](EMMOCommand Plus, EMMOCommand Minus) { return (IsHeld(Plus) ? 1.f : 0.f) - (IsHeld(Minus) ? 1.f : 0.f); };
	FVector2f Move(Axis(EMMOCommand::StrafeRight, EMMOCommand::StrafeLeft), Axis(EMMOCommand::Forward, EMMOCommand::Back));
	if (bSteering)
	{
		// The mouse turns, so the turn keys are free to step aside.
		Move.X = FMath::Clamp(Move.X + Axis(EMMOCommand::TurnRight, EMMOCommand::TurnLeft), -1.f, 1.f);
		if (bTurningCamera) { Move.Y = 1.f; }
	}
	return Move;
}

void AMMOPlayerController::UpdateView(float DeltaSeconds)
{
	// Somebody else turned the view: a respawn, the server, a test. That is the new heading.
	const FRotator Now = GetControlRotation();
	if (!Now.Equals(LastView, 0.05f))
	{
		Heading = Now.Yaw;
		Orbit = 0.f;
		if (LastView.Pitch > -500.f || !FMath::IsNearlyZero(Now.Pitch)) { ViewPitch = FRotator::NormalizeAxis(Now.Pitch); }
	}
	const float Turn = bSteering ? 0.f : (IsHeld(EMMOCommand::TurnRight) ? 1.f : 0.f) - (IsHeld(EMMOCommand::TurnLeft) ? 1.f : 0.f);
	Heading = FRotator::NormalizeAxis(Heading + Turn * TurnRate * DeltaSeconds);
	if (!bTurningCamera && !bSteering) { Orbit = FMath::FInterpTo(Orbit, 0.f, DeltaSeconds, CameraReturnSpeed); }
	SetControlRotation(FRotator(ViewPitch, Heading + Orbit, 0.f));
	LastView = GetControlRotation();
}

void AMMOPlayerController::OnLook(const FInputActionValue& Value)
{
	if (!bTurningCamera && !bSteering) { return; }
	const FVector2D Axis = Value.Get<FVector2D>();
	const FMMOControls& Controls = FMMOControls::Get();
	const float Degrees = 2.5f * Controls.Sensitivity; // what the engine's own look input uses
	float& Turned = bSteering ? Heading : Orbit;
	Turned = FRotator::NormalizeAxis(Turned + Axis.X * Degrees * (Controls.bInvertX ? -1.f : 1.f));
	SteerTravel += Axis.Size();
	ViewPitch = FMath::Clamp(ViewPitch + Axis.Y * Degrees * (Controls.bInvertY ? -1.f : 1.f), -80.f, 60.f);
	CameraTravel += Axis.Size();
}

int32 AMMOPlayerController::GetAbilityBar() const
{
	return MMOCharacter && MMOCharacter->GetAbilityCount(AbilityBar) > 0 ? AbilityBar : 0; // without a class there are no buffs
}

void AMMOPlayerController::SwitchAbilityBar(int32 Step)
{
	constexpr int32 Num = AMMOPlayerCharacter::NumBars;
	AbilityBar = GetAbilityBar();
	for (int32 i = 0; i < Num && MMOCharacter; ++i)
	{
		AbilityBar = (AbilityBar + Step + Num) % Num;
		if (MMOCharacter->GetAbilityCount(AbilityBar) > 0) { break; }
	}
}

void AMMOPlayerController::OnZoom(const FInputActionValue& Value)
{
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD()); Hud && Hud->IsMapOpen()) { Hud->ZoomMap(Value.Get<float>()); return; }
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD()); Hud && Hud->IsCreating()) { Hud->ZoomFigure(Value.Get<float>()); return; }
	if (!IsInputKeyDown(EKeys::LeftControl) && !IsInputKeyDown(EKeys::RightControl))
	{
		// One notch, one step: fast wheels send several at once.
		const double Now = FPlatformTime::Seconds();
		if (Now - WheelTime > 0.12) { SwitchAbilityBar(Value.Get<float>() > 0.f ? -1 : 1); }
		WheelTime = Now;
		return;
	}
	if (MMOCharacter && MMOCharacter->GetRig())
	{
		MMOCharacter->GetRig()->ZoomCamera(Value.Get<float>());
	}
}

void AMMOPlayerController::OnCameraDown()
{
	const AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD());
	if (Hud && Hud->IsPointerOnUI()) { return; }
	bTurningCamera = true;
	CameraTravel = 0.f;
	CameraDownTime = FPlatformTime::Seconds();
	HoldPointer();
}

void AMMOPlayerController::HoldPointer()
{
	if (bTurningCamera && bSteering) { return; } // already hidden by the other button
	GetMousePosition(CursorBefore.X, CursorBefore.Y);
	ShowCursor(false);
}

void AMMOPlayerController::ReleasePointer()
{
	if (bTurningCamera || bSteering) { return; }
	ShowCursor(true);
	SetMouseLocation(FMath::RoundToInt(CursorBefore.X), FMath::RoundToInt(CursorBefore.Y));
}

void AMMOPlayerController::OnSteerDown()
{
	const AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD());
	if (Hud && Hud->IsPointerOnUI()) { return; }
	bSteering = true;
	SteerTravel = 0.f;
	SteerDownTime = FPlatformTime::Seconds();
	// The character turns to where the camera looks.
	Heading = FRotator::NormalizeAxis(Heading + Orbit);
	Orbit = 0.f;
	HoldPointer();
}

void AMMOPlayerController::OnSteerUp()
{
	if (!bSteering) { return; }
	bSteering = false;
	ReleasePointer();
	if (SteerTravel >= 1.5f || FPlatformTime::Seconds() - SteerDownTime >= 0.25) { return; }
	for (int32 i = 0; i < int32(EMMOCommand::Count); ++i)
	{
		if (FMMOControls::Get().GetKey(EMMOCommand(i)) == EKeys::RightMouseButton)
		{
			OnCommandDown(EMMOCommand(i));
			OnCommandUp(EMMOCommand(i));
		}
	}
}

void AMMOPlayerController::OnCameraUp()
{
	if (!bTurningCamera) { return; }
	bTurningCamera = false;
	ReleasePointer();
	// A short press without moving is a click: the first ability, at whoever is there or in the direction of the camera.
	if (CameraTravel >= 1.5f || FPlatformTime::Seconds() - CameraDownTime >= 0.35 || !MMOCharacter) { return; }
	AUnitBase* Unit = bSteering ? nullptr : FindUnitUnderCursor();
	if (Unit && Targeting)
	{
		Targeting->SelectTarget(Unit);
		if (!UMMOGameplayAbility::IsHostile(MMOCharacter, Unit)) { return; } // a friend is only selected
	}
	if (!MMOCharacter->GetMount()) { UseAbility(0, Unit); }
}

bool AMMOPlayerController::DropTarget()
{
	if (!Targeting || !MMOCharacter || !MMOCharacter->GetCurrentTarget()) { return false; }
	Targeting->SelectTarget(nullptr);
	return true;
}

AUnitBase* AMMOPlayerController::FindUnitUnderCursor() const
{
	FVector2D Cursor = CursorBefore;
	if (!bTurningCamera && !bSteering) { GetMousePosition(Cursor.X, Cursor.Y); }
	FVector From, Direction;
	return DeprojectScreenPositionToWorld(Cursor.X, Cursor.Y, From, Direction) ? FindUnitOnRay(From, Direction) : nullptr;
}

AUnitBase* AMMOPlayerController::FindUnitOnRay(const FVector& From, const FVector& Direction, double Tolerance, double PerDistance) const
{
	if (!MMOCharacter) { return nullptr; }
	// By shape and not by a trace: distant bodies are instances without collision.
	AUnitBase* Best = nullptr;
	double BestDistance = 12000.0;
	for (TActorIterator<AUnitBase> It(GetWorld()); It; ++It)
	{
		// Other players as well: healers need them, and duel and arena opponents are of the same team.
		if (*It == MMOCharacter || (It->TeamId == MMOCharacter->TeamId && !It->IsA<AMMOPlayerCharacter>()) || !It->Attributes || It->Attributes->GetHealth() <= 0.f) { continue; }
		float Radius = 50.f, HalfHeight = 90.f;
		It->GetSimpleCollisionCylinder(Radius, HalfHeight);
		const FVector Center = It->GetActorLocation();
		const double Along = FVector::DotProduct(Center - From, Direction);
		if (Along <= 0.0 || Along >= BestDistance) { continue; }
		FVector OnRay, OnBody;
		FMath::SegmentDistToSegmentSafe(From, From + Direction * 15000.0, Center - FVector(0, 0, HalfHeight), Center + FVector(0, 0, HalfHeight), OnRay, OnBody);
		// A far enemy is only a few pixels wide; be generous.
		if (FVector::Dist(OnRay, OnBody) <= Radius + Tolerance + Along * PerDistance) { Best = *It; BestDistance = Along; }
	}
	return Best;
}

void AMMOPlayerController::OnCommandDown(EMMOCommand Command)
{
	HeldCommands |= 1ull << uint8(Command);
	RunCommand(Command);
}

void AMMOPlayerController::OnCommandUp(EMMOCommand Command)
{
	HeldCommands &= ~(1ull << uint8(Command));
	if (!MMOCharacter) { return; }
	switch (Command)
	{
	case EMMOCommand::Jump:   MMOCharacter->SetInputButton(EMMOInputButton::Jump, false); break;
	case EMMOCommand::Sprint: MMOCharacter->SetInputButton(EMMOInputButton::Sprint, false); break;
	case EMMOCommand::Crouch: MMOCharacter->SetInputButton(EMMOInputButton::Crouch, false); break;
	default: break;
	}
}

void AMMOPlayerController::RunCommand(EMMOCommand Command)
{
	AMMOPlayerCharacter* Me = MMOCharacter;
	AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD());
	if (!Me) { return; }
	switch (Command)
	{
	case EMMOCommand::Jump:   Me->SetInputButton(EMMOInputButton::Jump, true); break;
	case EMMOCommand::Sprint: Me->SetInputButton(EMMOInputButton::Sprint, true); break;
	case EMMOCommand::Crouch: Me->SetInputButton(EMMOInputButton::Crouch, true); break;
	case EMMOCommand::ViewMode: if (Me->GetRig()) { Me->GetRig()->ToggleFlatViewMode(); } break;
	case EMMOCommand::NextTarget: if (Targeting) { Targeting->CycleTarget(); } break;
	case EMMOCommand::Attack:
	{
		AUnitBase* Unit = Hud && Hud->IsPointerOnUI() ? nullptr : FindUnitUnderCursor();
		if (Unit && Targeting) { Targeting->SelectTarget(Unit); }
		if (!Unit) { Unit = Cast<AUnitBase>(Me->GetCurrentTarget()); }
		if (Unit) { Me->RequestFirePrimary(Unit->GetActorLocation()); }
		break;
	}
	case EMMOCommand::Professions:  if (Hud) { Hud->ToggleProfessions(); } break;
	case EMMOCommand::Interact:
		if (AActor* Thing = Me->FindInteractable())
		{
			if (Cast<AMMOResourceNode>(Thing)) { FaceTo(Thing->GetActorLocation()); }
			if (const AMMOVendor* Vendor = Cast<AMMOVendor>(Thing)) { if (Hud && Vendor->bContractBoard) { Hud->ToggleContracts(); } else if (Hud) { Hud->ToggleStore(); } }
			else if (const AMMOPortal* Portal = Cast<AMMOPortal>(Thing); Portal && Portal->Kind == EMMOPortalKind::Arena) { if (Hud) { Hud->ToggleArena(); } }
			else if (Portal && Portal->Kind == EMMOPortalKind::GroupBoard) { if (Hud) { Hud->ToggleGroups(); } }
			else if (Portal && Portal->Kind == EMMOPortalKind::Guild) { if (Hud) { Hud->ToggleGuild(); } }
			else if (Portal && Portal->Kind == EMMOPortalKind::Auction) { if (Hud) { Hud->ToggleAuction(); } }
			else if (Portal && Portal->Kind == EMMOPortalKind::Trainer) { if (Hud) { Hud->ToggleProfessions(); } }
			else
			{
				if (Portal && Portal->EnterSound) { UGameplayStatics::PlaySound2D(this, UMMOSoundSet::Pick(Portal->EnterSound), 0.7f); }
				Me->Server_Interact(Thing);
			}
		}
		else if (FVector Tree; Me->GetProfessions()->FindTree(Tree)) { FaceTo(Tree); Me->GetProfessions()->Server_Fell(Tree); }
		break;
	case EMMOCommand::Ability1: case EMMOCommand::Ability2: case EMMOCommand::Ability3: case EMMOCommand::Ability4: case EMMOCommand::Ability5: case EMMOCommand::Ability6: case EMMOCommand::Ability7: case EMMOCommand::Ability8:
		UseAbility(int32(Command) - int32(EMMOCommand::Ability1) + GetAbilityBar() * UMMOClassData::MaxSpells);
		break;
	case EMMOCommand::SwitchBar:    SwitchAbilityBar(); break;
	case EMMOCommand::Map:          if (Hud) { Hud->ToggleMap(); } break;
	case EMMOCommand::Inventory:    if (Hud) { Hud->ToggleInventory(); } break;
	case EMMOCommand::QuestLog:     if (Hud) { Hud->ToggleQuestLog(); } break;
	case EMMOCommand::Talents:      if (Hud) { Hud->ToggleTalents(); } break;
	case EMMOCommand::Achievements: if (Hud) { Hud->ToggleAchievements(); } break;
	case EMMOCommand::Guild:        if (Hud) { Hud->ToggleGuild(); } break;
	case EMMOCommand::Store:        if (Hud) { Hud->ToggleStore(); } break;
	case EMMOCommand::Menu:         if (Hud) { Hud->ToggleMenu(); } break;
	case EMMOCommand::PartyInvite:  if (Me->GetParty()) { Me->GetParty()->Server_InviteNearest(); } break;
	case EMMOCommand::PartyAccept:  AcceptInvitation(); break;
	case EMMOCommand::PartyLeave:   if (Me->GetParty()) { Me->GetParty()->Server_LeaveParty(); } break;
	case EMMOCommand::Trade:        if (Me->GetTrade()) { Me->GetTrade()->Server_RequestTrade(); } break;
	case EMMOCommand::Duel:         if (Me->GetDuel()) { Me->GetDuel()->Server_ChallengeNearest(); } break;
	default: break; // movement is read every frame
	}
}

void AMMOPlayerController::FaceTo(const FVector& Where)
{
	const FVector Way = MMOCharacter ? Where - MMOCharacter->GetActorLocation() : FVector::ZeroVector;
	if (Way.SizeSquared2D() < 100.0) { return; }
	const float Seen = Heading + Orbit;
	Heading = FRotator::NormalizeAxis(float(FMath::RadiansToDegrees(FMath::Atan2(Way.Y, Way.X))));
	Orbit = FRotator::NormalizeAxis(Seen - Heading); // the camera stays where it is
}

void AMMOPlayerController::UseAbility(int32 Slot, const AActor* Clicked)
{
	if (!MMOCharacter) { return; }
	const FMMOSpell* Spell = MMOCharacter->GetSpellInfo(Slot);
	const bool bAttack = Spell ? !Spell->IsFriendly() && Spell->Shape != EMMOSpellShape::Self && Spell->Shape != EMMOSpellShape::AroundCaster
		: Slot < UMMOClassData::MaxSpells && MMOCharacter->GetAbilityInfo(Slot) != nullptr;
	const FVector2f Keys = GetMoveKeys();
	if (bAttack && !bInHeadset && !MMOCharacter->IsMMODead() && !MMOCharacter->IsIncapacitated())
	{
		// Nobody strikes over the shoulder. The camera stays where it is for the moment and follows.
		const AActor* Target = Clicked ? Clicked : MMOCharacter->GetCurrentTarget();
		const bool bFoe = UMMOGameplayAbility::IsHostile(MMOCharacter, Target);
		const float Seen = Heading + Orbit;
		const float Wanted = bFoe ? float((Target->GetActorLocation() - MMOCharacter->GetActorLocation()).Rotation().Yaw) : Seen;
		// Who is walking keeps the way: the keys are relative to the body.
		if (!bSteering && Keys.IsNearlyZero() && FMath::Abs(FRotator::NormalizeAxis(Wanted - Heading)) > (bFoe ? 35.f : 2.f))
		{
			Heading = FRotator::NormalizeAxis(Wanted);
			Orbit = FRotator::NormalizeAxis(Seen - Heading);
		}
	}
	MMOCharacter->ActivateAbilitySlot(Slot);
}

void AMMOPlayerController::AcceptInvitation()
{
	if (!MMOCharacter) { return; }
	// One "accept" key, priority: duel challenge, then trade, then guild, then party.
	if (MMOCharacter->GetDuel() && MMOCharacter->GetDuel()->HasPendingChallenge())
	{
		MMOCharacter->GetDuel()->Server_AcceptChallenge();
	}
	else if (MMOCharacter->GetTrade() && MMOCharacter->GetTrade()->HasPendingRequest())
	{
		MMOCharacter->GetTrade()->Server_AcceptTrade();
	}
	else if (MMOCharacter->GetGuild() && MMOCharacter->GetGuild()->HasPendingInvite())
	{
		MMOCharacter->GetGuild()->Server_AcceptInvite();
	}
	else if (MMOCharacter->GetParty())
	{
		MMOCharacter->GetParty()->Server_AcceptInvite();
	}
}
