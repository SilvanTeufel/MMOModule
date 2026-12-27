// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Characters/MMOPlayerCharacter.h"
#include "Components/MMOInertMovementComponent.h"
#include "Components/MMOCharacterRigComponent.h"
#include "System/MMOViewModeSubsystem.h"
#include "System/MMOServerUnit.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Mass/MMOMovementFragments.h"
#include "Mass/MassActorBindingComponent.h"
#include "Mass/Replication/RTSWorldCacheSubsystem.h"
#include "Mass/Replication/UnitClientBubbleInfo.h"
#include "MassReplicationFragments.h"
#include "Mass/UnitMassTag.h"
#include "Mass/UnitTagQuery.h"
#include "Engine/LocalPlayer.h"
#include "MassEntityManager.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Net/UnrealNetwork.h"
#include "Mass/MMOPlayerLocomotionProcessor.h"
#include "Settings/MMOModuleSettings.h"
#include "NavigationSystem.h"
#include "MMOLog.h"
#include "AbilitySystemComponent.h"
#include "GameplayEffect.h"
#include "GameFramework/PlayerStart.h"
#include "Instances/MMOArenaComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Economy/MMOAuctionComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Professions/MMOResourceNode.h"
#include "GameFramework/PlayerState.h"
#include "Party/MMOGroupFinder.h"
#include "Instances/MMOInstance.h"
#include "Instances/MMOInstanceSubsystem.h"
#include "Instances/MMOPortal.h"
#include "GameFramework/GameModeBase.h"
#include "EngineUtils.h"
#include "Components/SkeletalMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/WeaponComponent.h"
#include "GAS/GameplayAbilityBase.h"
#include "GAS/GAS.h"
#include "Abilities/MMOCoreAbilities.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOOrbComponent.h"
#include "Classes/MMOSpells.h"
#include "Spawning/MMOThreatComponent.h"
#include "Status/MMOStatusComponent.h"
#include "Progression/MMOProgressionComponent.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Party/MMOPartyComponent.h"
#include "Combat/MMODuelComponent.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Guild/MMOGuildComponent.h"
#include "Trade/MMOTradeComponent.h"
#include "Store/MMOVendor.h"
#include "World/MMOItemPickup.h"
#include "World/MMOMount.h"
#include "Visual/MMOCrowdLook.h"
#include "Visual/MMOEffects.h"
#include "UI/MMOHUD.h"
#include "World/MMORespawnPoint.h"
#include "Mass/MassWeaponFragment.h"
#include "Animation/AnimSequenceBase.h"
#include "Engine/ActorChannel.h"
#include "Engine/DataTable.h"
#include "GameFramework/GameStateBase.h"

namespace MMOReconcileCVars
{
	// Verallgemeinerung der RTS-Prediction-CVars (RTS.ClientPredReanchor / DriftSoft).
	static float SoftThreshold = 5.f;
	static FAutoConsoleVariableRef CVarSoft(TEXT("MMO.Pred.SoftThreshold"), SoftThreshold,
		TEXT("cm: below this, prediction error is ignored."), ECVF_Cheat);

	static float HardThreshold = 100.f;
	static FAutoConsoleVariableRef CVarHard(TEXT("MMO.Pred.HardThreshold"), HardThreshold,
		TEXT("cm: at or above this, snap+replay instead of soft-damp."), ECVF_Cheat);

	static int32 Debug = 0;
	static FAutoConsoleVariableRef CVarDebug(TEXT("MMO.Pred.Debug"), Debug,
		TEXT("1 = log reconciliation (ack, error, snap/damp)."), ECVF_Cheat);
}

namespace
{
	/** From the swing to the hit of an automatic attack; the montages are made for it. */
	constexpr float BasicHitDelay = 0.25f;
}

namespace MMOTexts
{
	static FText NotMounted() { return NSLOCTEXT("MMO", "NotMounted", "Not possible while mounted"); }
	static FText Incapacitated() { return NSLOCTEXT("MMO", "Incapacitated", "You cannot act right now"); }
}

AMMOPlayerCharacter::AMMOPlayerCharacter(const FObjectInitializer& ObjectInitializer)
	// Swap the CMC out at construction. AUnitBase takes an FObjectInitializer, so this reaches
	// ACharacter's subobject before it is created. See UMMOInertMovementComponent.
	: Super(ObjectInitializer.SetDefaultSubobjectClass<UMMOInertMovementComponent>(
			ACharacter::CharacterMovementComponentName))
{
	PrimaryActorTick.bCanEverTick = true;

	// The Mass bubble owns this pawn's transform. Actor movement replication would fight the
	// prediction ring buffer at 2 Hz — RTSUnitTemplate leaves bReplicateMovement on as a
	// harmless fallback for RTS units, but for a predicted pawn it is not harmless.
	SetReplicateMovement(false);

	// AUnitBase ships NetUpdateFrequency = 2 (fine for RTS units; measured in M1). For a
	// predicted player it is far too slow: MMOServerMove would only reconcile twice a second,
	// leaving a large residual error between corrections (measured 2026-07-17: ~40-80 uu at
	// 2 Hz). Bump it so reconciliation and other-client interpolation update smoothly.
	SetNetUpdateFrequency(60.f);
	SetMinNetUpdateFrequency(30.f);

	SpringArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("SpringArm"));
	SpringArm->SetupAttachment(GetCapsuleComponent());
	SpringArm->TargetArmLength = 750.f;
	SpringArm->bUsePawnControlRotation = true;
	SpringArm->bDoCollisionTest = true;
	SpringArm->SetRelativeLocation(FVector(0.f, 0.f, 60.f));

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(SpringArm, USpringArmComponent::SocketName);
	Camera->bUsePawnControlRotation = false;

	Rig = CreateDefaultSubobject<UMMOCharacterRigComponent>(TEXT("Rig"));

	Progression = CreateDefaultSubobject<UMMOProgressionComponent>(TEXT("Progression"));
	Inventory = CreateDefaultSubobject<UMMOInventoryComponent>(TEXT("Inventory"));
	Persistence = CreateDefaultSubobject<UMMOPersistenceComponent>(TEXT("Persistence"));
	Quests = CreateDefaultSubobject<UMMOQuestComponent>(TEXT("Quests"));
	Talents = CreateDefaultSubobject<UMMOTalentComponent>(TEXT("Talents"));
	Party = CreateDefaultSubobject<UMMOPartyComponent>(TEXT("Party"));
	Duel = CreateDefaultSubobject<UMMODuelComponent>(TEXT("Duel"));
	Achievements = CreateDefaultSubobject<UMMOAchievementComponent>(TEXT("Achievements"));
	Guild = CreateDefaultSubobject<UMMOGuildComponent>(TEXT("Guild"));
	Trade = CreateDefaultSubobject<UMMOTradeComponent>(TEXT("Trade"));
	Status = CreateDefaultSubobject<UMMOStatusComponent>(TEXT("Status"));
	Classes = CreateDefaultSubobject<UMMOClassComponent>(TEXT("Classes"));
	Orbs = CreateDefaultSubobject<UMMOOrbComponent>(TEXT("Orbs"));
	Arena = CreateDefaultSubobject<UMMOArenaComponent>(TEXT("Arena"));
	GroupFinder = CreateDefaultSubobject<UMMOGroupFinderComponent>(TEXT("GroupFinder"));
	Supplies = CreateDefaultSubobject<UMMOSupplyComponent>(TEXT("Supplies"));
	Professions = CreateDefaultSubobject<UMMOProfessionComponent>(TEXT("Professions"));
	Auction = CreateDefaultSubobject<UMMOAuctionComponent>(TEXT("Auction"));

	// Default quest table so quests work without BP wiring (referencing MMOModule's own content).
	static ConstructorHelpers::FObjectFinder<UDataTable> QuestDT(TEXT("/MMOModule/MMOModule/Quests/DT_MMOQuests.DT_MMOQuests"));
	if (QuestDT.Succeeded() && Quests)
	{
		Quests->QuestTable = QuestDT.Object;
	}

	// Default item table so the player is item-ready without BP wiring (referencing MMOModule's own
	// content). Designers can override it on the component.
	static ConstructorHelpers::FObjectFinder<UDataTable> ItemDT(TEXT("/MMOModule/MMOModule/Items/DT_MMOItems.DT_MMOItems"));
	if (ItemDT.Succeeded() && Inventory)
	{
		Inventory->ItemTable = ItemDT.Object;
	}

	// Muzzle point for WeaponModule's BP_ShootAbility (it reads GetComponentsByTag("ProjectileSpawn")).
	// Slightly forward + at chest height so shots leave the body, not the feet.
	ProjectileSpawnPoint = CreateDefaultSubobject<USceneComponent>(TEXT("ProjectileSpawnPoint"));
	ProjectileSpawnPoint->SetupAttachment(GetCapsuleComponent());
	ProjectileSpawnPoint->SetRelativeLocation(FVector(50.f, 0.f, 40.f));
	ProjectileSpawnPoint->ComponentTags.Add(FName(TEXT("ProjectileSpawn")));

	// WeaponModule weapon, armed from C++ so a player is combat-ready without BP wiring. The
	// component self-registers its UWeaponAttributeSet onto this unit's ASC in its own BeginPlay
	// (it finds the ASC via IAbilitySystemInterface, which AGASUnit implements).
	WeaponComp = CreateDefaultSubobject<UWeaponComponent>(TEXT("WeaponComp"));

	// Starting weapon data (the "Cube" projectile weapon). Referencing WeaponModule content is
	// allowed; the plugin itself is untouched. LoadDataFromTables() in the component's BeginPlay
	// turns this into AvailableWeapons and seeds ammo.
	static ConstructorHelpers::FObjectFinder<UDataTable> WeaponDT(
		TEXT("/WeaponModule/WeaponModule/DataTables/DT_WeaponData_Start.DT_WeaponData_Start"));
	if (WeaponDT.Succeeded() && WeaponComp)
	{
		WeaponComp->WeaponDataTable = WeaponDT.Object;
	}

	// Grant + expose the weapon abilities, in the same slot order the WeaponModule reference unit
	// (BP_UnitBaseRanged_Weapon) uses: DefaultAbilities[0]=Shoot, [1]=Reload, [2]=SwitchWeapon. The
	// ShootAbility graph reloads by activating slot 1 (AbilityTwo) when the magazine empties, so
	// Reload MUST sit at index 1 or the weapon runs dry and never refills. AAbilityUnit grants
	// OffensiveAbilities at startup (it does NOT grant DefaultAbilities), so each ability is listed
	// there too — that is what actually gives it to the ASC. The firing/reload graphs live in the
	// BP assets; referencing WeaponModule content is allowed, the plugin itself is untouched.
	static ConstructorHelpers::FClassFinder<UGameplayAbilityBase> ShootAbilityBP(
		TEXT("/WeaponModule/WeaponModule/Abilities/BP_ShootAbility"));
	static ConstructorHelpers::FClassFinder<UGameplayAbilityBase> ReloadAbilityBP(
		TEXT("/WeaponModule/WeaponModule/Abilities/Reload/BP_ReloadAbility"));
	static ConstructorHelpers::FClassFinder<UGameplayAbilityBase> SwitchWeaponAbilityBP(
		TEXT("/WeaponModule/WeaponModule/Abilities/BP_SwitchWeaponAbility"));
	if (ShootAbilityBP.Succeeded() && ReloadAbilityBP.Succeeded() && SwitchWeaponAbilityBP.Succeeded())
	{
		DefaultAbilities.Add(ShootAbilityBP.Class);         // slot 0 — primary fire
		DefaultAbilities.Add(ReloadAbilityBP.Class);        // slot 1 — reload (auto-triggered by Shoot)
		DefaultAbilities.Add(SwitchWeaponAbilityBP.Class);  // slot 2 — cycle weapon

		OffensiveAbilities.Add(ShootAbilityBP.Class);
		OffensiveAbilities.Add(ReloadAbilityBP.Class);
		OffensiveAbilities.Add(SwitchWeaponAbilityBP.Class);
	}

	// Ability bar (keys 1..N). These are native C++ abilities — no content assets needed. Order is
	// the slot order: 1=Projectile, 2=Melee, 3=AOE, 4=Heal. Mirrored into OffensiveAbilities so
	// AAbilityUnit grants them at startup; activated by slot via Server_ActivateAbilitySlot.
	MMOAbilityBar.Add(UMMOProjectileAbility::StaticClass());
	MMOAbilityBar.Add(UMMOMeleeAbility::StaticClass());
	MMOAbilityBar.Add(UMMOAoeAbility::StaticClass());
	MMOAbilityBar.Add(UMMOHealAbility::StaticClass());
	MMOAbilityBar.Add(UMMOHeavyShotAbility::StaticClass());
	for (const TSubclassOf<UGameplayAbilityBase>& Ability : MMOAbilityBar)
	{
		if (Ability)
		{
			OffensiveAbilities.Add(Ability);
		}
	}

	// Standard mannequin fit: mesh dropped to the capsule bottom and yawed -90 so it faces the
	// actor's +X forward (the direction the locomotion processor rotates the actor toward). The
	// actual SkeletalMesh + AnimInstance are assigned on the Blueprint (content, set via MCP).
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetRelativeLocationAndRotation(FVector(0.f, 0.f, -88.f), FRotator(0.f, -90.f, 0.f));
	}

	// The pawn yaws from the Mass processor, not from the controller — the camera is free to
	// look around without turning the body. M2 wires the body yaw.
	bUseControllerRotationPitch = false;
	bUseControllerRotationYaw = false;
	bUseControllerRotationRoll = false;
}

void AMMOPlayerCharacter::BeginPlay()
{
	// RTSUnitTemplate has levels of its own. Left on, kills would bring hidden attribute points on top of what the
	// player sees. The levels of the MMO are UMMOProgressionComponent. Set here because the blueprint carries the default.
	AutoLeveling = false;
	// RTSUnitTemplate destroys a unit some seconds after it died. A player is revived instead, and a
	// despawn already on its way would delete the living pawn. Set here so no Blueprint default wins.
	DestroyAfterDeath = false;

	Super::BeginPlay();

	// RTSUnitTemplate creates a unit's Mass entity from SetupMassOnActor, which is
	// BlueprintCallable and has NO C++ caller — RTS units invoke it from their unit Blueprint's
	// BeginPlay. We call it from C++ so a player character works without depending on Blueprint
	// wiring somebody could forget.
	if (MassActorBindingComponent)
	{
		MassActorBindingComponent->SetupMassOnActor();
	}
	else
	{
		UE_LOG(LogMMO, Error, TEXT("%s has no MassActorBindingComponent — it will never move."), *GetName());
	}

	// (Health is initialized in PossessedBy — the ability system is not ready yet at BeginPlay,
	// so a SetAttributeHealth here silently no-ops. See ApplyDefaultHealth.)

	// AUnitBase hides the skeletal mesh at spawn because RTS units render as ISM instances. The
	// player renders as a full skeletal mesh instead (near-camera quality), and — having dropped
	// FUnitMassTag — no ISM system drives it either, so without this it has NO visible body.
	// Verified 2026-07-18: the hide is a one-time spawn setup, so forcing visible once here holds.
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetVisibility(true, true);
		MeshComp->SetHiddenInGame(false, true);
		MeshComp->SetReceivesDecals(false); // circles on the ground stay on the ground
		MeshComp->SetComponentTickEnabled(true);
	}
	MMOServerUnit::Reduce(*this);
	// Somebody, until a character is loaded: each one looks different, and none is a puppet.
	if (const UMMOAppearanceSet* Set = HasAuthority() && !Appearance.IsSet() ? UMMOAppearanceSet::Get() : nullptr) { SetAppearance(Set->Roll(GetUniqueID() * 7919 + FMath::Rand(), GetRace())); }
	else { RefreshAppearance(); }
	// Units tick four times a second. A player sends input and glides between snapshots in Tick: every frame where
	// somebody watches, and often enough on a server that casts end on time.
	SetActorTickInterval(GetNetMode() == NM_DedicatedServer ? 0.1f : 0.f);

	if (IsLocallyControlled())
	{
		// VR only exists if MMOModuleVR is loaded and registered a rig. On a server build the
		// module is excluded by TargetAllowList, so this is simply false and we stay flat.
		const bool bVRAvailable = UMMOViewModeSubsystem::IsViewModeAvailable(EMMOViewMode::VR);
		UE_LOG(LogMMO, Log, TEXT("%s possessed locally. VR mode available: %s"),
			*GetName(), bVRAvailable ? TEXT("yes") : TEXT("no"));
	}

	// Death is detected by polling Health in Tick (server): RTSUnitTemplate applies damage via
	// Health.SetCurrentValue() directly, so no GAS attribute-change delegate fires — see Tick.
}

