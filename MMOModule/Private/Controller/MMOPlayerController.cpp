// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Controller/MMOPlayerController.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/MMOCharacterRigComponent.h"
#include "Combat/MMOTargetingComponent.h"
#include "UI/MMOHUD.h"
#include "Party/MMOPartyComponent.h"
#include "Combat/MMODuelComponent.h"
#include "Guild/MMOGuildComponent.h"
#include "Trade/MMOTradeComponent.h"
#include "Core/MMOGameplayTags.h"
#include "Controller/Input/InputConfig.h"
#include "System/PlayerTeamSubsystem.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "MMOLog.h"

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

	// Client-side tab-target selection. Cheap component; only its owning client ever uses it.
	Targeting = CreateDefaultSubobject<UMMOTargetingComponent>(TEXT("Targeting"));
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
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
		{
			if (FlatMappingContext)
			{
				Subsystem->AddMappingContext(FlatMappingContext, MappingPriority);
			}
			else
			{
				UE_LOG(LogMMO, Warning, TEXT("%s has no FlatMappingContext — no input will reach this controller."), *GetName());
			}
		}

		// An RPG needs a free look, not a cursor.
		SetShowMouseCursor(false);
		SetInputMode(FInputModeGameOnly());
	}
}

void AMMOPlayerController::Tick(float DeltaSeconds)
{
	// NOT Super::Tick(). AControllerBase::Tick traces under the cursor every frame with no
	// IsLocalController() gate — 250 controllers on a zone server means 250 pointless world
	// traces per frame. See the class comment.
	APlayerController::Tick(DeltaSeconds);

	// OnPossess is server-only, so the client owner's pawn must be resolved here every frame.
	ResolveMMOCharacter();

	// Push intent once per frame rather than per input event: Enhanced Input fires Move only
	// while a key is held, so an event-driven write would never deliver the "released, stop"
	// edge, and the entity would keep walking on the last non-zero vector.
	if (IsLocalController() && MMOCharacter)
	{
		FVector2f MoveInput = CachedMoveInput;
		float ViewYaw = GetControlRotation().Yaw;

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
		CachedMoveInput = FVector2f::ZeroVector;
		bExternalMoveActive = false; // require a fresh call next tick
	}
}