namespace
{
	int32 GMMOTagDebug = 0;
	FAutoConsoleVariableRef CVarMMOTagDebug(
		TEXT("MMO.Loco.TagDebug"),
		GMMOTagDebug,
		TEXT("1 = log a player entity's state tags once a second (which movement tags survived creation)."),
		ECVF_Cheat);
}

void AMMOPlayerCharacter::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	UpdateClimb();
	StandOnGround(DeltaSeconds);
	if (bMoveParamsDirty) { RefreshMoveParams(); }

	// Role-gated, matching IsPredictingPawn: an AutonomousProxy predicts and sends; a SimulatedProxy
	// interpolates. Using role (not IsLocallyControlled) keeps the owned pawn out of the interp
	// path even during a one-frame possession flicker — the bug that yanked it to origin.
	const ENetRole LocalRole = GetLocalRole();

	// Server: death + respawn. Damage routes through RTSUnitTemplate's PostGameplayEffectExecute,
	// which sets Health via Health.SetCurrentValue() DIRECTLY (bypassing the ASC), so no GAS value-
	// change delegate ever fires — the only reliable signal is polling the value here. MaxHealth>0
	// gates out the ~6 s startup window where Health/MaxHealth are still 0 (that is not a death).
	if (HasAuthority() && Attributes)
	{
		// The pawn itself replicates only a few times a second. A hit must show at once.
		if (Attributes->GetHealth() < LastSentHealth) { ForceNetUpdate(); MarkFight(); }
		LastSentHealth = Attributes->GetHealth();

		if (bIsDeadMMO)
		{
			// Respawn recovery window: hold at full health so a lingering attacker cannot re-kill
			// the frozen pawn before it finishes recovering. Cheap; the teleport already moved it.
			if (Attributes->GetHealth() < DefaultMaxHealth)
			{
				Attributes->SetAttributeHealth(DefaultMaxHealth);
				UpdateEntityHealth(DefaultMaxHealth, Attributes->GetShield());
			}
		}
		else if (Attributes->GetMaxHealth() > 0.f && Attributes->GetHealth() <= 0.f)
		{
			HandleMMODeath();
		}
		else
		{
			// A blow in the moment of death marks the entity once more, after it was cleaned. It would never move again.
			DropDeadTag(false);
		}

		// Finish a cast when its timer elapses (fires the ability effect).
		if (!bIsDeadMMO && ActiveCastSlot >= 0 && GetSyncedTimeSeconds() >= CastEndTime)
		{
			CompleteCast();
		}

		// Mana regen. Linear refill toward MaxMana; ability-bar casts spend it (Server_ActivateAbilitySlot).
		if (!bIsDeadMMO && Attributes->GetMaxMana() > 0.f && Attributes->GetMana() < Attributes->GetMaxMana())
		{
			const float Rest = GetSyncedTimeSeconds() - GetLastFightTime() > 6.f ? ManaRegenAtRest : 1.f;
			const float NewMana = FMath::Min(Attributes->GetMaxMana(),
				Attributes->GetMana() + (ManaRegenPerSecond * Rest + GetRaceTrait(EMMORaceTrait::ManaRegen)) * DeltaSeconds);
			Attributes->SetAttributeMana(NewMana);
		}

		// Health regen from the Regeneration talent and the race (0 without either). Never revives — only tops up a live body.
		if (!bIsDeadMMO && Talents && Attributes->GetHealth() > 0.f && Attributes->GetHealth() < Attributes->GetMaxHealth())
		{
			const float Regen = Talents->GetBonusHealthRegen() + GetRaceTrait(EMMORaceTrait::HealthRegen);
			if (Regen > 0.f)
			{
				Attributes->SetAttributeHealth(FMath::Min(Attributes->GetMaxHealth(), Attributes->GetHealth() + Regen * DeltaSeconds));
			}
		}

		// One-shot: stop the RTS AI from auto-attacking on its own. The player entity is an enemy of
		// mobs, so the RTS attack pipeline would otherwise pick its own target and fire — we want the
		// auto-attack to follow the TAB target instead. Removing the entity's detection tag drops it
		// out of the RTS acquire→chase→attack loop; our Tick auto-attack below drives combat instead.
		if (!bRtsAutoAttackSuppressed)
		{
			FMassEntityManager* EM = nullptr;
			FMassEntityHandle Entity;
			if (GetMassEntityData(EM, Entity) && EM && Entity.IsSet() && EM->IsEntityValid(Entity))
			{
				// Every hit puts the unit through the host's state machine, which hands the detection tag back to
				// whoever may attack. So "may attack" goes as well: it only means "acquires targets by itself".
				CanAttack = false;
				if (FMassAIStateFragment* State = EM->GetFragmentDataPtr<FMassAIStateFragment>(Entity)) { State->CanAttack = false; }
				EditUnitDetection(false);
				ResetTarget();
				bRtsAutoAttackSuppressed = true;
			}
		}

		UpdateThreat(DeltaSeconds);

		// Tab-target auto-attack. Fire the weapon at the current target while it is hostile and in
		// range (WoW-style: a selected enemy is auto-attacked; no target = no auto-attack).
		if (!bIsDeadMMO)
		{
			AutoAttackTimer += DeltaSeconds;
			float Damage = 0.f, Interval = 0.f, Range = 0.f;
			AUnitBase* TargetUnit = Cast<AUnitBase>(CurrentTarget);
			if (TargetUnit) { GetAttackStats(Damage, Interval, Range); }
			// Neither from the saddle nor in the middle of a cast.
			if (TargetUnit && AutoAttackTimer >= Interval && !Mount && ActiveCastSlot < 0 && !IsIncapacitated() && !Supplies->IsEating() && !Professions->IsWorking() && UMMOGameplayAbility::IsHostile(this, TargetUnit)
				&& UMMOGameplayAbility::IsInRange(this, TargetUnit, Range))
			{
				if (bUseWeaponModuleShot && GetWeaponStyle() == EMMOWeaponStyle::Gun)
				{
					AutoAttackTimer = 0.f;
					Progression->MarkEngaged(TargetUnit);
					if (UMMOThreatComponent* Threat = UMMOThreatComponent::Find(TargetUnit)) { Threat->Add(this, Damage); } // the projectile belongs to the WeaponModule and does not tell
					FirePrimaryAt(TargetUnit->GetActorLocation());
				}
				else if (BasicAttack(TargetUnit)) { AutoAttackTimer = 0.f; }
			}
		}

		// Auto-reload when the magazine runs dry. WeaponModule's ShootAbility does NOT self-reload
		// (verified 2026-07-18: an emptied weapon sits at Ammo 0 with magazines to spare), so drive
		// the granted ReloadAbility (DefaultAbilities slot 1 = AbilityTwo) ourselves. Throttled, and
		// the GAS activation no-ops while a reload is already running, so this never spams.
		if (!bIsDeadMMO && WeaponComp)
		{
			ReloadCheckTimer += DeltaSeconds;
			if (ReloadCheckTimer >= 0.5f)
			{
				ReloadCheckTimer = 0.f;
				const FWeaponData Cur = WeaponComp->GetCurrentWeaponData();
				if (Cur.Ammo <= 0.f)
				{
					if (Cur.AmountMagazines > 0.f)
					{
						// Normal reload: consume a magazine (DefaultAbilities slot 1 = AbilityTwo).
						ActivateAbilityByInputID(EGASAbilityInputID::AbilityTwo, DefaultAbilities,
							FHitResult(), Cast<APlayerController>(GetController()));
					}
					else
					{
						// Magazines exhausted: top the starter weapon back up so a player is never
						// permanently disarmed. This is a deliberate MMO choice (the RTS auto-attack
						// burns through all 90 rounds in ~30 s); swap to ammo pickups / a store later
						// if a real ammo economy is wanted. Done via WeaponModule's public state +
						// SyncAttributesFromWeapon, exactly as the component's own reload path does.
						const int32 Idx = WeaponComp->CurrentWeaponIndex;
						if (WeaponComp->AvailableWeapons.IsValidIndex(Idx))
						{
							FWeaponData& Data = WeaponComp->AvailableWeapons[Idx];
							Data.Ammo = Data.MaxAmmoSpec > 0.f ? Data.MaxAmmoSpec : Data.MaxAmmo;
							Data.AmountMagazines = Data.MaxMagazinesSpec > 0.f ? Data.MaxMagazinesSpec : Data.MaxMagazines;
							WeaponComp->SyncAttributesFromWeapon(Idx);
						}
					}
				}
			}
		}
	}

	if (GetNetMode() != NM_DedicatedServer && (WeaponCheckTimer += DeltaSeconds) > 0.2f)
	{
		WeaponCheckTimer = 0.f;
		HideModuleWeapon();
	}

	if (IsLocallyControlled()) { UpdateLook(); }
	if (LocalRole == ROLE_AutonomousProxy)
	{
		// Owning client: ship the recent unacked commands as an overlapping batch. Unreliable, but
		// the overlap means a single dropped packet is covered by the next send. The batch is
		// bounded (RecordPredictedCommand caps UnackedCommands); acked ones are pruned in OnRep.
		if (UnackedCommands.Num() > 0)
		{
			// Send the OLDEST unacked commands, not the newest. The server processes strictly in
			// order and stalls at the first gap, so what it needs is LastProcessedSeq+1 — which,
			// since UnackedCommands is pruned by the ack, is the FRONT of this list. Sending the
			// newest would starve a stalled server of the exact command it is waiting for.
			//
			// A generous overlapping window (32) so any short delivery gap is re-covered by the
			// next send before the server's skip-fallback would have to kick in. 32 commands at
			// ~60/s is ~0.5 s of redundancy; the payload is tiny (a few floats each).
			const int32 SendCount = FMath::Min(UnackedCommands.Num(), 32);
			TArray<FMMOInputCmd> Batch;
			Batch.Append(&UnackedCommands[0], SendCount);
			Server_SendCommands(Batch);
		}
	}
	else if (LocalRole == ROLE_SimulatedProxy && IsPassenger())
	{
		Snapshots.Reset(); // the seat moves him; old positions must not be played back after getting off
	}
	else if (LocalRole == ROLE_SimulatedProxy && !IsPassenger())
	{
		UpdateInterpolation(DeltaSeconds);
	}

	// Diagnostic (2026-07-17): the exclusion plan relies on FMassStateStopMovementTag being
	// PRESENT so the RTS movement/sync processors skip this entity. But CreateAndLinkOwnerToMassEntity
	// fires a NeedsInitialKick and the state machine's SwitchState is "remove all state tags,
	// add one" — if it strips StopMovement, the RTS pipeline reclaims the transform. Log the
	// actual tag state once a second so we know instead of guess.
	if (GMMOTagDebug == 0)
	{
		return;
	}

	TagDumpTimer += DeltaSeconds;
	if (TagDumpTimer < 1.f)
	{
		return;
	}
	TagDumpTimer = 0.f;

	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	if (GetMassEntityData(EM, Entity) && EM && Entity.IsSet() && EM->IsEntityValid(Entity))
	{
		auto Has = [&](const UScriptStruct* T) { return DoesEntityHaveTag(*EM, Entity, T) ? 1 : 0; };
		UE_LOG(LogMMOPrediction, Warning,
			TEXT("%s TAGS stopMove=%d run=%d chase=%d idle=%d patrol=%d needsKick=%d mmoPlayer=%d"),
			*GetName(),
			Has(FMassStateStopMovementTag::StaticStruct()),
			Has(FMassStateRunTag::StaticStruct()),
			Has(FMassStateChaseTag::StaticStruct()),
			Has(FMassStateIdleTag::StaticStruct()),
			Has(FMassStatePatrolTag::StaticStruct()),
			Has(FMassStateNeedsInitialKickTag::StaticStruct()),
			Has(FMMOPlayerControlledTag::StaticStruct()));
	}
}

void AMMOPlayerCharacter::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);

	// Health init is genuinely awkward here (all measured 2026-07-18):
	//  - Non-zero Health is REQUIRED or the player is invisible to AI (presence signaling only
	//    broadcasts Health>0) AND is treated as a DEAD unit — the RTS death pipeline despawned the
	//    player pawn ~30 s after spawn.
	//  - A single set at BeginPlay or PossessedBy reads back 0: the RTS attribute init runs later
	//    and derives MaxHealth from BaseHealth (LevelUnit: `MaxHealth = GetBaseHealth()`), which is
	//    0 for a player (no attribute data table), clobbering an early write.
	// So: set BaseHealth too (so the RTS init itself yields a live MaxHealth), and re-apply over a
	// short bounded window to win against whenever that init lands. The window closes well before
	// it matters — the Mass entity is not created until ~3 s (net.RTS.UnitSignaling.CreationStartDelay).
	if (HasAuthority())
	{
		HealthInitTicks = 0;
		GetWorldTimerManager().SetTimer(HealthInitTimer, this, &AMMOPlayerCharacter::ApplyDefaultHealth, 0.5f, true, 0.f);
	}
}

void AMMOPlayerCharacter::ApplyDefaultHealth()
{
	if (HasAuthority() && Attributes)
	{
		// BaseHealth is the key: the RTS init derives MaxHealth from it (LevelUnit:
		// `MaxHealth = GetBaseHealth()`), so setting only Max/Health gets recomputed back to 0.
		Attributes->SetAttributeBaseHealth(DefaultMaxHealth);
		Attributes->SetAttributeMaxHealth(DefaultMaxHealth);
		Attributes->SetAttributeHealth(DefaultMaxHealth);

		// Mana: MaxMana is not derived from a base value in the RTS init (unlike health), so a plain
		// set holds. SetAttributeMana clamps to MaxMana, so set the max first.
		Attributes->SetAttributeMaxMana(DefaultMaxMana);
		Attributes->SetAttributeMana(DefaultMaxMana);
	}

	// Bounded: ~6 s of re-application covers the RTS init, then stop so we never fight legitimate
	// later damage. Ongoing damage past this window is handled by OnMMOHealthChanged (death/respawn).
	if (++HealthInitTicks >= 12)
	{
		GetWorldTimerManager().ClearTimer(HealthInitTimer);
	}
}

void AMMOPlayerCharacter::MMO_DebugApplyDamage(float Amount)
{
	if (!HasAuthority() || !AbilitySystemComponent || !Attributes)
	{
		return;
	}

	// Build an instant EffectDamage effect at runtime — identical routing to a mob's attack, so it
	// exercises PostGameplayEffectExecute (the real death path) rather than the SetHealth funnel.
	UGameplayEffect* GE = NewObject<UGameplayEffect>(GetTransientPackage(), FName(TEXT("MMODebugDamageGE")));
	GE->DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayModifierInfo Mod;
	Mod.Attribute = UAttributeSetBase::GetEffectDamageAttribute();
	Mod.ModifierOp = EGameplayModOp::Additive;
	Mod.ModifierMagnitude = FScalableFloat(-FMath::Abs(Amount)); // damage is a NEGATIVE EffectDamage
	GE->Modifiers.Add(Mod);

	AbilitySystemComponent->ApplyGameplayEffectToSelf(GE, 1.f, AbilitySystemComponent->MakeEffectContext());
	UE_LOG(LogMMO, Log, TEXT("%s MMO_DebugApplyDamage(%.0f) -> health now %.0f, dead=%d"),
		*GetName(), Amount, Attributes->GetHealth(), bIsDeadMMO ? 1 : 0);
}