void AMMOPlayerController::SetExternalMoveInput(FVector2f Move, float ViewYaw)
{
	ExternalMove = Move;
	ExternalViewYaw = ViewYaw;
	bExternalMoveActive = true;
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

void AMMOPlayerController::BindTaggedAction(UEnhancedInputComponent* EIC, const FGameplayTag& Tag,
	ETriggerEvent Event, void (AMMOPlayerController::*Func)(const FInputActionValue&))
{
	if (!InputConfig)
	{
		return;
	}

	if (const UInputAction* Action = InputConfig->FindInputActionForTag(Tag))
	{
		EIC->BindAction(Action, Event, this, Func);
	}
	else
	{
		// Loud, because a silently unbound action looks exactly like broken hardware.
		UE_LOG(LogMMO, Warning, TEXT("InputConfig '%s' has no action for tag '%s'."),
			*InputConfig->GetName(), *Tag.ToString());
	}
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

	if (!InputConfig)
	{
		UE_LOG(LogMMO, Warning, TEXT("%s has no InputConfig — no actions bound."), *GetName());
		return;
	}

	// Tags are qualified rather than pulled in with `using namespace`: the handlers share their
	// names, and a member function shadows a namespace-scope name, so the unqualified form
	// silently resolves to the method and fails to compile.
	BindTaggedAction(EIC, MMOGameplayTags::Input_Move,           ETriggerEvent::Triggered, &AMMOPlayerController::Input_Move);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Look,           ETriggerEvent::Triggered, &AMMOPlayerController::Input_Look);
	BindTaggedAction(EIC, MMOGameplayTags::Input_ToggleViewMode, ETriggerEvent::Started,   &AMMOPlayerController::Input_ToggleViewMode);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Zoom,           ETriggerEvent::Triggered, &AMMOPlayerController::Input_Zoom);

	// Buttons need both edges: Started sets the bit, Completed clears it. Binding only Started
	// would latch sprint/crouch on forever.
	BindTaggedAction(EIC, MMOGameplayTags::Input_Jump,   ETriggerEvent::Started,   &AMMOPlayerController::Input_Jump);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Jump,   ETriggerEvent::Completed, &AMMOPlayerController::Input_Jump);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Sprint, ETriggerEvent::Started,   &AMMOPlayerController::Input_Sprint);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Sprint, ETriggerEvent::Completed, &AMMOPlayerController::Input_Sprint);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Crouch, ETriggerEvent::Started,   &AMMOPlayerController::Input_Crouch);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Crouch, ETriggerEvent::Completed, &AMMOPlayerController::Input_Crouch);

	// Fire on press. The weapon's own fire-rate/cooldown (WeaponModule) rate-limits held-down fire,
	// so binding Started (not Triggered) is enough and avoids one activation attempt per frame.
	BindTaggedAction(EIC, MMOGameplayTags::Input_Attack, ETriggerEvent::Started,   &AMMOPlayerController::Input_Attack);

	// Tab targeting.
	BindTaggedAction(EIC, MMOGameplayTags::Input_CycleTarget, ETriggerEvent::Started, &AMMOPlayerController::Input_CycleTarget);

	// Ability bar 1..5 → slots 0..4.
	BindTaggedAction(EIC, MMOGameplayTags::Input_Ability1, ETriggerEvent::Started, &AMMOPlayerController::Input_Ability1);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Ability2, ETriggerEvent::Started, &AMMOPlayerController::Input_Ability2);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Ability3, ETriggerEvent::Started, &AMMOPlayerController::Input_Ability3);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Ability4, ETriggerEvent::Started, &AMMOPlayerController::Input_Ability4);
	BindTaggedAction(EIC, MMOGameplayTags::Input_Ability5, ETriggerEvent::Started, &AMMOPlayerController::Input_Ability5);

	BindTaggedAction(EIC, MMOGameplayTags::Input_ToggleInventory, ETriggerEvent::Started, &AMMOPlayerController::Input_ToggleInventory);
	BindTaggedAction(EIC, MMOGameplayTags::Input_ToggleStore, ETriggerEvent::Started, &AMMOPlayerController::Input_ToggleStore);
	BindTaggedAction(EIC, MMOGameplayTags::Input_ToggleQuestLog, ETriggerEvent::Started, &AMMOPlayerController::Input_ToggleQuestLog);
	BindTaggedAction(EIC, MMOGameplayTags::Input_ToggleTalents, ETriggerEvent::Started, &AMMOPlayerController::Input_ToggleTalents);
	BindTaggedAction(EIC, MMOGameplayTags::Input_PartyInvite, ETriggerEvent::Started, &AMMOPlayerController::Input_PartyInvite);
	BindTaggedAction(EIC, MMOGameplayTags::Input_PartyAccept, ETriggerEvent::Started, &AMMOPlayerController::Input_PartyAccept);
	BindTaggedAction(EIC, MMOGameplayTags::Input_PartyLeave, ETriggerEvent::Started, &AMMOPlayerController::Input_PartyLeave);
	BindTaggedAction(EIC, MMOGameplayTags::Input_DuelChallenge, ETriggerEvent::Started, &AMMOPlayerController::Input_DuelChallenge);
	BindTaggedAction(EIC, MMOGameplayTags::Input_ToggleAchievements, ETriggerEvent::Started, &AMMOPlayerController::Input_ToggleAchievements);
	BindTaggedAction(EIC, MMOGameplayTags::Input_ToggleGuild, ETriggerEvent::Started, &AMMOPlayerController::Input_ToggleGuild);
	BindTaggedAction(EIC, MMOGameplayTags::Input_TradeRequest, ETriggerEvent::Started, &AMMOPlayerController::Input_TradeRequest);
}

void AMMOPlayerController::Input_Move(const FInputActionValue& Value)
{
	// Intent only — never AddMovementInput (that would drive the CMC that
	// UMMOInertMovementComponent exists to silence) and never a position. The fixed-step
	// processor turns this into motion, identically on client and server.
	CachedMoveInput = FVector2f(Value.Get<FVector2D>());
}

void AMMOPlayerController::Input_Jump(const FInputActionValue& Value)
{
	if (MMOCharacter)
	{
		MMOCharacter->SetInputButton(EMMOInputButton::Jump, Value.Get<bool>());
	}
}

void AMMOPlayerController::Input_Sprint(const FInputActionValue& Value)
{
	if (MMOCharacter)
	{
		MMOCharacter->SetInputButton(EMMOInputButton::Sprint, Value.Get<bool>());
	}
}

void AMMOPlayerController::Input_Crouch(const FInputActionValue& Value)
{
	if (MMOCharacter)
	{
		MMOCharacter->SetInputButton(EMMOInputButton::Crouch, Value.Get<bool>());
	}
}

void AMMOPlayerController::Input_Look(const FInputActionValue& Value)
{
	const FVector2D Axis = Value.Get<FVector2D>();
	AddYawInput(Axis.X * LookSensitivity);
	AddPitchInput(Axis.Y * LookSensitivity);
}