void AMMOPlayerCharacter::RequestFirePrimary(const FVector& AimLocation)
{
	// Dead players do not shoot. The server re-checks the same flag in the RPC — this is only the
	// client-side early-out to avoid a wasted round trip.
	if (bIsDeadMMO)
	{
		return;
	}
	if (Mount) { ShowNotice(MMOTexts::NotMounted()); return; }
	Server_FirePrimary(AimLocation);
}

void AMMOPlayerCharacter::Server_FirePrimary_Implementation(FVector_NetQuantize AimLocation)
{
	if (bIsDeadMMO || Mount || ActiveCastSlot >= 0 || IsIncapacitated())
	{
		return;
	}
	TArray<AActor*> Aimed;
	UMMOGameplayAbility::GatherHostilesInRadius(this, this, AimLocation, 200.f, Aimed);
	if (bUseWeaponModuleShot && GetWeaponStyle() == EMMOWeaponStyle::Gun)
	{
		// Aimed fire has no target. Whoever stands where the shot is aimed counts as engaged.
		for (AActor* Hit : Aimed) { Progression->MarkEngaged(Cast<AUnitBase>(Hit)); }
		float ShotDamage = 0.f, ShotInterval = 0.f, ShotRange = 0.f;
		GetAttackStats(ShotDamage, ShotInterval, ShotRange);
		if (UMMOThreatComponent* Threat = Aimed.Num() ? UMMOThreatComponent::Find(Aimed[0]) : nullptr) { Threat->Add(this, ShotDamage); }
		FirePrimaryAt(AimLocation);
		return;
	}
	Aimed.Sort([&AimLocation](const AActor& A, const AActor& B)
	{
		return FVector::DistSquared(A.GetActorLocation(), AimLocation) < FVector::DistSquared(B.GetActorLocation(), AimLocation);
	});
	float Damage = 0.f, Interval = 0.f, Range = 0.f;
	GetAttackStats(Damage, Interval, Range);
	if (Aimed.Num() && !UMMOGameplayAbility::IsInRange(this, Aimed[0], Range)) { Client_Notice(NSLOCTEXT("MMO", "TooFar", "Target is too far away")); return; }
	if (Aimed.Num() && AutoAttackTimer >= Interval && BasicAttack(Cast<AUnitBase>(Aimed[0]))) { AutoAttackTimer = 0.f; }
}

EMMOWeaponStyle AMMOPlayerCharacter::GetWeaponStyle() const
{
	if (Inventory && Inventory->IsSlotEquipped(EMMOEquipSlot::Weapon))
	{
		return Inventory->GetItemDef(Inventory->GetEquippedId(EMMOEquipSlot::Weapon)).WeaponStyle;
	}
	return bUnarmedHoldsModuleWeapon && WeaponComp && WeaponComp->GetCurrentWeaponData().WeaponMesh ? EMMOWeaponStyle::Gun : EMMOWeaponStyle::Unarmed;
}

void AMMOPlayerCharacter::GetAttackStats(float& OutDamage, float& OutInterval, float& OutRange) const
{
	OutInterval = AutoAttackInterval;
	OutRange = AutoAttackRange;
	if (Inventory && Inventory->IsSlotEquipped(EMMOEquipSlot::Weapon))
	{
		const FMMOItemDef Item = Inventory->GetItemDef(Inventory->GetEquippedId(EMMOEquipSlot::Weapon));
		OutDamage = Item.WeaponDamage;
		OutInterval = FMath::Max(0.2f, Item.WeaponInterval);
		OutRange = Item.WeaponRange;
	}
	else if (GetWeaponStyle() == EMMOWeaponStyle::Gun)
	{
		const FWeaponData Gun = WeaponComp->GetCurrentWeaponData();
		OutDamage = Gun.BaseDamage * FMath::Max(1.f, Gun.DamageMultiplier);
	}
	else
	{
		OutDamage = 6.f;
		OutRange = 260.f;
	}
	if (Status) { OutInterval /= Status->GetHasteFactor(); }
}

bool AMMOPlayerCharacter::BasicAttack(AUnitBase* Target)
{
	float Damage = 0.f, Interval = 0.f, Range = 0.f;
	GetAttackStats(Damage, Interval, Range);
	if (!HasAuthority() || !UMMOGameplayAbility::IsHostile(this, Target) || !UMMOGameplayAbility::IsInRange(this, Target, Range)) { return false; }
	if (GetWeaponStyle() == EMMOWeaponStyle::Gun && !Inventory->IsSlotEquipped(EMMOEquipSlot::Weapon))
	{
		const int32 Index = WeaponComp->CurrentWeaponIndex;
		if (!WeaponComp->AvailableWeapons.IsValidIndex(Index) || WeaponComp->AvailableWeapons[Index].Ammo <= 0.f) { return false; } // Tick reloads
		WeaponComp->AvailableWeapons[Index].Ammo -= 1.f;
		WeaponComp->SyncAttributesFromWeapon(Index);
	}
	const float Flight = Range > 400.f ? float(FVector::Dist(GetActorLocation(), Target->GetActorLocation())) / 3200.f : 0.f;
	Progression->MarkEngaged(Target);
	Multicast_Ability(-1, EMMOAbilityEvent::Release, Target, Target->GetActorLocation(), Flight);
	UMMOGameplayAbility::ApplyDamageAfter(Target, Damage, this, BasicHitDelay + Flight);
	return true;
}

void AMMOPlayerCharacter::HideModuleWeapon()
{
	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	if (!WeaponComp || !GetMassEntityData(EM, Entity) || !EM || !Entity.IsSet() || !EM->IsEntityValid(Entity)) { return; }
	if (FMassWeaponFragment* Weapon = EM->GetFragmentDataPtr<FMassWeaponFragment>(Entity))
	{
		const FTransform Wanted = WeaponComp->GetCurrentWeaponData().Offset;
		const bool bShow = GetWeaponStyle() == EMMOWeaponStyle::Gun && !Inventory->IsSlotEquipped(EMMOEquipSlot::Weapon) && !bCrowdBody && !Inventory->IsWeaponSlung();
		Weapon->Offset.SetScale3D(bShow ? Wanted.GetScale3D() : FVector::ZeroVector);
	}
}

void AMMOPlayerCharacter::ShowNotice(const FText& Text) const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	if (AMMOHUD* Hud = PC ? Cast<AMMOHUD>(PC->GetHUD()) : nullptr) { Hud->ShowNotice(Text); }
}

void AMMOPlayerCharacter::Client_Notice_Implementation(const FText& Text)
{
	ShowNotice(Text);
}

const UMMOGameplayAbility* AMMOPlayerCharacter::GetAbilityInfo(int32 Slot) const
{
	return MMOAbilityBar.IsValidIndex(Slot) && MMOAbilityBar[Slot] ? Cast<UMMOGameplayAbility>(MMOAbilityBar[Slot]->GetDefaultObject()) : nullptr;
}

void AMMOPlayerCharacter::ShowAbility(TSubclassOf<UMMOGameplayAbility> Ability, AActor* Target, const FVector& Location, float FlightSeconds)
{
	const int32 Slot = MMOAbilityBar.IndexOfByPredicate([&Ability](const TSubclassOf<UGameplayAbilityBase>& Entry) { return Entry.Get() == Ability.Get(); });
	if (!HasAuthority() || Slot == INDEX_NONE) { return; }
	Multicast_Ability(int8(Slot), EMMOAbilityEvent::Release, Target, Location, FlightSeconds);
	HoldBackAutoAttack();
}

void AMMOPlayerCharacter::SetWeaponPutAway(bool bAway)
{
	if (Inventory) { Inventory->SetWeaponHidden(bAway); }
}

void AMMOPlayerCharacter::HoldBackAutoAttack(float Seconds)
{
	float Damage = 0.f, Interval = 0.f, Range = 0.f;
	GetAttackStats(Damage, Interval, Range);
	AutoAttackTimer = FMath::Min(AutoAttackTimer, Interval - Seconds);
}

void AMMOPlayerCharacter::ShowSpell(int32 Class, int32 Index, const TArray<AActor*>& Targets, const FVector& Location, const FMMOSpell& Spell)
{
	if (!HasAuthority()) { return; }
	FMMOSpellLook Look;
	Look.Radius = Spell.Radius;
	Look.Range = Spell.Range;
	Look.Angle = uint8(FMath::Clamp(Spell.Angle * 0.5f, 0.f, 180.f));
	Look.Shots = uint8(FMath::Clamp(Spell.MaxTargets, 1, 30));
	Look.Pulses = uint8(FMath::Clamp(Spell.Pulses, 1, 30));
	Multicast_Spell(uint8(Class), uint8(Index), EMMOAbilityEvent::Release, Targets, Location, 0.f, Look);
	HoldBackAutoAttack();
}

UAnimMontage* AMMOPlayerCharacter::NextMontage(const UMMOAbilityVisual& Visual, EMMOWeaponStyle Style)
{
	const double Time = GetWorld()->GetTimeSeconds();
	ComboStep = ComboOf == &Visual && Time - ComboTime < 3.0 ? ComboStep + 1 : 0;
	ComboOf = &Visual;
	ComboTime = Time;
	const int32 Which = ComboStep % (Visual.Combo.Num() + 1);
	return Which > 0 && Visual.Combo[Which - 1] ? Visual.Combo[Which - 1].Get() : UMMOAbilityVisual::Find(Visual.Montages, Style);
}

void AMMOPlayerCharacter::Multicast_Spell_Implementation(uint8 Class, uint8 Index, EMMOAbilityEvent Event, const TArray<AActor*>& Targets,
	FVector_NetQuantize Location, float Seconds, FMMOSpellLook Look)
{
	UMMOEffectSubsystem* Effects = GetNetMode() != NM_DedicatedServer ? GetWorld()->GetSubsystem<UMMOEffectSubsystem>() : nullptr;
	const UMMOClassData* Data = Classes ? Classes->GetClassData(Class) : nullptr;
	// Behind the last class come the abilities of the race.
	const FMMOSpell* Known = Data ? Data->GetBase(Index) : Classes ? Classes->GetSpell(Class, Index) : nullptr;
	if (!Effects || !Known) { return; }
	const FMMOSpell& Spell = *Known;
	const UMMOAbilityVisual* Visual = Spell.Visual;
	const EMMOWeaponStyle Style = GetWeaponStyle();
	UMMOAnimInstance* Anim = GetMesh() && !bCrowdBody ? Cast<UMMOAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr;
	if (Event == EMMOAbilityEvent::Cast)
	{
		Effects->PlayCast(Visual, this, Seconds);
		if (Anim && Visual) { Anim->PlayBodyMontage(UMMOAbilityVisual::Find(Visual->CastMontages, Style), true); }
		return;
	}
	Effects->StopCast(this);
	if (Anim) { Anim->StopLoop(); }
	if (Event == EMMOAbilityEvent::Stop || !Visual) { return; }

	const FVector At = GetActorLocation();
	auto Flight = [&](const FVector& To) { return Spell.FlightSpeed > 0.f ? float(FVector::Dist(At, To)) / Spell.FlightSpeed : 0.f; };
	int32 Shown = 0;
	if (Spell.Shape == EMMOSpellShape::AroundCaster || Spell.Shape == EMMOSpellShape::AroundTarget)
	{
		for (int32 Pulse = 0; Pulse < Look.Pulses; ++Pulse)
		{
			Effects->PlayRelease(Visual, this, nullptr, Location, Spell.HitDelay + Pulse * Spell.PulseSeconds, Flight(Location), Look.Radius, Pulse == 0, true);
		}
		Shown = Look.Pulses;
	}
	else
	{
		float Before = 0.f;
		FVector From = At;
		for (AActor* Target : Targets)
		{
			if (!Target) { continue; } // not known here
			const FVector To = Target->GetActorLocation();
			float Delay = Spell.HitDelay;
			if (Spell.Shape == EMMOSpellShape::Chain && Spell.FlightSpeed <= 0.f) { Delay += 0.12f * Shown; }
			if (Spell.Shape == EMMOSpellShape::Chain && Spell.FlightSpeed > 0.f)
			{
				Before += float(FVector::Dist(From, To)) / Spell.FlightSpeed;
				From = To;
			}
			Effects->PlayRelease(Visual, this, Target, To, Delay, Spell.Shape == EMMOSpellShape::Chain ? Before : Flight(To), Look.Radius, Shown == 0, Shown == 0);
			++Shown;
		}
		if (Spell.Shape == EMMOSpellShape::Cone && Spell.FlightSpeed > 0.f)
		{
			// A fan is complete, whether or not there is somebody for every missile.
			const float Yaw = float((FVector(Location) - At).Rotation().Yaw), Width = Look.Angle * 2.f;
			for (int32 i = Shown; i < Look.Shots; ++i)
			{
				const float Turn = Look.Shots > 1 ? Width * (float(i) / (Look.Shots - 1) - 0.5f) : 0.f;
				const FVector To = At + FRotator(0.f, Yaw + Turn, 0.f).Vector() * Look.Range;
				Effects->PlayRelease(Visual, this, nullptr, To, Spell.HitDelay, Flight(To), Look.Radius, i == 0, false);
			}
			Shown = Look.Shots;
		}
	}
	if (Shown == 0) { Effects->PlayRelease(Visual, this, nullptr, Location, Spell.HitDelay, Flight(Location), Look.Radius, true, true, Spell.FlightSpeed <= 0.f); }
	if (Anim) { Anim->PlayBodyMontage(NextMontage(*Visual, Style), false); }
}

void AMMOPlayerCharacter::Multicast_Ability_Implementation(int8 Slot, EMMOAbilityEvent Event, AActor* Target, FVector_NetQuantize Location, float Seconds)
{
	UMMOEffectSubsystem* Effects = GetNetMode() != NM_DedicatedServer ? GetWorld()->GetSubsystem<UMMOEffectSubsystem>() : nullptr;
	if (!Effects) { return; }
	const EMMOWeaponStyle Style = GetWeaponStyle();
	const UMMOGameplayAbility* Ability = GetAbilityInfo(Slot);
	const UMMOAbilityVisual* Visual = Ability ? Ability->Visual : nullptr;
	if (Slot < 0 && AnimSet)
	{
		const TObjectPtr<UMMOAbilityVisual>* Found = AnimSet->Attacks.Find(Style);
		Visual = Found ? Found->Get() : nullptr;
	}
	UMMOAnimInstance* Anim = GetMesh() && !bCrowdBody ? Cast<UMMOAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr;
	switch (Event)
	{
	case EMMOAbilityEvent::Cast:
		Effects->PlayCast(Visual, this, Seconds);
		if (Anim && Visual) { Anim->PlayBodyMontage(UMMOAbilityVisual::Find(Visual->CastMontages, Style), true); }
		break;
	case EMMOAbilityEvent::Release:
		Effects->StopCast(this);
		Effects->PlayRelease(Visual, this, Target, Location, Ability ? Ability->HitDelay : BasicHitDelay, Seconds, Ability ? Ability->GetEffectRadius() : 0.f,
			true, true, !Target && Seconds <= 0.f && Slot >= 0 && Ability && Ability->FlightSpeed <= 0.f);
		if (Anim)
		{
			Anim->StopLoop();
			if (Visual) { Anim->PlayBodyMontage(NextMontage(*Visual, Style), false); }
		}
		break;
	case EMMOAbilityEvent::Stop:
		Effects->StopCast(this);
		if (Anim) { Anim->StopLoop(); }
		break;
	}
}

void AMMOPlayerCharacter::FirePrimaryAt(const FVector& AimLocation)
{
	Multicast_Ability(-1, EMMOAbilityEvent::Release, nullptr, AimLocation, 0.f);
	// The ShootAbility reads its aim from FMassAITargetFragment::AbilityTargetLocation, which
	// AGASUnit::FireMouseHitAbility writes from the hit — but only when the hit is a valid BLOCKING
	// hit. Synthesize one at the aim point (the controller already traced the world for us).
	FHitResult AimHit;
	AimHit.bBlockingHit = true;
	AimHit.Location = AimLocation;
	AimHit.ImpactPoint = AimLocation;

	// AbilityOne resolves DefaultAbilities[0] (the ShootAbility) positionally; TryActivateAbilityByClass
	// inside then activates the class the constructor also granted via OffensiveAbilities.
	ActivateAbilityByInputID(EGASAbilityInputID::AbilityOne, DefaultAbilities, AimHit,
		Cast<APlayerController>(GetController()));
}