void AMMOPlayerController::Input_ToggleViewMode(const FInputActionValue& /*Value*/)
{
	if (MMOCharacter && MMOCharacter->GetRig())
	{
		MMOCharacter->GetRig()->ToggleFlatViewMode();
	}
}

void AMMOPlayerController::Input_Zoom(const FInputActionValue& Value)
{
	if (MMOCharacter && MMOCharacter->GetRig())
	{
		MMOCharacter->GetRig()->AddCameraDistance(-Value.Get<float>() * 50.f);
	}
}

void AMMOPlayerController::Input_Attack(const FInputActionValue& /*Value*/)
{
	if (!MMOCharacter)
	{
		return;
	}

	// Aim down the camera view: trace from the eye forward and fire at whatever it hits, or at the
	// far endpoint if the trace hits nothing. Works identically in first- and third-person because
	// GetPlayerViewPoint returns the active camera POV either way.
	FVector ViewLoc;
	FRotator ViewRot;
	GetPlayerViewPoint(ViewLoc, ViewRot);

	const FVector TraceEnd = ViewLoc + ViewRot.Vector() * 20000.f;
	FVector AimPoint = TraceEnd;

	if (UWorld* World = GetWorld())
	{
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MMOAttackAim), /*bTraceComplex*/ false, MMOCharacter);
		if (World->LineTraceSingleByChannel(Hit, ViewLoc, TraceEnd, ECC_Visibility, Params) && Hit.bBlockingHit)
		{
			AimPoint = Hit.ImpactPoint;
		}
	}

	MMOCharacter->RequestFirePrimary(AimPoint);
}

void AMMOPlayerController::Input_CycleTarget(const FInputActionValue& /*Value*/)
{
	if (Targeting)
	{
		Targeting->CycleTarget();
	}
}

void AMMOPlayerController::Input_ToggleInventory(const FInputActionValue&)
{
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD()))
	{
		Hud->ToggleInventory();
	}
}

void AMMOPlayerController::Input_ToggleStore(const FInputActionValue&)
{
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD()))
	{
		Hud->ToggleStore();
	}
}

void AMMOPlayerController::Input_ToggleQuestLog(const FInputActionValue&)
{
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD()))
	{
		Hud->ToggleQuestLog();
	}
}

void AMMOPlayerController::Input_ToggleTalents(const FInputActionValue&)
{
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD()))
	{
		Hud->ToggleTalents();
	}
}

void AMMOPlayerController::Input_PartyInvite(const FInputActionValue&)
{
	if (MMOCharacter && MMOCharacter->GetParty()) { MMOCharacter->GetParty()->Server_InviteNearest(); }
}

void AMMOPlayerController::Input_PartyAccept(const FInputActionValue&)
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

void AMMOPlayerController::Input_PartyLeave(const FInputActionValue&)
{
	if (MMOCharacter && MMOCharacter->GetParty()) { MMOCharacter->GetParty()->Server_LeaveParty(); }
}

void AMMOPlayerController::Input_DuelChallenge(const FInputActionValue&)
{
	if (MMOCharacter && MMOCharacter->GetDuel()) { MMOCharacter->GetDuel()->Server_ChallengeNearest(); }
}

void AMMOPlayerController::Input_ToggleAchievements(const FInputActionValue&)
{
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD())) { Hud->ToggleAchievements(); }
}

void AMMOPlayerController::Input_ToggleGuild(const FInputActionValue&)
{
	if (AMMOHUD* Hud = Cast<AMMOHUD>(GetHUD())) { Hud->ToggleGuild(); }
}

void AMMOPlayerController::Input_TradeRequest(const FInputActionValue&)
{
	if (MMOCharacter && MMOCharacter->GetTrade()) { MMOCharacter->GetTrade()->Server_RequestTrade(); }
}

void AMMOPlayerController::Input_Ability1(const FInputActionValue&) { if (MMOCharacter) MMOCharacter->ActivateAbilitySlot(0); }
void AMMOPlayerController::Input_Ability2(const FInputActionValue&) { if (MMOCharacter) MMOCharacter->ActivateAbilitySlot(1); }
void AMMOPlayerController::Input_Ability3(const FInputActionValue&) { if (MMOCharacter) MMOCharacter->ActivateAbilitySlot(2); }
void AMMOPlayerController::Input_Ability4(const FInputActionValue&) { if (MMOCharacter) MMOCharacter->ActivateAbilitySlot(3); }
void AMMOPlayerController::Input_Ability5(const FInputActionValue&) { if (MMOCharacter) MMOCharacter->ActivateAbilitySlot(4); }