void AMMOPlayerCharacter::MMO_DebugFireAt(FVector AimLocation)
{
	// Server-side test entry (the RPC would no-op off-authority; call the impl path directly).
	if (HasAuthority())
	{
		Server_FirePrimary_Implementation(AimLocation);
	}
}

void AMMOPlayerCharacter::Server_SetTarget_Implementation(AActor* NewTarget)
{
	CurrentTarget = NewTarget;
	OnRep_CurrentTarget(); // fire the same hook locally on the server (listen host / standalone)
}

void AMMOPlayerCharacter::MMO_DebugSetTarget(AActor* NewTarget)
{
	if (HasAuthority())
	{
		Server_SetTarget_Implementation(NewTarget);
	}
}

void AMMOPlayerCharacter::OnRep_CurrentTarget()
{
	// Hook for the HUD / target frame. The HUD polls GetCurrentTarget each frame, so nothing is
	// required here yet; kept as the replication callback and a future "target changed" signal.
}

void AMMOPlayerCharacter::ActivateAbilitySlot(int32 Slot)
{
	if (bIsDeadMMO)
	{
		return;
	}
	if (Mount && Slot < UMMOSupplyComponent::FirstSlot) { ShowNotice(MMOTexts::NotMounted()); return; }
	if (IsIncapacitated()) { ShowNotice(MMOTexts::Incapacitated()); return; }
	const FRotator Aim = GetAim();
	Server_ActivateAbilitySlot(Slot, FRotator::CompressAxisToShort(Aim.Yaw), FRotator::CompressAxisToShort(Aim.Pitch));
}

FRotator AMMOPlayerCharacter::GetAim() const
{
	if (IsLocallyControlled() && GetController())
	{
		// The headset and the eyes look where they look. Only the camera behind the shoulder is tilted.
		const FRotator View = GetController()->GetControlRotation();
		const bool bShoulder = GetReplicatedViewMode() == EMMOViewMode::ThirdPerson;
		return FRotator(FMath::Clamp(FRotator::NormalizeAxis(View.Pitch) - (bShoulder ? NeutralViewPitch : 0.f), -85.0, 85.0), View.Yaw, 0.0);
	}
	if (HasAuthority() && GetWorld()->GetTimeSeconds() < PressedUntil) { return PressedAim; }
	const FRotator Head = ViewLook.Unpack();
	return FRotator(Head.Pitch, FRotator::NormalizeAxis(GetActorRotation().Yaw + Head.Yaw), 0.0);
}

FRotator AMMOPlayerCharacter::GetLook() const
{
	const FRotator Aim = GetAim();
	return FRotator(Aim.Pitch, FRotator::NormalizeAxis(Aim.Yaw - GetActorRotation().Yaw), 0.0);
}

void AMMOPlayerCharacter::UpdateLook()
{
	// Only when it has changed, and at most four times a second: 250 players look around all the time.
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LookSentAt < 0.25) { return; }
	const FMMOLook New = FMMOLook::Pack(GetLook());
	if (New == LookSent) { return; }
	LookSent = New;
	LookSentAt = Now;
	if (HasAuthority()) { ViewLook = New; } else { Server_SetLook(New); }
}

void AMMOPlayerCharacter::Server_SetLook_Implementation(FMMOLook NewLook)
{
	ViewLook = NewLook;
}

void AMMOPlayerCharacter::MMO_DebugActivateSlot(int32 Slot)
{
	if (HasAuthority())
	{
		const FRotator Aim = GetAim();
		Server_ActivateAbilitySlot_Implementation(Slot, FRotator::CompressAxisToShort(Aim.Yaw), FRotator::CompressAxisToShort(Aim.Pitch));
	}
}

void AMMOPlayerCharacter::Server_ActivateAbilitySlot_Implementation(int32 Slot, uint16 AimYaw, uint16 AimPitch)
{
	PressedAim = FRotator(FRotator::NormalizeAxis(FRotator::DecompressAxisFromShort(AimPitch)), FRotator::DecompressAxisFromShort(AimYaw), 0.0);
	PressedUntil = GetWorld()->GetTimeSeconds() + 0.15;
	// Goes with everything, even while casting or riding.
	if (Slot >= UMMOSupplyComponent::FirstSlot) { Supplies->UseSlot(Slot); return; }
	Supplies->StopMeal();
	Professions->StopWork();
	if (bIsDeadMMO || Mount || !AbilitySystemComponent || ActiveCastSlot >= 0 || IsIncapacitated())
	{
		return; // nobody fights from the saddle, or casts two things at once
	}
	if (Classes->GetCurrentIndex() != INDEX_NONE)
	{
		int32 Class, Spell;
		if (Classes->FindSlot(Slot, Class, Spell)) { ActivateSpell(Class, Spell); }
		return;
	}
	if (!MMOAbilityBar.IsValidIndex(Slot))
	{
		return;
	}
	const TSubclassOf<UGameplayAbilityBase> Ability = MMOAbilityBar[Slot];
	if (!Ability)
	{
		return;
	}

	const UMMOGameplayAbility* CDO = Cast<UMMOGameplayAbility>(Ability->GetDefaultObject());
	const bool bGCD = CDO ? CDO->bTriggersGCD : true;
	const float ManaCost = CDO ? FMath::Max(0.f, CDO->ManaCost) : 0.f;
	if (!IsReady(Slot, ManaCost, bGCD)) { return; }
	FText Why;
	if (CDO && !CDO->CanUse(*this, CurrentTarget, Why))
	{
		Client_Notice(Why);
		return;
	}

	auto Commit = [&]() { PayFor(Slot, ManaCost, CDO ? FMath::Max(0.f, CDO->CooldownSeconds) : 1.f, bGCD); };

	const float AbilityCastTime = CDO ? FMath::Max(0.f, CDO->CastTime) : 0.f;
	if (AbilityCastTime > 0.f)
	{
		// Begin a cast; the effect fires when it completes (Tick -> CompleteCast).
		Commit();
		ActiveCastSlot = Slot;
		ActiveCastClass = INDEX_NONE;
		Multicast_Ability(int8(Slot), EMMOAbilityEvent::Cast, CurrentTarget, GetActorLocation(), AbilityCastTime);
		CastStartTime = GetSyncedTimeSeconds();
		CastEndTime = CastStartTime + AbilityCastTime;
	}
	else
	{
		// Instant: the ability reads its target from GetCurrentTarget(), so no hit is needed.
		if (AbilitySystemComponent->TryActivateAbilityByClass(Ability))
		{
			Commit(); // the ability itself told everybody what to show
		}
	}
}

int32 AMMOPlayerCharacter::CooldownIndex(int32 Class, int32 Slot) const
{
	return Class < 0 ? Slot : MMOAbilityBar.Num() + Class * UMMOClassData::PerClass + Slot;
}

bool AMMOPlayerCharacter::IsReady(int32 Index, float ManaCost, bool bGCD)
{
	const float Now = GetSyncedTimeSeconds();
	if ((AbilityCooldownEnd.IsValidIndex(Index) && Now < AbilityCooldownEnd[Index]) || (bGCD && Now < GCDEnd)) { return false; }
	if (ManaCost > 0.f && Attributes && Attributes->GetMana() < ManaCost)
	{
		Client_Notice(NSLOCTEXT("MMO", "NoMana", "Not enough mana"));
		return false;
	}
	return true;
}

void AMMOPlayerCharacter::PayFor(int32 Index, float ManaCost, float Cooldown, bool bGCD)
{
	const float Now = GetSyncedTimeSeconds(), Haste = (Talents ? Talents->GetCooldownMultiplier() : 1.f) / (Status ? Status->GetHasteFactor() : 1.f);
	if (ManaCost > 0.f && Attributes) { Attributes->SetAttributeMana(Attributes->GetMana() - ManaCost); }
	if (AbilityCooldownEnd.Num() <= Index) { AbilityCooldownEnd.SetNumZeroed(Index + 1); }
	AbilityCooldownEnd[Index] = Now + Cooldown * Haste;
	if (bGCD) { GCDEnd = Now + GCDDuration * Haste; }
	ForceNetUpdate(); // cooldown, mana and cast bar belong to the key press
}

void AMMOPlayerCharacter::ActivateSpell(int32 Class, int32 Slot)
{
	const FMMOSpell* Spell = Classes->GetSpell(Class, Slot);
	const int32 Index = CooldownIndex(Class, Slot);
	if (!Spell) { return; }
	if (Spell->Orbs > 0)
	{
		const int32 Left = Orbs->Num(Class, Slot);
		if (!IsReady(Index, Left > 0 ? 0.f : Spell->ManaCost, Left == 0)) { return; }
		if (Left == 0)
		{
			PayFor(Index, Spell->ManaCost, Orbs->Interval, true);
			Orbs->Clear(); // those of another spell
			if (Spell->CastTime <= 0.f) { Orbs->Conjure(Class, Slot, *Spell); }
			else { BeginCast(Class, Slot, Spell->CastTime); }
			return;
		}
		AActor* Target = CurrentTarget && UMMOGameplayAbility::IsHostile(this, CurrentTarget) ? CurrentTarget.Get() : nullptr;
		if (Target && !UMMOGameplayAbility::IsInRange(this, Target, Spell->Range)) { Client_Notice(NSLOCTEXT("MMO", "TooFar", "Target is too far away")); } // they fly towards it
		PayFor(Index, 0.f, Left > 1 ? Orbs->Interval : Spell->Cooldown, false);
		Orbs->Fire(Class, Slot, Target);
		HoldBackAutoAttack();
		return;
	}
	if (!IsReady(Index, Spell->ManaCost, true)) { return; }
	FText Why;
	if (!MMOSpells::CanUse(*this, *Spell, CurrentTarget, Why)) { Client_Notice(Why); return; }
	const bool bAtEnemy = Spell->Shape == EMMOSpellShape::Enemy || Spell->Shape == EMMOSpellShape::Chain || Spell->Shape == EMMOSpellShape::AroundTarget;
	if (bAtEnemy && UMMOGameplayAbility::IsHostile(this, CurrentTarget) && !UMMOGameplayAbility::IsInRange(this, CurrentTarget, Spell->Range))
	{
		Client_Notice(NSLOCTEXT("MMO", "TooFar", "Target is too far away")); // goes off all the same, in that direction
	}
	PayFor(Index, Spell->ManaCost, Spell->Cooldown, true);
	if (Spell->CastTime <= 0.f)
	{
		MMOSpells::Release(*this, Class, Slot, FMMOSpell(*Spell), CurrentTarget);
		return;
	}
	BeginCast(Class, Slot, Spell->CastTime);
}

void AMMOPlayerCharacter::BeginCast(int32 Class, int32 Slot, float Seconds)
{
	ActiveCastSlot = Slot;
	ActiveCastClass = Class;
	CastTarget = CurrentTarget;
	CastStartTime = GetSyncedTimeSeconds();
	CastEndTime = CastStartTime + Seconds;
	Multicast_Spell(uint8(Class), uint8(Slot), EMMOAbilityEvent::Cast, {}, GetActorLocation(), Seconds, FMMOSpellLook());
}

void AMMOPlayerCharacter::BeginSupplyCast(int32 Slot, float Seconds)
{
	ActiveCastSlot = Slot;
	ActiveCastClass = INDEX_NONE;
	CastTarget = nullptr;
	CastStartTime = GetSyncedTimeSeconds();
	CastEndTime = CastStartTime + Seconds;
	HoldBackAutoAttack();
	ForceNetUpdate();
}

void AMMOPlayerCharacter::StopSupplyCast()
{
	if (HasAuthority() && ActiveCastSlot >= UMMOSupplyComponent::FirstSlot) { InterruptCast(); ForceNetUpdate(); }
}

FTransform AMMOPlayerCharacter::FindHome() const
{
	if (AGameModeBase* GM = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr)
	{
		if (const AActor* Start = GM->FindPlayerStart(GetController())) { return Start->GetActorTransform(); }
	}
	return FindRespawnTransform();
}

bool AMMOPlayerCharacter::GetCastView(FMMOCastView& Out) const
{
	if (Professions->IsWorking())
	{
		const float Part = Professions->GetProgress();
		Out = { Professions->GetWorkName(), nullptr, FLinearColor(0.75f, 0.42f, 0.1f), Part, Professions->GetSecondsLeft() };
		if (Professions->GetTimesLeft() > 1) { Out.Name = FText::FromString(FString::Printf(TEXT("%s  (%d)"), *Out.Name.ToString(), Professions->GetTimesLeft())); }
	}
	else if (Supplies->IsEating())
	{
		const FMMOItemDef Item = Inventory->GetItemDef(Supplies->GetMeal());
		Out = { Item.DisplayName, Item.Icon, FLinearColor(0.25f, 0.55f, 0.12f), Supplies->GetMealProgress(), Supplies->GetMealSecondsLeft() };
	}
	else if (ActiveCastSlot >= 0)
	{
		Out = { GetCastAbilityName(), nullptr, FLinearColor(0.95f, 0.55f, 0.08f), GetCastProgress(), FMath::Max(0.f, CastEndTime - GetSyncedTimeSeconds()) };
		FMMOSlotInfo Info;
		const FMMOSpell* Spell = ActiveCastClass >= 0 ? Classes->GetSpell(ActiveCastClass, ActiveCastSlot) : nullptr;
		if (Spell) { Out.Icon = Spell->Icon; Out.Color = Spell->Color; }
		else if (GetSlotInfo(ActiveCastSlot, Info)) { Out.Icon = Info.Icon; Out.Color = Info.Color; }
		// The name stands on it in white.
		const float Bright = Out.Color.GetLuminance();
		if (Bright > 0.45f) { Out.Color *= 0.45f / Bright; }
		Out.Color.A = 1.f;
	}
	else { return false; }
	return true;
}

void AMMOPlayerCharacter::CompleteCast()
{
	if (!HasAuthority() || ActiveCastSlot < 0)
	{
		return;
	}
	const int32 Slot = ActiveCastSlot;
	// Clear cast state FIRST so the ability isn't rejected by the "already casting" gate on activate.
	ActiveCastSlot = -1;
	CastStartTime = 0.f;
	CastEndTime = 0.f;
	if (Slot >= UMMOSupplyComponent::FirstSlot) { Supplies->FinishCast(); return; }

	if (ActiveCastClass >= 0)
	{
		const FMMOSpell* Spell = Classes->GetSpell(ActiveCastClass, Slot);
		FText Why;
		if (Spell && Spell->Orbs > 0) { Orbs->Conjure(ActiveCastClass, Slot, *Spell); }
		else if (Spell && MMOSpells::CanUse(*this, *Spell, CastTarget.Get(), Why))
		{
			MMOSpells::Release(*this, ActiveCastClass, Slot, FMMOSpell(*Spell), CastTarget.Get());
		}
		else
		{
			Multicast_Spell(uint8(ActiveCastClass), uint8(Slot), EMMOAbilityEvent::Stop, {}, GetActorLocation(), 0.f, FMMOSpellLook()); // the target is gone
			Client_Notice(Why);
		}
		return;
	}
	if (MMOAbilityBar.IsValidIndex(Slot) && MMOAbilityBar[Slot] && AbilitySystemComponent)
	{
		Multicast_Ability(int8(Slot), EMMOAbilityEvent::Stop, nullptr, GetActorLocation(), 0.f); // the target may be gone by now
		AbilitySystemComponent->TryActivateAbilityByClass(MMOAbilityBar[Slot]);
	}
}

void AMMOPlayerCharacter::InterruptCast()
{
	// Stopping looks the same for spells and for the ability bar.
	if (HasAuthority() && ActiveCastSlot >= 0) { Multicast_Ability(int8(ActiveCastSlot), EMMOAbilityEvent::Stop, nullptr, GetActorLocation(), 0.f); }
	ActiveCastSlot = -1;
	CastStartTime = 0.f;
	CastEndTime = 0.f;
}

float AMMOPlayerCharacter::GetGCDRemaining() const
{
	return FMath::Max(0.f, GCDEnd - GetSyncedTimeSeconds());
}

bool AMMOPlayerCharacter::IsCasting() const
{
	return ActiveCastSlot >= 0;
}

float AMMOPlayerCharacter::GetCastProgress() const
{
	if (ActiveCastSlot < 0 || CastEndTime <= CastStartTime)
	{
		return 0.f;
	}
	return FMath::Clamp((GetSyncedTimeSeconds() - CastStartTime) / (CastEndTime - CastStartTime), 0.f, 1.f);
}

int32 AMMOPlayerCharacter::GetAbilityCount(int32 Bar) const
{
	const UMMOClassData* Class = Classes ? Classes->GetCurrentClass() : nullptr;
	if (Bar == 2) { return Supplies->GetSlotCount(); }
	if (Bar > 0) { return Class ? Class->NumBuffs(Classes->GetMainBranch(Classes->GetCurrentIndex())) : 0; }
	return Class ? FMath::Min<int32>(UMMOClassData::MaxSpells, Class->Spells.Num() + (GetRace() ? GetRace()->Spells.Num() : 0)) : MMOAbilityBar.Num();
}

const FMMOSpell* AMMOPlayerCharacter::GetSpellInfo(int32 Slot) const
{
	if (!Classes) { return nullptr; }
	int32 Class, Spell;
	return Classes->FindSlot(Slot, Class, Spell) ? Classes->GetSpell(Class, Spell) : nullptr;
}

bool AMMOPlayerCharacter::GetSlotInfo(int32 Slot, FMMOSlotInfo& Out) const
{
	if (Slot >= UMMOSupplyComponent::FirstSlot) { return Supplies->GetSlotInfo(Slot, Out); }
	if (const FMMOSpell* Spell = GetSpellInfo(Slot))
	{
		Out = { Spell->DisplayName, Spell->Icon, Spell->Symbol, Spell->Color, Spell->ManaCost, Spell->Cooldown, Spell->CastTime };
		if (Spell->Orbs > 0 && Orbs)
		{
			int32 Class, Index;
			Classes->FindSlot(Slot, Class, Index);
			Out.Charges = Orbs->Num(Class, Index);
			if (Out.Charges > 0) { Out.ManaCost = Out.CastTime = 0.f; } // paid already
		}
		return true;
	}
	const UMMOGameplayAbility* Ability = Classes && Classes->GetCurrentClass() ? nullptr : GetAbilityInfo(Slot);
	if (!Ability) { return false; }
	Out = { Ability->DisplayName, Ability->Icon, Ability->Symbol, Ability->SymbolColor, Ability->ManaCost, Ability->CooldownSeconds, Ability->CastTime };
	return true;
}

FText AMMOPlayerCharacter::GetCastAbilityName() const
{
	if (ActiveCastSlot >= UMMOSupplyComponent::FirstSlot)
	{
		FMMOSlotInfo Info;
		return Supplies->GetSlotInfo(ActiveCastSlot, Info) ? Info.Name : FText::GetEmpty();
	}
	if (ActiveCastSlot >= 0 && ActiveCastClass >= 0)
	{
		const FMMOSpell* Spell = Classes->GetSpell(ActiveCastClass, ActiveCastSlot);
		return Spell ? Spell->DisplayName : FText::GetEmpty();
	}
	if (MMOAbilityBar.IsValidIndex(ActiveCastSlot) && MMOAbilityBar[ActiveCastSlot])
	{
		if (const UMMOGameplayAbility* CDO = Cast<UMMOGameplayAbility>(MMOAbilityBar[ActiveCastSlot]->GetDefaultObject()))
		{
			return CDO->DisplayName;
		}
	}
	return FText::GetEmpty();
}

float AMMOPlayerCharacter::GetSyncedTimeSeconds() const
{
	if (const AGameStateBase* GS = GetWorld() ? GetWorld()->GetGameState() : nullptr)
	{
		return GS->GetServerWorldTimeSeconds();
	}
	return GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
}

FText AMMOPlayerCharacter::GetAbilityDisplayName(int32 Slot) const
{
	FMMOSlotInfo Info;
	return GetSlotInfo(Slot, Info) ? Info.Name : FText::GetEmpty();
}

float AMMOPlayerCharacter::GetAbilityCooldownRemaining(int32 Slot) const
{
	if (Slot >= UMMOSupplyComponent::FirstSlot) { return Supplies->GetCooldownRemaining(Slot); }
	const int32 Class = Classes ? Classes->GetCurrentIndex() : INDEX_NONE;
	int32 SpellClass = Class, Spell = Slot;
	if (Class != INDEX_NONE && !Classes->FindSlot(Slot, SpellClass, Spell)) { return 0.f; }
	const int32 Index = CooldownIndex(SpellClass, Spell);
	return AbilityCooldownEnd.IsValidIndex(Index) ? FMath::Max(0.f, AbilityCooldownEnd[Index] - GetSyncedTimeSeconds()) : 0.f;
}

float AMMOPlayerCharacter::GetAbilityCooldownDuration(int32 Slot) const
{
	FMMOSlotInfo Info;
	return GetSlotInfo(Slot, Info) ? FMath::Max(0.f, Info.Cooldown) : 0.f;
}

// ---- Statuses ----------------------------------------------------------------------------------

bool AMMOPlayerCharacter::IsIncapacitated() const
{
	return Status && Status->IsIncapacitated();
}

bool AMMOPlayerCharacter::IsRooted() const
{
	return IsClimbing() || (Status && Status->GetSpeedFactor() <= 0.f);
}

void AMMOPlayerCharacter::OnStatusChanged()
{
	RefreshMoveParams();
	if (IsIncapacitated())
	{
		if (HasAuthority()) { InterruptCast(); }
		if (UMMOAnimInstance* Anim = GetMesh() ? Cast<UMMOAnimInstance>(GetMesh()->GetAnimInstance()) : nullptr) { Anim->Montage_Stop(0.15f); }
	}
}

void AMMOPlayerCharacter::DashTo(const FVector& Location)
{
	if (!Location.Equals(GetActorLocation(), 1.0)) { TeleportServer(Location); }
}

void AMMOPlayerCharacter::HandleMMODeath()
{
	if (!HasAuthority() || bIsDeadMMO)
	{
		return;
	}

	bIsDeadMMO = true; // freezes input (ApplyPlayerInput) + the locomotion processor (IsMMODead)
	InterruptCast();   // a death cancels any in-progress cast
	DismountToAct();

	// RTSUnitTemplate has already reacted to Health<=0 this same frame: PostGameplayEffectExecute
	// called SwitchEntityTagByState(Dead) + DeadEffectsAndEvents(), so the Mass entity now carries
	// FMassStateDeadTag and DeathStateProcessor is counting down to despawn (~DespawnTime). We undo
	// that BEFORE the despawn lands, resurrecting the SAME entity — no fresh spawn, so none of the
	// ~3 s Mass re-creation delay. Every call below is RTSUnitTemplate's own public API; nothing in
	// the plugin is modified.

	// 1) Mass state: return to Idle, then EXPLICITLY drop FMassStateDeadTag. SwitchEntityTagByState
	//    swaps in the Idle tag but does NOT remove Dead — that line is commented out in the plugin
	//    (MassUnitBase.cpp:477) — so without this the entity keeps the Dead tag and DeathStateProcessor
	//    still despawns it ~DespawnTime later even though it looks alive. Verified 2026-07-18.
	SwitchEntityTagByState(UnitData::Idle, UnitData::Idle);
	DropDeadTag(true);

	// 2) Actor state machine + the flag that gates DeadEffectsAndEvents, so a LATER death fires the
	//    full death effects again instead of being swallowed as already-executed.
	SetUnitState(UnitData::Idle);
	DeadEffectsExecuted = false;

	// 3) Undo what DeadEffectsAndEvents/SetHealth disabled on death.
	SetActorEnableCollision(true);
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	}
	CanBeSelected = true;
	SetActorHiddenInGame(false);
	SetBodyHiddenForDeath(false);

	// 4) Full health (Base drives the RTS-derived MaxHealth; set all three like the startup init).
	Attributes->SetAttributeBaseHealth(DefaultMaxHealth);
	Attributes->SetAttributeMaxHealth(DefaultMaxHealth);
	Attributes->SetAttributeHealth(DefaultMaxHealth);
	UpdateEntityHealth(DefaultMaxHealth, Attributes->GetShield());

	// 5) Lie there. FinishRespawn moves the pawn to a PlayerStart.
	ResetTarget();
	const float Delay = Instance ? Instance->OnMemberDied(*this) : RespawnDelay;
	UE_LOG(LogMMO, Log, TEXT("%s died, back in %.1fs."), *GetName(), Delay);

	// End the recovery window (unfreezes input). Health is held full until then by Tick.
	if (Delay >= 0.f)
	{
		GetWorldTimerManager().SetTimer(RespawnTimer, this, &AMMOPlayerCharacter::FinishRespawn, FMath::Max(0.1f, Delay), false);
	}
}

void AMMOPlayerCharacter::DropDeadTag(bool bExpected)
{
	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	if (!GetMassEntityData(EM, Entity) || !EM || !Entity.IsSet() || !EM->IsEntityValid(Entity)) { return; }
	const bool bHas = DoesEntityHaveTag(*EM, Entity, FMassStateDeadTag::StaticStruct());
	if (bHas && !bExpected) { UE_LOG(LogMMO, Log, TEXT("%s is alive, but its entity was dead."), *GetName()); }
	if (bHas || bExpected) { EM->Defer().RemoveTag<FMassStateDeadTag>(Entity); }
}

void AMMOPlayerCharacter::SetInstance(AMMOInstance* NewInstance, int32 Team, const FTransform& Return)
{
	Instance = NewInstance;
	InstanceTeam = uint8(Team);
	ReturnTransform = Return;
	ForceNetUpdate();
}

void AMMOPlayerCharacter::FinishRespawn()
{
	ReviveAt(FindRespawnTransform());
}

void AMMOPlayerCharacter::ReviveAt(const FTransform& SpawnXf)
{
	if (!HasAuthority())
	{
		return;
	}
	GetWorldTimerManager().ClearTimer(RespawnTimer);
	ServerCommandQueue.Reset();
	PredictionBuffer.Reset();
	UnackedCommands.Reset();

	const FVector SpawnLoc = SpawnXf.GetLocation();
	ForcePredictionTo(SpawnLoc, 0.f, true);
	SetActorRotation(SpawnXf.Rotator(), ETeleportType::TeleportPhysics);
	PublishServerMove(SpawnLoc, 0.f, true, LastProcessedSeq);
	ResetTarget(); // whoever still stands over the body lets go
	bIsDeadMMO = false;
	ForceNetUpdate();
	UE_LOG(LogMMO, Log, TEXT("%s recovery complete — controllable again."), *GetName());
}

FTransform AMMOPlayerCharacter::FindRespawnTransform() const
{
	if (Instance) { return Instance->GetEntry(*this); }
	if (const AMMORespawnPoint* Bed = AMMORespawnPoint::Choose(*this)) { return Bed->GetStand(); }
	// Prefer the game mode's chooser (honours PlayerStartTag / disabled starts), then any placed
	// APlayerStart, and finally hold position rather than teleporting to origin.
	if (AGameModeBase* GM = GetWorld() ? GetWorld()->GetAuthGameMode() : nullptr)
	{
		if (AActor* Start = GM->FindPlayerStart(GetController()))
		{
			return Start->GetActorTransform();
		}
	}

	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
	{
		return It->GetActorTransform();
	}

	return GetActorTransform();
}

void AMMOPlayerCharacter::SetBodyHiddenForDeath(bool bHide)
{
	if (USkeletalMeshComponent* MeshComp = GetMesh())
	{
		MeshComp->SetHiddenInGame(bHide, true);
		MeshComp->SetVisibility(!bHide, true);
	}
}

void AMMOPlayerCharacter::OnRep_IsDeadMMO()
{
	// The pawn is revived in place and stays visible through recovery — the flag only freezes the
	// owning client's input (ApplyPlayerInput reads it). Kept as a hook for a future death cam / UI.
}

void AMMOPlayerCharacter::SetInputButton(EMMOInputButton Button, bool bPressed)
{
	if (bPressed)
	{
		PendingButtons |= static_cast<uint8>(Button);
	}
	else
	{
		PendingButtons &= ~static_cast<uint8>(Button);
	}
}

void AMMOPlayerCharacter::ApplyPlayerInput(const FVector2f& InputVector, float ViewYaw)
{
	// Dead players do not steer. Dropping the input here (rather than only server-side) means the
	// owning client stops generating prediction commands, so the frozen body never predicts through
	// the death window and there is nothing to reconcile on respawn.
	if (bIsDeadMMO)
	{
		return;
	}

	FMassEntityManager* EntityManager = nullptr;
	FMassEntityHandle Entity;
	if (!GetMassEntityData(EntityManager, Entity) || !EntityManager || !Entity.IsSet())
	{
		// Normal for the first seconds after spawn: entity creation is deferred by
		// net.RTS.UnitSignaling.CreationStartDelay (3 s by default). Silent on purpose —
		// logging here would spam every frame until the entity lands.
		return;
	}

	if (!EntityManager->IsEntityValid(Entity))
	{
		return;
	}

	FMMOPlayerInputFragment* Input = EntityManager->GetFragmentDataPtr<FMMOPlayerInputFragment>(Entity);
	if (!Input)
	{
		return;
	}

	Input->InputVector = InputVector;
	Input->ViewYaw = ViewYaw;
	Input->Buttons = PendingButtons;
	// Seq advances once per frame; the processor stamps how many fixed steps that frame ran.
	Input->InputSeq = ++InputSeqCounter;
	// RoomscaleDelta stays zero until the VR rig writes it (M6).
}

bool AMMOPlayerCharacter::IsPredictingPawn() const
{
	// Gate on net ROLE, not IsLocallyControlled().
	//
	// IsLocallyControlled() depends on the controller being currently set, which can flicker for a
	// frame during possession/relevancy churn on the client. When it did, this pawn briefly fell
	// into the "other player" interpolation path and got yanked toward a stale InterpTargetLocation
	// (~origin), corrupting the prediction buffer and causing a rare huge reconcile snap (traced
	// 2026-07-17: server always smooth, client predX collapsed to ~77). GetLocalRole() is stable
	// across that flicker: the owned client pawn stays ROLE_AutonomousProxy.
	const ENetRole R = GetLocalRole();
	return R == ROLE_AutonomousProxy || (R == ROLE_Authority && IsLocallyControlled());
}

void AMMOPlayerCharacter::Server_SendCommands_Implementation(const TArray<FMMOInputCmd>& Cmds)
{
	EnqueueCommands(Cmds);
}

void AMMOPlayerCharacter::EnqueueCommands(TConstArrayView<FMMOInputCmd> Cmds)
{
	// Enqueue anything not yet processed and not already queued. Dedup is by LastProcessedSeq (not
	// a highest-ever mark) so a RESENT command that filled a gap — one that arrived out of order
	// after a loss — is still accepted. The old highest-ever dedup permanently dropped such gap
	// fillers, leaving the server ~7-8 commands behind forever (traced 2026-07-17: constant ~50 uu
	// error, half effective speed).
	auto SeqGreater = [](uint16 A, uint16 B) { return static_cast<int16>(A - B) > 0; };
	for (const FMMOInputCmd& Cmd : Cmds)
	{
		if (!SeqGreater(Cmd.Seq, LastProcessedSeq))
		{
			continue; // already processed
		}
		const bool bAlreadyQueued = ServerCommandQueue.ContainsByPredicate(
			[&](const FMMOInputCmd& Q) { return Q.Seq == Cmd.Seq; });
		if (!bAlreadyQueued)
		{
			ServerCommandQueue.Add(Cmd);
		}
	}
}

bool AMMOPlayerCharacter::DequeueServerCommand(FMMOInputCmd& Out)
{
	// STRICTLY in order: only the next contiguous command (LastProcessedSeq + 1). If it is not
	// present yet (a gap from a lost/late packet), stall — return false and wait for the client's
	// overlapping resend to deliver it. Never skip ahead; skipping is what permanently desynced
	// the server. Dense command seqs (one per real command) make "+1" the correct next.
	const uint16 Want = LastProcessedSeq + 1;
	int32 Idx = ServerCommandQueue.IndexOfByPredicate(
		[&](const FMMOInputCmd& Q) { return Q.Seq == Want; });

	if (Idx == INDEX_NONE)
	{
		// The next-in-order command is not here yet. Normally we stall (wait for the client's
		// resend of the oldest unacked). But if a large backlog has piled up behind the gap, the
		// missing command is genuinely lost, not just late — skip to the smallest queued seq so
		// the pawn does not freeze forever. This bounds the stall; the resulting small position
		// jump is corrected by reconciliation.
		auto SeqGreater = [](uint16 A, uint16 B) { return static_cast<int16>(A - B) > 0; };
		if (ServerCommandQueue.Num() < 10)
		{
			return false; // small backlog — the gap filler is plausibly still in flight, wait
		}
		int32 SmallestIdx = 0;
		for (int32 i = 1; i < ServerCommandQueue.Num(); ++i)
		{
			if (SeqGreater(ServerCommandQueue[SmallestIdx].Seq, ServerCommandQueue[i].Seq))
			{
				SmallestIdx = i;
			}
		}
		Idx = SmallestIdx;
	}

	Out = ServerCommandQueue[Idx];
	ServerCommandQueue.RemoveAt(Idx, 1, EAllowShrinking::No);
	LastProcessedSeq = Out.Seq;

	// The client says how many steps a command lasts. Hold it to real time: ten percent of slack for clock
	// drift, two seconds of reserve for hitches and packet bursts. What is over is not simulated, and the next
	// acknowledgement pulls the client back.
	const float StepsPerSecond = 1.f / FMath::Max(0.001f, UMMOModuleSettings::Get()->FixedStepSeconds);
	const double Now = GetWorld()->GetTimeSeconds();
	StepBudget = StepBudgetTime == 0.0 ? 2.f * StepsPerSecond
		: FMath::Min(2.f * StepsPerSecond, StepBudget + float(Now - StepBudgetTime) * StepsPerSecond * 1.1f);
	StepBudgetTime = Now;
	const int32 Allowed = FMath::Min<int32>(FMath::Max<int32>(1, Out.StepCount), FMath::FloorToInt(StepBudget));
	StepBudget -= Allowed;
	Out.StepCount = static_cast<uint8>(Allowed);
	return true;
}

void AMMOPlayerCharacter::RecordPredictedCommand(const FMMOInputCmd& Cmd, const FVector& LocationAfter)
{
	FMMOPredictedCommand& Rec = PredictionBuffer.AddDefaulted_GetRef();
	Rec.Cmd = Cmd;
	Rec.LocationAfter = LocationAfter;

	UnackedCommands.Add(Cmd);

	// PredictionBuffer may drop its oldest freely — the reconcile handles a missing acked entry
	// by accepting the server position.
	const int32 MaxBuffer = FMath::Max(16, UMMOModuleSettings::Get()->InputRingBufferSize);
	if (PredictionBuffer.Num() > MaxBuffer)
	{
		PredictionBuffer.RemoveAt(0, PredictionBuffer.Num() - MaxBuffer, EAllowShrinking::No);
	}

	// UnackedCommands must NOT drop its oldest: that command is exactly what a stalled server is
	// waiting for, so dropping it strands the server forever (traced 2026-07-17: lastProc=63,
	// queue front=68 — commands 64-67 were cap-dropped and never resent). Keep them until acked.
	// Only a very large safety cap drops, to survive a truly dead server without unbounded growth.
	const int32 SafetyCap = 512;
	if (UnackedCommands.Num() > SafetyCap)
	{
		UnackedCommands.RemoveAt(0, UnackedCommands.Num() - SafetyCap, EAllowShrinking::No);
	}
}

void AMMOPlayerCharacter::PublishServerMove(const FVector& Location, float VelocityZ, bool bGrounded, uint16 InAckSeq)
{
	if (!HasAuthority())
	{
		return;
	}

	const bool bJumped = FVector::DistSquared(MMOServerMove.Location, Location) > FMath::Square(200.f);

	// Diagnostic (2026-07-17): catch a suspicious jump in the AUTHORITATIVE position. If the
	// server itself publishes a big discontinuity, the client's rare teleport is server-side
	// (a bad server value); if the server is always smooth, the corruption is client-side.
	if (MMOReconcileCVars::Debug)
	{
		const float Jump = FVector::Dist(MMOServerMove.Location, Location);
		if (Jump > 200.f)
		{
			UE_LOG(LogMMOPrediction, Warning,
				TEXT("%s SERVER publish JUMP %.0f: prev=%.0f new=%.0f ackSeq=%u"),
				*GetName(), Jump, MMOServerMove.Location.X, Location.X, InAckSeq);
		}
	}

	MMOServerMove.Location = Location;
	MMOServerMove.VelocityZ = VelocityZ;
	MMOServerMove.bGrounded = bGrounded ? 1 : 0;
	MMOServerMove.LastProcessedSeq = InAckSeq;

	const double Now = GetWorld()->GetTimeSeconds();
	if (!IsLocallyControlled() && GetNetConnection() && (bJumped || Now - LastAckTime >= 1.0 / 15.0))
	{
		LastAckTime = Now;
		Client_MoveAck(MMOServerMove);
	}
}

void AMMOPlayerCharacter::Client_MoveAck_Implementation(FMMOMoveState State)
{
	if (IsPredictingPawn() && static_cast<int16>(State.LastProcessedSeq - MMOServerMove.LastProcessedSeq) >= 0) // else late
	{
		MMOServerMove = State;
		ReconcileWithServer();
	}
}

void AMMOPlayerCharacter::UpdateInterpolation(float DeltaSeconds)
{
	const double Now = GetWorld()->GetTimeSeconds();

	URTSWorldCacheSubsystem* Cache = GetWorld()->GetSubsystem<URTSWorldCacheSubsystem>();
	const AUnitClientBubbleInfo* Bubble = Cache ? Cache->GetBubble(false) : nullptr;
	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	if (Bubble && GetMassEntityData(EM, Entity) && EM && EM->IsEntityValid(Entity))
	{
		const FMassNetworkIDFragment* Id = EM->GetFragmentDataPtr<FMassNetworkIDFragment>(Entity);
		const int32 Index = Id ? Bubble->Agents.FindIndexByNetID(Id->NetID) : INDEX_NONE;
		if (Index != INDEX_NONE)
		{
			const FUnitReplicationItem& Item = Bubble->Agents.Items[Index];
			const FVector Location(Item.Location);
			const float Yaw = FRotator::DecompressAxisFromShort(static_cast<uint16>(Item.PackedBits & 0xFFFF));
			if (Snapshots.IsEmpty() || FVector::DistSquared(Snapshots.Last().Location, Location) > FMath::Square(1500.f))
			{
				Snapshots.Reset(); // first sight, or a respawn: appear there
				Snapshots.Add({ Now, Location, Yaw });
			}
			else if (!Snapshots.Last().Location.Equals(Location, 0.5f) || FMath::Abs(FRotator::NormalizeAxis(Snapshots.Last().Yaw - Yaw)) > 1.f)
			{
				const double Gap = Now - Snapshots.Last().Time;
				if (Gap < 0.6) { SnapshotInterval = FMath::Lerp(SnapshotInterval, FMath::Max(0.05f, float(Gap)), 0.2f); }
				else
				{
					// It stood still until just now. Without this the first step would be spread over the whole pause.
					FMoveSnapshot Hold = Snapshots.Last();
					Hold.Time = Now - SnapshotInterval;
					Snapshots.Add(Hold);
				}
				Snapshots.Add({ Now, Location, Yaw });
			}
		}
	}
	if (Snapshots.IsEmpty())
	{
		return;
	}

	const double ShowTime = Now - FMath::Clamp(1.5f * SnapshotInterval, 0.1f, 0.6f);
	while (Snapshots.Num() > 1 && Snapshots[1].Time <= ShowTime) { Snapshots.RemoveAt(0, 1, EAllowShrinking::No); }

	FVector Location = Snapshots[0].Location;
	float Yaw = Snapshots[0].Yaw;
	if (Snapshots.Num() > 1 && ShowTime > Snapshots[0].Time)
	{
		const float Alpha = (ShowTime - Snapshots[0].Time) / FMath::Max(1e-4, Snapshots[1].Time - Snapshots[0].Time);
		Location = FMath::Lerp(Snapshots[0].Location, Snapshots[1].Location, Alpha);
		Yaw += Alpha * FRotator::NormalizeAxis(Snapshots[1].Yaw - Yaw);
	}

	const FVector Velocity = (Location - GetActorLocation()) / FMath::Max(DeltaSeconds, 1e-4f);
	SetActorLocationAndRotation(Location, FRotator(0.f, Yaw, 0.f), false, nullptr, ETeleportType::None);
	if (UCharacterMovementComponent* CMC = GetCharacterMovement())
	{
		// The locomotion processor does not run for this pawn; the AnimBP reads its walk speed from here.
		CMC->Velocity = Velocity.SizeSquared() > FMath::Square(5000.f) ? FVector::ZeroVector : FMath::Lerp(CMC->Velocity, Velocity, 0.3f);
	}
}

void AMMOPlayerCharacter::ForcePredictionTo(const FVector& Loc, float VelocityZ, bool bGrounded)
{
	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	if (!GetMassEntityData(EM, Entity) || !EM || !Entity.IsSet() || !EM->IsEntityValid(Entity))
	{
		return;
	}

	if (FTransformFragment* Xf = EM->GetFragmentDataPtr<FTransformFragment>(Entity))
	{
		Xf->GetMutableTransform().SetLocation(Loc);
	}
	if (FMMOLocomotionFragment* Loco = EM->GetFragmentDataPtr<FMMOLocomotionFragment>(Entity))
	{
		Loco->VelocityZ = VelocityZ;
		Loco->bGrounded = bGrounded;
	}
	// The character-held prediction is the processor's source of truth for the owned pawn, so a
	// reconciliation correction must update it too — otherwise the processor would immediately
	// overwrite the correction with the stale stored value next frame.
	SetClientPredictedLocation(Loc);
	SetActorLocation(Loc, false, nullptr, ETeleportType::None);
}

void AMMOPlayerCharacter::ReconcileWithServer()
{
	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	if (!GetMassEntityData(EM, Entity) || !EM || !Entity.IsSet() || !EM->IsEntityValid(Entity))
	{
		return;
	}

	// Retire acked commands, then compare the predicted position AT the acked command against the
	// server's authoritative result for that same command. Because each command carries its exact
	// StepCount and the server replays it 1:1, "position after command N" is the same simulated
	// moment on both sides — no per-frame step-count ambiguity (the M2 determinism break for nets).
	//
	// Wrap-aware compare: seq is uint16, rolls over after ~18 min at 60/s. `(int16)(a-b)` gives the
	// signed shortest distance, correct across the wrap. Want the LAST index with seq <= ack.
	const uint16 Ack = MMOServerMove.LastProcessedSeq;
	auto SeqLessEqual = [](uint16 A, uint16 B) { return static_cast<int16>(A - B) <= 0; };

	// Stop resending anything the server has already processed.
	while (UnackedCommands.Num() > 0 && SeqLessEqual(UnackedCommands[0].Seq, Ack))
	{
		UnackedCommands.RemoveAt(0, 1, EAllowShrinking::No);
	}

	int32 AckIdx = INDEX_NONE;
	for (int32 i = 0; i < PredictionBuffer.Num(); ++i)
	{
		if (SeqLessEqual(PredictionBuffer[i].Cmd.Seq, Ack))
		{
			AckIdx = i;
		}
	}

	// If the acked command is no longer buffered we cannot verify it: start again from the server's position with
	// everything it has not seen yet. Otherwise compare predicted-at-ack vs the server's result for it.
	const bool bRebuild = AckIdx == INDEX_NONE && !PredictionBuffer.IsEmpty() && !IsPassenger();
	if (bRebuild)
	{
		PredictionBuffer.Reset();
		for (const FMMOInputCmd& Cmd : UnackedCommands) { PredictionBuffer.AddDefaulted_GetRef().Cmd = Cmd; }
	}
	// An empty buffer means everything is acknowledged: a client that stands still has to be where the server
	// says, else a teleport (respawn) would go unnoticed until the next key press.
	const FVector PredictedAtAck = (AckIdx != INDEX_NONE)
		? PredictionBuffer[AckIdx].LocationAfter
		: (!bRebuild && PredictionBuffer.IsEmpty() && !IsPassenger()) ? (bHasClientPrediction ? ClientPredictedLocation : GetActorLocation()) : MMOServerMove.Location;

	const float Error = FVector::Dist(PredictedAtAck, MMOServerMove.Location);

	if (MMOReconcileCVars::Debug)
	{
		const uint16 Oldest = PredictionBuffer.Num() ? PredictionBuffer[0].Cmd.Seq : 0;
		const uint16 Newest = PredictionBuffer.Num() ? PredictionBuffer.Last().Cmd.Seq : 0;
		// ackSeq = the seq of the buffer entry we're comparing. If it != Ack, PredictedAtAck is for
		// the WRONG command (indexing), which would explain a constant offset; if it == Ack and the
		// positions still differ, it's a genuine determinism break for the same command.
		const uint16 AckedEntrySeq = (AckIdx != INDEX_NONE) ? PredictionBuffer[AckIdx].Cmd.Seq : 0;
		const uint8 AckedEntrySteps = (AckIdx != INDEX_NONE) ? PredictionBuffer[AckIdx].Cmd.StepCount : 0;
		UE_LOG(LogMMOPrediction, Warning,
			TEXT("%s recon: preCount=%d ack=%u ackedSeq=%u steps=%u err=%.1f serverX=%.0f predX=%.0f actorX=%.0f"),
			*GetName(), PredictionBuffer.Num(), Ack, AckedEntrySeq, AckedEntrySteps, Error,
			MMOServerMove.Location.X, PredictedAtAck.X, GetActorLocation().X);
	}

	if (!bRebuild && Error < MMOReconcileCVars::SoftThreshold)
	{
		// Prediction matched (determinism → the common case). Retire acked commands only.
		if (AckIdx != INDEX_NONE)
		{
			PredictionBuffer.RemoveAt(0, AckIdx + 1, EAllowShrinking::No);
		}
		return;
	}

	// Server disagreed. Re-anchor to its position, then replay the unacked commands (each its own
	// StepCount) to rebuild the predicted lead. Deterministic replay → exact, so this only fires
	// on genuine divergence (packet loss, tampering), not on the normal latency lead.
	FMMOLocomotionParamsFragment Params;
	if (const FMMOLocomotionParamsFragment* P = EM->GetFragmentDataPtr<FMMOLocomotionParamsFragment>(Entity))
	{
		Params = *P;
	}

	FMMOLocomotionFragment Loco;
	if (const FMMOLocomotionFragment* L = EM->GetFragmentDataPtr<FMMOLocomotionFragment>(Entity))
	{
		Loco = *L;
	}
	Loco.VelocityZ = MMOServerMove.VelocityZ;
	Loco.bGrounded = MMOServerMove.bGrounded != 0;

	FVector Location = MMOServerMove.Location;
	const float StepSeconds = FMath::Max(0.001f, UMMOModuleSettings::Get()->FixedStepSeconds);
	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());

	const int32 ReplayStart = (AckIdx != INDEX_NONE) ? AckIdx + 1 : 0;
	for (int32 i = ReplayStart; i < PredictionBuffer.Num(); ++i)
	{
		FMMOPlayerInputFragment StepInput;
		StepInput.InputVector = PredictionBuffer[i].Cmd.GetInputVector();
		StepInput.ViewYaw = PredictionBuffer[i].Cmd.ViewYaw;
		StepInput.Buttons = PredictionBuffer[i].Cmd.Buttons;

		const int32 K = FMath::Max<int32>(1, PredictionBuffer[i].Cmd.StepCount);
		for (int32 s = 0; s < K; ++s)
		{
			UMMOPlayerLocomotionProcessor::SimulateStep(StepInput, Loco, Params, Location, StepSeconds, NavSys, GetWorld());
		}
		PredictionBuffer[i].LocationAfter = Location;
	}

	const bool bHard = Error >= MMOReconcileCVars::HardThreshold;
	const int32 ReplayedCount = FMath::Max(0, PredictionBuffer.Num() - ReplayStart);
	ForcePredictionTo(Location, Loco.VelocityZ, Loco.bGrounded);

	// An absurd error means the local buffer desynced from the server (a stale replicated value
	// re-anchored us to a bad spot, and we then recorded commands from there — a feedback loop
	// that would take several frames to bleed off). Clear the buffer so the next frame re-predicts
	// cleanly from the accepted server position instead. Observed once per multi-second run under
	// 150 ms lag (2026-07-17); this stops it self-perpetuating.
	if (Error >= MMOReconcileCVars::HardThreshold * 8.f)
	{
		PredictionBuffer.Reset();
		UnackedCommands.Reset();
	}
	else if (AckIdx != INDEX_NONE)
	{
		PredictionBuffer.RemoveAt(0, AckIdx + 1, EAllowShrinking::No);
	}

	if (MMOReconcileCVars::Debug)
	{
		UE_LOG(LogMMOPrediction, Warning,
			TEXT("%s reconcile ack=%u err=%.1f %s replayed=%d"),
			*GetName(), Ack, Error, bHard ? TEXT("SNAP") : TEXT("damp"), ReplayedCount);
	}
}

void AMMOPlayerCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// Both go to everyone, not just the owner: the point is that OTHER clients render this
	// player correctly. The owner already knows its own pose.
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, VRPose, COND_SkipOwner);
	DOREPLIFETIME(AMMOPlayerCharacter, ReplicatedViewMode);
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, ViewLook, COND_SkipOwner);

	// To everyone: drives the death presentation (hide corpse) and the owning client's input freeze.
	DOREPLIFETIME(AMMOPlayerCharacter, bIsDeadMMO);
	DOREPLIFETIME(AMMOPlayerCharacter, Race);
	DOREPLIFETIME(AMMOPlayerCharacter, Appearance);
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, TargetThreat, COND_OwnerOnly);
	DOREPLIFETIME(AMMOPlayerCharacter, Instance);
	DOREPLIFETIME(AMMOPlayerCharacter, InstanceTeam);

	// To everyone: the HUD target frame + name plate read this to mark the tab target.
	DOREPLIFETIME(AMMOPlayerCharacter, CurrentTarget);

	// Owner only: the action bar draws cooldown sweeps from these; other clients do not need them.
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, AbilityCooldownEnd, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, GCDEnd, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, ActiveCastSlot, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, ActiveCastClass, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, CastStartTime, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, CastEndTime, COND_OwnerOnly);

	// Owner only: the HUD offers the store toggle / prompt when this is set (the player is at a vendor).
	DOREPLIFETIME_CONDITION(AMMOPlayerCharacter, CurrentVendor, COND_OwnerOnly);
}

void AMMOPlayerCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
	if (HasAuthority() && Mount && Reason == EEndPlayReason::Destroyed) { Mount->RemoveRider(this); }
	Super::EndPlay(Reason);
}

/**
 * What others get to know. With hundreds of players around, comparing every component for every viewer was a good part of
 * the server's time. Weapon data, talents, quest log and the like are only shown to their owner. The rest goes out while
 * it has something to show, and for a while afterwards, so that everybody learns that it is over. Until then a client has
 * the defaults, which mean the same as nothing.
 */
void AMMOPlayerCharacter::GatherPublicComponents()
{
	constexpr double Afterwards = 20.0; // longer than the slowest updates are apart
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bShows[] = { Status->GetShown().Num() > 0, Orbs->GetCount() > 0, Supplies->IsEating(), Classes->HasBranches(), Duel->GetOpponent() != nullptr,
		Trade->IsTrading(), Guild->IsInGuild(), Party->IsInParty(), !Achievements->GetActiveTitle().IsEmpty(), Professions->IsWorking() };
	const UActorComponent* const Quiet[] = { Status, Orbs, Supplies, Classes, Duel, Trade, Guild, Party, Achievements, Professions };
	static_assert(UE_ARRAY_COUNT(bShows) == UE_ARRAY_COUNT(Quiet) && UE_ARRAY_COUNT(Quiet) == NumQuietComponents);
	for (int32 i = 0; i < NumQuietComponents; ++i) { if (bShows[i]) { ShownUntil[i] = Now + Afterwards; } }

	PublicComponents.Reset();
	for (UActorComponent* Component : GetReplicatedComponents())
	{
		if (!Component || Component == WeaponComp || Component == Talents || Component == Quests || Component == Arena || Component == GroupFinder || Component == Auction
			|| Component == Persistence || Component->GetReplicationCondition() == COND_Never)
		{
			continue;
		}
		int32 Index = 0;
		while (Index < NumQuietComponents && Quiet[Index] != Component) { ++Index; }
		if (Index == NumQuietComponents || Now < ShownUntil[Index]) { PublicComponents.Add(Component); }
	}
}

bool AMMOPlayerCharacter::ReplicateSubobjects(UActorChannel* Channel, FOutBunch* Bunch, FReplicationFlags* RepFlags)
{
	if (RepFlags->bNetOwner)
	{
		return Super::ReplicateSubobjects(Channel, Bunch, RepFlags);
	}
	// Many viewers get the same answer in the same frame. The loop itself is AActor's.
	if (PublicFrame != GFrameCounter) { PublicFrame = GFrameCounter; GatherPublicComponents(); }
	bool bWrote = false;
	for (UActorComponent* Component : PublicComponents)
	{
		if (!IsValid(Component)) { continue; }
		UActorChannel::SetCurrentSubObjectOwner(Component);
		bWrote |= Component->ReplicateSubobjects(Channel, Bunch, RepFlags);
		UActorChannel::SetCurrentSubObjectOwner(this);
		bWrote |= Channel->ReplicateSubobject(Component, *Bunch, *RepFlags);
	}
	return bWrote;
}

// ---- Mounts and interaction --------------------------------------------------------------------

void AMMOPlayerCharacter::TeleportServer(const FVector& Location)
{
	if (HasAuthority())
	{
		// Falls the rest of the way if this is above the ground.
		ForcePredictionTo(Location, 0.f, false);
		PublishServerMove(Location, 0.f, false, LastProcessedSeq);
	}
}

void AMMOPlayerCharacter::RefreshMoveParams()
{
	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	FMMOLocomotionParamsFragment* Params = GetMassEntityData(EM, Entity) && EM && Entity.IsSet() && EM->IsEntityValid(Entity)
		? EM->GetFragmentDataPtr<FMMOLocomotionParamsFragment>(Entity) : nullptr;
	bMoveParamsDirty = Params == nullptr;
	if (Params)
	{
		*Params = FMMOLocomotionParamsFragment();
		if (Mount && !IsPassenger())
		{
			Params->WalkSpeed = Mount->Speed;
			Params->CrouchSpeed = Mount->Speed;
			Params->SprintSpeed = Mount->SprintSpeed;
			Params->bCanFly = Mount->bCanFly;
			Params->ClimbSpeed = Mount->ClimbSpeed;
			Params->MaxAltitude = Mount->MaxAltitude;
			Params->Radius = Mount->BodyRadius;
		}
		const float Factor = (IsClimbing() ? 0.f : Status ? Status->GetSpeedFactor() : 1.f) * (GetRace() && !Mount ? 1.f + GetRace()->Speed : 1.f);
		for (float* Speed : { &Params->WalkSpeed, &Params->CrouchSpeed, &Params->SprintSpeed }) { *Speed *= Factor; }
		if (Factor <= 0.f) { Params->JumpZVelocity = Params->ClimbSpeed = 0.f; }
	}
}

const FMMORace* AMMOPlayerCharacter::GetRace() const
{
	return Race > 0 && Classes && Classes->ClassSet && Classes->ClassSet->Races.IsValidIndex(Race - 1) ? &Classes->ClassSet->Races[Race - 1] : nullptr;
}

float AMMOPlayerCharacter::GetBodyScale() const
{
	const FMMORace* Mine = GetRace();
	const UMMOAppearanceSet* Set = Appearance.IsSet() ? UMMOAppearanceSet::Get() : nullptr;
	return (Mine ? Mine->Scale : 1.f) * (Set ? Set->HeightOf(Appearance) : 1.f);
}

UMMOCrowdLook* AMMOPlayerCharacter::GetCrowdLook() const
{
	const UMMOAppearanceSet* Set = Appearance.IsSet() ? UMMOAppearanceSet::Get() : nullptr;
	const FMMOBodyForm* Form = Set && Set->Bodies.IsValidIndex(Appearance.Body - 1) ? &Set->Bodies[Appearance.Body - 1] : nullptr;
	return Form && Form->Crowd ? Form->Crowd : CrowdLook;
}

void AMMOPlayerCharacter::SetAppearance(const FMMOAppearance& Wanted)
{
	const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get();
	if (!HasAuthority() || !Set || !Wanted.IsSet()) { return; }
	Appearance = Set->Clean(Wanted, GetRace());
	OnRep_Appearance();
}

void AMMOPlayerCharacter::OnRep_Appearance()
{
	OnRep_Race(); // the size
}

void AMMOPlayerCharacter::RefreshAppearance()
{
	const UMMOAppearanceSet* Set = Appearance.IsSet() && GetNetMode() != NM_DedicatedServer ? UMMOAppearanceSet::Get() : nullptr;
	if (Set && GetMesh()) { Set->Apply(*GetMesh(), Appearance, GetRace(), Inventory && Inventory->HidesHair()); }
}

void AMMOPlayerCharacter::UpdateThreat(float DeltaSeconds)
{
	if ((ThreatTimer += DeltaSeconds) < 0.4f) { return; }
	ThreatTimer = 0.f;
	TArray<FMMOThreatLine> Lines;
	if (const UMMOThreatComponent* Threat = UMMOThreatComponent::Find(CurrentTarget); Threat && Threat->GetList().Num() > 1)
	{
		const float Full = FMath::Max(1.f, Threat->GetThreat(Threat->GetVictim()));
		for (const UMMOThreatComponent::FEntry& One : Threat->GetList())
		{
			AMMOPlayerCharacter* Player = One.Player.Get();
			if (Player && Lines.Num() < 5) { Lines.Add({ Player, uint8(FMath::Clamp(FMath::RoundToInt(One.Threat / Full * 100.f), 0, 255)), Player == Threat->GetVictim() }); }
		}
	}
	if (Lines != TargetThreat) { TargetThreat = MoveTemp(Lines); }
}

float AMMOPlayerCharacter::GetRaceTrait(EMMORaceTrait Trait) const
{
	float Sum = 0.f;
	if (const FMMORace* Mine = GetRace())
	{
		for (const FMMORacePassive& Passive : Mine->Passives)
		{
			if (Passive.Type == Trait && (Passive.Weapons.IsEmpty() || Passive.Weapons.Contains(GetWeaponStyle()))) { Sum += Passive.Amount; }
		}
	}
	return Sum;
}

void AMMOPlayerCharacter::SetRace(FName Id)
{
	if (!HasAuthority() || !Classes || !Classes->ClassSet) { return; }
	const FMMORace* Before = GetRace();
	const float Health = Before ? Before->Health : 0.f, Mana = Before ? Before->Mana : 0.f;
	Race = uint8(Id.IsNone() ? 0 : Classes->ClassSet->Races.IndexOfByPredicate([Id](const FMMORace& One) { return One.Id == Id; }) + 1);
	// The abilities of another race sat in the same slots; what they still owe is not carried over.
	if (const UMMOClassData* Data = Classes->GetCurrentClass(); Data && AbilityCooldownEnd.Num() > Data->Spells.Num()) { AbilityCooldownEnd.SetNum(Data->Spells.Num()); }
	// Into the defaults, like levels and items, so that it survives death.
	const FMMORace* Mine = GetRace();
	DefaultMaxHealth = FMath::Max(1.f, DefaultMaxHealth - Health + (Mine ? Mine->Health : 0.f));
	DefaultMaxMana = FMath::Max(0.f, DefaultMaxMana - Mana + (Mine ? Mine->Mana : 0.f));
	if (Attributes && !bIsDeadMMO)
	{
		Attributes->SetAttributeBaseHealth(DefaultMaxHealth);
		Attributes->SetAttributeMaxHealth(DefaultMaxHealth);
		Attributes->SetAttributeHealth(FMath::Min(DefaultMaxHealth, Attributes->GetHealth() + FMath::Max(0.f, (Mine ? Mine->Health : 0.f) - Health)));
		Attributes->SetAttributeMaxMana(DefaultMaxMana);
		Attributes->SetAttributeMana(FMath::Min(DefaultMaxMana, Attributes->GetMana() + FMath::Max(0.f, (Mine ? Mine->Mana : 0.f) - Mana)));
	}
	OnRep_Race();
}

void AMMOPlayerCharacter::OnRep_Race()
{
	if (USkeletalMeshComponent* Body = GetMesh())
	{
		if (HumanScale.IsZero()) { HumanScale = Body->GetRelativeScale3D(); }
		Body->SetRelativeScale3D(HumanScale * GetBodyScale());
		StandingMesh.SetScale3D(HumanScale * GetBodyScale());
	}
	RefreshAppearance();
	if (Rig && IsLocallyControlled()) { Rig->ApplyViewMode(Rig->GetViewMode()); }
	RefreshMoveParams();
}

bool AMMOPlayerCharacter::IsClimbing() const
{
	return bClimbs && Mount && GetWorld()->GetTimeSeconds() < MountedSince + ApproachSeconds + Mount->MountUpSeconds;
}

/** The way of the feet between the ground beside an animal and its saddle: to the stirrup, up, and over. A_MMO_MountUp is drawn for it. */
static FVector SaddlePath(const FVector& Beside, const FVector& Seat, float Climb)
{
	const double Over = 0.55 * FMath::SmoothStep(0.1f, 0.5f, Climb) + 0.45 * FMath::SmoothStep(0.55f, 0.9f, Climb);
	return FVector(FMath::Lerp(FVector2D(Beside), FVector2D(Seat), Over), FMath::Lerp(Beside.Z, Seat.Z, double(FMath::SmoothStep(0.25f, 0.6f, Climb))));
}

float AMMOPlayerCharacter::GetClimbProgress() const
{
	if (!Mount) { return 0.f; }
	const float Since = float(GetWorld()->GetTimeSeconds() - MountedSince) - ApproachSeconds;
	return Since < 0.f ? -1.f : FMath::Min(1.f, Since / FMath::Max(0.05f, Mount->MountUpSeconds));
}

FVector AMMOPlayerCharacter::GetShownLag() const
{
	FMassEntityManager* EM = nullptr;
	FMassEntityHandle Entity;
	const FMMOLocomotionFragment* Loco = (IsPredictingPawn() || IsLocallyControlled()) && const_cast<AMMOPlayerCharacter*>(this)->GetMassEntityData(EM, Entity) && EM && Entity.IsSet() && EM->IsEntityValid(Entity)
		? EM->GetFragmentDataPtr<FMMOLocomotionFragment>(Entity) : nullptr;
	return Loco ? FVector(Loco->Lag) : FVector::ZeroVector;
}

void AMMOPlayerCharacter::UpdateClimb()
{
	if (bClimbs && !IsClimbing())
	{
		bClimbs = false;
		if (HasAuthority() && Mount && !IsPassenger())
		{
			TeleportServer(Mount->GetActorLocation() + FVector(0.0, 0.0, GetSimpleCollisionHalfHeight()));
		}
		RefreshMoveParams();
	}
	// Stepping off: from the saddle back to where the pawn now stands.
	if (SteppedOffAt >= 0.0 && !Mount && GetMesh())
	{
		const float Part = FMath::Clamp(float(GetWorld()->GetTimeSeconds() - SteppedOffAt) / (bLeftSaddle ? 0.75f : 0.4f), 0.f, 1.f);
		const float Alpha = FMath::SmoothStep(0.f, 1.f, Part);
		const FTransform Stands = StandingMesh * GetActorTransform();
		FTransform Shown;
		Shown.Blend(BodyFrom, Stands, Alpha);
		if (bLeftSaddle) { Shown.SetLocation(SaddlePath(Stands.GetLocation(), BodyFrom.GetLocation(), 1.f - Part)); }
		if (Part > 0.5f && Inventory) { Inventory->SetWeaponSlung(false); }
		if (Alpha < 1.f) { GetMesh()->SetWorldLocationAndRotation(Shown.GetLocation(), Shown.GetRotation()); }
		else { GetMesh()->SetRelativeTransform(StandingMesh); SteppedOffAt = -1.0; }
	}
}

void AMMOPlayerCharacter::StandOnGround(float DeltaSeconds)
{
	USkeletalMeshComponent* Body = GetMesh();
	if (GetNetMode() == NM_DedicatedServer || !Body || Mount || SteppedOffAt >= 0.0) { ShownDrop = 0.f; return; }
	if (!bStandingKnown) { StandingMesh = Body->GetRelativeTransform(); bStandingKnown = true; }
	const FVector At = GetActorLocation(), Speed = GetVelocity();
	const bool bRises = FMath::Abs(Speed.Z) > 100.0 + 0.8 * Speed.Size2D(); // jumps or falls
	if (bRises || !At.Equals(DropFrom, 0.5))
	{
		DropFrom = At;
		WantedDrop = 0.f;
		const FVector Feet = At - FVector(0.0, 0.0, GetSimpleCollisionHalfHeight());
		TArray<FHitResult> Hits;
		if (!bRises) { GetWorld()->LineTraceMultiByObjectType(Hits, Feet + FVector(0.0, 0.0, 30.0), Feet - FVector(0.0, 0.0, 30.0), FCollisionObjectQueryParams(ECC_WorldStatic)); }
		for (const FHitResult& Hit : Hits)
		{
			if (Hit.bStartPenetrating || !Hit.GetComponent() || Hit.GetComponent()->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block) { continue; }
			WantedDrop = float(Hit.ImpactPoint.Z - Feet.Z);
			break;
		}
	}
	if (FMath::IsNearlyEqual(ShownDrop, WantedDrop, 0.05f)) { return; }
	ShownDrop = FMath::FInterpTo(ShownDrop, WantedDrop, DeltaSeconds, 14.f);
	Body->SetRelativeLocation(StandingMesh.GetLocation() + FVector(0.0, 0.0, ShownDrop));
}

bool AMMOPlayerCharacter::IsPassenger() const
{
	return Mount && (MountSeat > 0 || !Mount->HasDriver());
}

void AMMOPlayerCharacter::SetMountLocal(AMMOMount* NewMount, int32 Seat)
{
	USkeletalMeshComponent* Body = GetMesh();
	const bool bWasMounted = Mount != nullptr;
	const AMMOMount* Was = Mount;
	Mount = NewMount;
	MountSeat = Seat;
	if (!bStandingKnown && Body) { StandingMesh = Body->GetRelativeTransform(); bStandingKnown = true; }
	if (Mount && !bWasMounted)
	{
		MountedSince = GetWorld()->GetTimeSeconds();
		PawnFrom = GetActorLocation();
		// Up on the side one stands on, not through the animal to the other one.
		const FVector Off = Mount->GetStepOffPoint(Seat);
		bBoardsMirrored = Mount->CanBoardFromBothSides(Seat) && FVector::DistSquared2D(PawnFrom, Mount->GetActorLocation() * 2.0 - Off) < FVector::DistSquared2D(PawnFrom, Off);
		ApproachSeconds = FMath::Clamp(float(FVector::Dist2D(PawnFrom, GetBoardingPoint())) / 450.f, 0.f, 0.6f);
	}
	bClimbs = Mount && !bWasMounted;
	bClimbShown = false;
	RefreshMoveParams();
	Snapshots.Reset();
	PredictionBuffer.Reset(); // recorded with other speeds, or before being carried along
	if (HasAuthority()) { InterruptCast(); }

	if (Rig && IsLocallyControlled()) { Rig->SetExtraDistance(Mount ? Mount->ExtraCameraDistance : 0.f); }
	if (!Body || GetNetMode() == NM_DedicatedServer || bWasMounted == (Mount != nullptr))
	{
		return;
	}
	BodyFrom = Body->GetComponentTransform();
	SteppedOffAt = Mount ? -1.0 : GetWorld()->GetTimeSeconds();
	bLeftSaddle = !Mount && Was && Was->HasCreature() && FVector::Dist2D(BodyFrom.GetLocation(), GetActorLocation()) < 400.0;
	UMMOAnimInstance* Anim = bLeftSaddle && !bCrowdBody && !bIsDeadMMO ? Cast<UMMOAnimInstance>(Body->GetAnimInstance()) : nullptr;
	if (Anim && AnimSet) { Anim->PlayBodyMontage(AnimSet->MountDown, false); }
}

FVector AMMOPlayerCharacter::GetBoardingPoint() const
{
	const FVector Off = Mount->GetStepOffPoint(MountSeat);
	return bBoardsMirrored ? FVector(Mount->GetActorLocation().X * 2.0 - Off.X, Mount->GetActorLocation().Y * 2.0 - Off.Y, Off.Z) : Off;
}

void AMMOPlayerCharacter::UpdateSeat()
{
	if (!Mount)
	{
		return;
	}
	FVector Feet;
	float Yaw;
	Mount->GetSeatTransform(MountSeat, Feet, Yaw);
	const float Climb = GetClimbProgress();
	if (IsPassenger())
	{
		FVector Location = Feet + FVector(0.f, 0.f, GetSimpleCollisionHalfHeight());
		if (IsClimbing() && GetNetMode() != NM_DedicatedServer) // the camera hangs on the pawn
		{
			Location = FMath::Lerp(PawnFrom, Location, double(FMath::SmoothStep(0.0, double(ApproachSeconds + Mount->MountUpSeconds), GetWorld()->GetTimeSeconds() - MountedSince)));
		}
		if (HasAuthority() || IsPredictingPawn()) { ForcePredictionTo(Location, 0.f, false); }
		SetActorLocationAndRotation(Location, FRotator(0.f, Yaw, 0.f));
	}
	if (GetNetMode() != NM_DedicatedServer && GetMesh())
	{
		const FTransform Seat = Mount->GetSeatPose(MountSeat);
		// The hips of a small body are lower, but the saddle is where it is.
		constexpr double SeatedHip = 96.0;
		Feet = Seat.GetLocation() + Seat.GetRotation().GetUpVector() * SeatedHip * (1.0 - GetBodyScale());
		FQuat Turn = Seat.GetRotation();
		if (Climb < 1.f)
		{
			// Walk up to the side the seat is on, then swing up.
			const FVector Beside = GetBoardingPoint();
			const FQuat Began = BodyFrom.GetRotation() * StandingMesh.GetRotation().Inverse();
			const FVector Way = (Beside - BodyFrom.GetLocation()).GetSafeNormal2D();
			const FQuat Walks = Way.IsNearlyZero() ? Began : FQuat(FRotator(0.f, Way.Rotation().Yaw, 0.f));
			if (Climb < 0.f)
			{
				const double Part = (GetWorld()->GetTimeSeconds() - MountedSince) / FMath::Max(0.01f, ApproachSeconds);
				Feet = FMath::Lerp(BodyFrom.GetLocation(), Beside, Part);
				Turn = FQuat::Slerp(Began, Walks, FMath::Min(1.0, Part * 3.0));
			}
			else
			{
				const float Alpha = FMath::SmoothStep(0.15f, 1.f, Climb);
				if (Mount->HasCreature()) { Feet = SaddlePath(ApproachSeconds > 0.05f ? Beside : BodyFrom.GetLocation(), Feet, Climb); }
				else { Feet = FMath::Lerp(ApproachSeconds > 0.05f ? Beside : BodyFrom.GetLocation(), Feet, double(Alpha)) + FVector(0.0, 0.0, 45.0 * FMath::Sin(UE_PI * Alpha)); }
				Turn = FQuat::Slerp(ApproachSeconds > 0.05f ? Walks : Began, Turn, FMath::SmoothStep(0.f, Mount->HasCreature() ? 0.25f : 0.5f, Climb));
			}
		}
		if (Climb >= 0.f && !bClimbShown)
		{
			bClimbShown = true;
			if (Mount->HasCreature() && Inventory) { Inventory->SetWeaponSlung(true); } // the hands take the reins
			UMMOAnimInstance* Anim = Cast<UMMOAnimInstance>(GetMesh()->GetAnimInstance());
			if (Anim && AnimSet && !bCrowdBody && Climb < 1.f)
			{
				const bool bRight = Mount->HasCreature() && bBoardsMirrored && AnimSet->MountUpRight;
				Anim->PlayBodyMontage(bRight ? AnimSet->MountUpRight : AnimSet->MountUp, false);
			}
		}
		GetMesh()->SetWorldLocationAndRotation(Feet, Turn * StandingMesh.GetRotation());
	}
}

void AMMOPlayerCharacter::DismountToAct()
{
	if (HasAuthority() && Mount) { Mount->RemoveRider(this); }
}

AActor* AMMOPlayerCharacter::FindInteractable() const
{
	if (Mount)
	{
		return Mount;
	}
	AActor* Best = CurrentVendor;
	double BestDistance = CurrentVendor ? FVector::Dist2D(CurrentVendor->GetActorLocation(), GetActorLocation()) : TNumericLimits<double>::Max();
	auto Consider = [&](AActor* Thing, float Reach, double Distance)
	{
		if (Distance <= Reach && Distance < BestDistance
			&& FMath::Abs(Thing->GetActorLocation().Z - GetActorLocation().Z) < 400.0)
		{
			Best = Thing;
			BestDistance = Distance;
		}
	};
	for (TActorIterator<AMMOMount> It(GetWorld()); It; ++It)
	{
		const double Distance = It->GetDistanceTo(GetActorLocation());
		if (Distance <= It->InteractRadius && It->FindSeatFor(*this) != INDEX_NONE) { Consider(*It, It->InteractRadius, Distance); }
	}
	for (TActorIterator<AMMOPortal> It(GetWorld()); It; ++It)
	{
		Consider(*It, It->InteractRadius, FVector::Dist2D(It->GetActorLocation(), GetActorLocation()));
	}
	for (TActorIterator<AMMOItemPickup> It(GetWorld()); It; ++It)
	{
		if (It->IsAvailable()) { Consider(*It, It->InteractRadius, FVector::Dist2D(It->GetActorLocation(), GetActorLocation())); }
	}
	for (TActorIterator<AMMOResourceNode> It(GetWorld()); It; ++It)
	{
		if (!It->IsGone() && !Professions->IsWorking()) { Consider(*It, It->InteractRadius, FVector::Dist2D(It->GetActorLocation(), GetActorLocation())); }
	}
	return Best;
}

FString AMMOPlayerCharacter::GetShownName() const
{
	return GetPlayerState() && !GetPlayerState()->GetPlayerName().IsEmpty() ? GetPlayerState()->GetPlayerName() : GetName();
}

void AMMOPlayerCharacter::Server_Interact_Implementation(AActor* Thing)
{
	if (bIsDeadMMO || IsIncapacitated())
	{
		return;
	}
	if (Mount)
	{
		Mount->RemoveRider(this);
	}
	else if (AMMOMount* Ride = Cast<AMMOMount>(Thing))
	{
		// A little slack: the client saw both a moment ago.
		if (Ride->GetDistanceTo(GetActorLocation()) <= Ride->InteractRadius + 200.f) { Ride->AddRider(this); }
	}
	else if (const AMMOPortal* Portal = Cast<AMMOPortal>(Thing))
	{
		if (FVector::Dist2D(Portal->GetActorLocation(), GetActorLocation()) > Portal->InteractRadius + 200.f) { return; }
		FText Why;
		if (Portal->Kind == EMMOPortalKind::Exit) { if (Instance) { Instance->Leave(*this); } }
		else if (Portal->Kind == EMMOPortalKind::Dungeon)
		{
			UMMOInstanceSubsystem* All = UMMOInstanceSubsystem::Get(this);
			if (All && !All->EnterDungeon(*this, Portal->Target, Why) && !Why.IsEmpty()) { Client_Notice(Why); }
		}
	}
	else if (AMMOItemPickup* Pickup = Cast<AMMOItemPickup>(Thing))
	{
		Pickup->Collect(this);
	}
	else if (AMMOResourceNode* Node = Cast<AMMOResourceNode>(Thing)) { Professions->StartGather(Node); }
}

void AMMOPlayerCharacter::SetCrowdBody(bool bCrowd)
{
	if (bCrowdBody != bCrowd && GetMesh())
	{
		bCrowdBody = bCrowd;
		GetMesh()->SetVisibility(!bCrowd, true);
		GetMesh()->SetComponentTickEnabled(!bCrowd);
	}
}

void AMMOPlayerCharacter::SetCurrentVendor(AMMOVendor* Vendor)
{
	if (HasAuthority())
	{
		CurrentVendor = Vendor; // replicated to the owner; the HUD reads it for the store prompt/gating
		if (Vendor && Quests)
		{
			Quests->OnReachedVendor(Vendor); // completes any "reach this vendor" quest objective
		}
	}
}

void AMMOPlayerCharacter::SetViewMode(EMMOViewMode NewMode)
{
	if (!IsLocallyControlled())
	{
		return;
	}

	if (NewMode == EMMOViewMode::VR)
	{
		if (!UMMOViewModeSubsystem::IsViewModeAvailable(EMMOViewMode::VR))
		{
			UE_LOG(LogMMO, Warning, TEXT("VR requested but no rig is registered (MMOModuleVR not loaded)."));
			return;
		}
		if (!VRRig)
		{
			const APlayerController* PC = Cast<APlayerController>(GetController());
			UMMOViewModeSubsystem* Modes = PC ? ULocalPlayer::GetSubsystem<UMMOViewModeSubsystem>(PC->GetLocalPlayer()) : nullptr;
			VRRig = Modes ? Modes->SpawnRigFor(this, EMMOViewMode::VR) : nullptr;
		}
		if (!VRRig) { return; }
	}
	else
	{
		if (VRRig) { VRRig->DestroyComponent(); VRRig = nullptr; }
		if (Rig) { Rig->ApplyViewMode(NewMode); }
	}

	if (HasAuthority())
	{
		ReplicatedViewMode = NewMode;
	}
	else
	{
		Server_SetViewMode(NewMode);
	}
}

void AMMOPlayerCharacter::Server_SetViewMode_Implementation(EMMOViewMode NewMode)
{
	// Unvalidated on purpose: this drives nothing but how other clients animate this pawn.
	// There is no advantage to forge. Keep it that way — never branch gameplay on it.
	ReplicatedViewMode = NewMode;
}

void AMMOPlayerCharacter::OnRep_VRPose()
{
	// UMMOAnimInstance reads it every frame and moves the arms there smoothly.
}

void AMMOPlayerCharacter::SetVRPose(const FMMOVRPoseState& Pose)
{
	VRPose = Pose;
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (!HasAuthority() && Now - VRPoseSentAt > 1.0 / 15.0)
	{
		VRPoseSentAt = Now;
		Server_SetVRPose(Pose);
	}
}

void AMMOPlayerCharacter::Server_SetVRPose_Implementation(const FMMOVRPoseState& Pose)
{
	// Only a picture. Nobody's arms are longer than two metres.
	auto Near = [](const FVector& V) { return !V.ContainsNaN() && V.SizeSquared() < FMath::Square(300.0); };
	if (Near(Pose.HeadLocation) && Near(Pose.LeftHandLocation) && Near(Pose.RightHandLocation)) { VRPose = Pose; }
}
