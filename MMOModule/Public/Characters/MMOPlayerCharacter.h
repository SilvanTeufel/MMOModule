// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Characters/Unit/UnitBase.h"
#include "Core/MMOTypes.h"
#include "Core/MMOVRPoseState.h"
#include "Net/MMONetTypes.h"
#include "Mass/MMOMovementFragments.h"
#include "Animation/MMOAnimInstance.h"
#include "MMOPlayerCharacter.generated.h"

class USpringArmComponent;
class UCameraComponent;
class UMMOCharacterRigComponent;
class UWeaponComponent;
class UMMOProgressionComponent;
class UMMOInventoryComponent;
class UMMOPersistenceComponent;
class UMMOQuestComponent;
class UMMOTalentComponent;
class UMMOPartyComponent;
class UMMODuelComponent;
class UMMOAchievementComponent;
class UMMOGuildComponent;
class UMMOTradeComponent;

/** What Multicast_Ability reports. */
UENUM()
enum class EMMOAbilityEvent : uint8 { Cast, Release, Stop };

/**
 * A player.
 *
 * Derives AUnitBase — eleven levels of inheritance, which looks excessive until you list what
 * it buys:
 *   AGASUnit       -> AbilitySystemComponent + AttributeSet, both replicated
 *   ALevelUnit     -> UnitIndex, the stable network key the whole prediction pipeline uses
 *   AMassUnitBase  -> UMassActorBindingComponent, ISM visuals for the far LOD band
 *   APerformanceUnit -> IMassVisibilityInterface
 *   AUnitBase      -> every controller RPC is typed on AUnitBase*; WeaponModule attaches here
 *
 * A plain ACharacter would mean mobs cannot target you (Mass queries would not know you exist),
 * WeaponModule would not attach, and GAS would have to be rebuilt. The cost is some dead RTS
 * fields per instance, which at 250 players per zone is not worth optimising.
 *
 * Movement does NOT come from the CharacterMovementComponent — see UMMOInertMovementComponent.
 * This actor is the GAS/visual/possession shell; the body is a Mass entity driven by a
 * fixed-step processor with client prediction and server reconciliation.
 */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOPlayerCharacter : public AUnitBase
{
	GENERATED_BODY()

public:
	AMMOPlayerCharacter(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void PossessedBy(AController* NewController) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual bool ReplicateSubobjects(UActorChannel* Channel, FOutBunch* Bunch, FReplicationFlags* RepFlags) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UFUNCTION(BlueprintPure, Category = "MMO")
	UMMOCharacterRigComponent* GetRig() const { return Rig; }

	UFUNCTION(BlueprintPure, Category = "MMO")
	UCameraComponent* GetCamera() const { return Camera; }

	UFUNCTION(BlueprintPure, Category = "MMO")
	USpringArmComponent* GetSpringArm() const { return SpringArm; }

	/** Local-only. Replicates the mode so others animate this player correctly. */
	void SetViewMode(EMMOViewMode NewMode);

	/**
	 * Pushes this frame's intent into the entity's FMMOPlayerInputFragment. Called from
	 * AMMOPlayerController; the fixed-step processor consumes it. Never writes a position.
	 *
	 * Buttons are NOT a parameter: they are edge-driven through SetInputButton and live here.
	 * Passing them in per frame would clear whatever is currently held.
	 */
	void ApplyPlayerInput(const FVector2f& InputVector, float ViewYaw);

	/** Sets/clears a button bit for the next fixed step. */
	void SetInputButton(EMMOInputButton Button, bool bPressed);

	// ---- Combat (WeaponModule) --------------------------------------------------------------

	/**
	 * Fire the equipped weapon toward AimLocation (a world point, usually the camera-forward trace
	 * hit). Called from the controller on the owning client; hops to the server, which activates the
	 * WeaponModule ShootAbility — server-authoritative, so a client cannot fake a shot.
	 */
	void RequestFirePrimary(const FVector& AimLocation);

	/** Testing hook: fire at a world point without input (the MCP harness cannot hold a mouse button). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Debug")
	void MMO_DebugFireAt(FVector AimLocation);

	UWeaponComponent* GetWeaponComponent() const { return WeaponComp; }

	/** XP/level progression (for the HUD and gameplay). */
	UMMOProgressionComponent* GetProgression() const { return Progression; }

	/** Inventory + equipment. */
	UMMOInventoryComponent* GetInventory() const { return Inventory; }

	/** Save/load driver (server). */
	UMMOPersistenceComponent* GetPersistence() const { return Persistence; }

	/** Quest log. */
	UMMOQuestComponent* GetQuests() const { return Quests; }

	/** Talent tree. */
	UMMOTalentComponent* GetTalents() const { return Talents; }

	/** Party membership. */
	UMMOPartyComponent* GetParty() const { return Party; }

	/** Duel state. */
	UMMODuelComponent* GetDuel() const { return Duel; }

	/** Achievements + titles. */
	UMMOAchievementComponent* GetAchievements() const { return Achievements; }

	/** Guild membership. */
	UMMOGuildComponent* GetGuild() const { return Guild; }

	/** Player-to-player trading. */
	UMMOTradeComponent* GetTrade() const { return Trade; }

	// ---- Mounts and interaction --------------------------------------------------------------

	/** What this player rides, or null. */
	UFUNCTION(BlueprintPure, Category = "MMO|Mount")
	class AMMOMount* GetMount() const { return Mount; }

	/** Rides along without steering. */
	UFUNCTION(BlueprintPure, Category = "MMO|Mount")
	bool IsPassenger() const { return Mount && MountSeat > 0; }

	/** Every machine: called by the mount when this player gets on or off. */
	void SetMountLocal(class AMMOMount* NewMount, int32 Seat);

	/** Every machine: called by the mount after it moved. Carries a passenger along and seats the body. */
	void UpdateSeat();

	/** Server: put the pawn somewhere at once. The owning client follows with the next acknowledgement. */
	void TeleportServer(const FVector& Location);

	/** Nearest mount with a free seat, item or vendor within reach, or null. The mount itself while mounted. */
	UFUNCTION(BlueprintPure, Category = "MMO|Interaction")
	AActor* FindInteractable() const;

	/** Client entry for the interact key: get on or off, pick up. Vendors open on the client, see the controller. */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MMO|Interaction")
	void Server_Interact(AActor* Thing);

	// ---- Animation -----------------------------------------------------------------------------

	/** What UMMOAnimInstance plays. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Animation")
	TObjectPtr<class UMMOAnimSet> AnimSet;
	const class UMMOAnimSet* GetAnimSet() const { return AnimSet; }

	/** Server: everybody nearby sees this movement. Lost ones do not matter. */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_Ability(int8 Slot, EMMOAbilityEvent Event, AActor* Target, FVector_NetQuantize Location, float Seconds);

	/** Server: everybody near sees the ability go off; its missile needs FlightSeconds to Target or Location. */
	void ShowAbility(TSubclassOf<class UMMOGameplayAbility> Ability, AActor* Target, const FVector& Location, float FlightSeconds);

	/** What the hands hold right now. */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	EMMOWeaponStyle GetWeaponStyle() const;

	/** Damage, seconds between two attacks and reach of what is in the hands. */
	void GetAttackStats(float& OutDamage, float& OutInterval, float& OutRange) const;

	/** Tell the player why something did not work. */
	UFUNCTION(Client, Unreliable)
	void Client_Notice(const FText& Text);
	void ShowNotice(const FText& Text) const;

	// ---- Distant look ------------------------------------------------------------------------

	class UMMOCrowdLook* GetCrowdLook() const { return CrowdLook; }

	/** Client: true hides the skeletal mesh because UMMOCrowdSubsystem draws an instance instead. */
	void SetCrowdBody(bool bCrowd);
	bool IsCrowdBody() const { return bCrowdBody; }

	/** The instanced double for the distance. Empty = always skeletal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|View")
	TObjectPtr<class UMMOCrowdLook> CrowdLook;

	// ---- Vendor / store --------------------------------------------------------------------

	/** Server: set/clear the vendor the player is currently standing at (called by AMMOVendor overlap). */
	void SetCurrentVendor(class AMMOVendor* Vendor);

	/** The vendor in range (replicated to the owner), or null. Drives the store prompt + buy gating. */
	UFUNCTION(BlueprintPure, Category = "MMO|Store")
	class AMMOVendor* GetCurrentVendor() const { return CurrentVendor; }

	// ---- Tab targeting -----------------------------------------------------------------------

	/** Server: set (or clear) the tab target. Called from the client's targeting component. */
	UFUNCTION(Server, Reliable)
	void Server_SetTarget(AActor* NewTarget);

	/** The currently tab-targeted actor (replicated), or null. Drives abilities, auto-attack, HUD. */
	UFUNCTION(BlueprintPure, Category = "MMO|Targeting")
	AActor* GetCurrentTarget() const { return CurrentTarget; }

	// ---- Ability bar (keys 1..N) -------------------------------------------------------------

	/** Client entry: request activation of ability-bar slot (0-based). Hops to the server. */
	void ActivateAbilitySlot(int32 Slot);

	// ---- Action-bar queries (for the HUD) ----------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	int32 GetAbilityCount() const { return MMOAbilityBar.Num(); }
	/** Defaults of the ability on this slot, or null. */
	const class UMMOGameplayAbility* GetAbilityInfo(int32 Slot) const;

	/** Display name of the ability in a slot (empty if the slot is invalid). */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	FText GetAbilityDisplayName(int32 Slot) const;

	/** Seconds of cooldown remaining on a slot (0 = ready). Uses server-synced time. */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	float GetAbilityCooldownRemaining(int32 Slot) const;

	/** The slot ability's full cooldown duration (for drawing the sweep fraction). */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	float GetAbilityCooldownDuration(int32 Slot) const;

	/** Seconds of global cooldown remaining (0 = ready). */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	float GetGCDRemaining() const;

	/** True while an ability with a cast time is being cast. */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	bool IsCasting() const;

	/** Cast progress 0..1 (0 when not casting). */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	float GetCastProgress() const;

	/** Name of the ability currently being cast (empty when not casting). */
	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	FText GetCastAbilityName() const;

	/** Testing hook: activate an ability-bar slot server-side without input. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Debug")
	void MMO_DebugActivateSlot(int32 Slot);

	/** Testing hook: set the tab target server-side without the client targeting component. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Debug")
	void MMO_DebugSetTarget(AActor* NewTarget);

	/** Initial Health/MaxHealth. Non-zero is REQUIRED for mobs to perceive the player as a target. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Stats")
	float DefaultMaxHealth = 200.f;

	/** Initial Mana/MaxMana — the resource ability-bar casts spend. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Stats")
	float DefaultMaxMana = 100.f;

	/** Mana restored per second (server-side regen in Tick). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Stats")
	float ManaRegenPerSecond = 12.f;

	/** Server: set Base/Max/Health from DefaultMaxHealth, re-applied over a bounded startup window. */
	void ApplyDefaultHealth();

	/**
	 * Testing hook: deal `Amount` of GAS damage to self exactly as combat does — an instant
	 * EffectDamage GameplayEffect, so it routes through AttributeSetBase::PostGameplayEffectExecute
	 * (the real mob-damage path), NOT the SetHealth funnel that force-kills. Server only.
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Debug")
	void MMO_DebugApplyDamage(float Amount);

	// ---- Death / respawn (Task 3, all MMOModule-side) ---------------------------------------

	/** Seconds the body lies where it fell before it reappears at a PlayerStart. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Stats")
	float RespawnDelay = 3.f;

	/**
	 * True between a lethal hit and the respawn. The locomotion processor freezes the body while
	 * this holds, and the owning client stops feeding input, so nothing predicts through the death.
	 */
	UFUNCTION(BlueprintPure, Category = "MMO|Stats")
	bool IsMMODead() const { return bIsDeadMMO; }

private:
	FTimerHandle HealthInitTimer;
	int32 HealthInitTicks = 0;

	FTimerHandle RespawnTimer;

	/** Throttle for the empty-magazine auto-reload check in Tick. */
	float ReloadCheckTimer = 0.f;

	/** The tab target, replicated so clients (HUD) and the server (abilities/auto-attack) agree. */
	UPROPERTY(ReplicatedUsing = OnRep_CurrentTarget)
	TObjectPtr<AActor> CurrentTarget;

	/** Vendor whose trigger the player is inside (server-set, replicated to the owner for the store UI). */
	UPROPERTY(Replicated)
	TObjectPtr<class AMMOVendor> CurrentVendor;

	/**
	 * Keys-1..N ability classes (C++ MMO abilities). Granted at startup (mirrored into
	 * OffensiveAbilities) and activated by slot index via Server_ActivateAbilitySlot.
	 */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Combat")
	TArray<TSubclassOf<class UGameplayAbilityBase>> MMOAbilityBar;

	/** Auto-attack cadence throttle. The tab target is fired at while it is hostile and in range. */
	float AutoAttackTimer = 0.f;

	/**
	 * Per-slot cooldown end time in SERVER-synced seconds (AGameStateBase::GetServerWorldTimeSeconds),
	 * so the owning client's action bar can render remaining cooldown without its own RPC. Server
	 * writes on a successful activation; a slot is ready when synced-now >= its end time.
	 */
	UPROPERTY(Replicated)
	TArray<float> AbilityCooldownEnd;

	/** Global-cooldown end time (server-synced seconds); replicated for the owning client's HUD. */
	UPROPERTY(Replicated)
	float GCDEnd = 0.f;

	/** Global cooldown duration triggered by GCD abilities. */
	UPROPERTY(EditAnywhere, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	float GCDDuration = 1.0f;

	// ---- Cast state (replicated to owner for the cast bar) ----
	/** Ability-bar slot currently being cast, or -1. */
	UPROPERTY(Replicated)
	int32 ActiveCastSlot = -1;

	UPROPERTY(Replicated)
	float CastStartTime = 0.f;

	UPROPERTY(Replicated)
	float CastEndTime = 0.f;

	/** Fire the finished cast's effect (server). */
	void CompleteCast();

	/** Abort any in-progress cast (server) — on death, or a new activation. */
	void InterruptCast();

	/** Synced time base shared by server (write) and clients (read) — GameState server time. */
	float GetSyncedTimeSeconds() const;

	/** Range within which the auto-attack fires at the tab target. */
	UPROPERTY(EditAnywhere, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	float AutoAttackRange = 2500.f;

	/** Seconds between auto-attacks. */
	UPROPERTY(EditAnywhere, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	float AutoAttackInterval = 1.2f;

	/**
	 * Off: attacks with the WeaponModule weapon use its damage and ammunition, but the shot is ours and always reaches the
	 * selected target. On: its own shoot ability fires, which aims at the height of the muzzle and misses on slopes.
	 */
	UPROPERTY(EditAnywhere, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	bool bUseWeaponModuleShot = false;

	/** One automatic attack with whatever is in the hands. False if out of reach or out of ammunition. */
	bool BasicAttack(AUnitBase* Target);
	/** The WeaponModule draws its weapon by itself. Not while a weapon item is worn. */
	void HideModuleWeapon();
	float WeaponCheckTimer = 0.f;

	/** One-shot: disable the RTS auto-detection/attack once the Mass entity exists (auto-attack is ours). */
	bool bRtsAutoAttackSuppressed = false;

	/**
	 * Replicated so a non-owning client hides the corpse and the owning client stops predicting.
	 * The RTS never sees the player at 0 HP — see OnMMOHealthChanged — so this flag, not the GAS
	 * attribute, is the single source of truth for "this player is currently dead".
	 */
	UPROPERTY(ReplicatedUsing = OnRep_IsDeadMMO)
	bool bIsDeadMMO = false;

	UFUNCTION()
	void OnRep_IsDeadMMO();

	/**
	 * Server: called from Tick when Health hits 0. Resurrects the entity in place (undoing the RTS
	 * death that already fired this frame), teleports to a PlayerStart at full health, and opens a
	 * recovery window. Idempotent while already dead.
	 */
	void HandleMMODeath();

	/** Server (timer): end the post-respawn recovery window (unfreeze input). */
	void FinishRespawn();

	/** A PlayerStart transform for this player, or the current transform if none is placed. */
	FTransform FindRespawnTransform() const;

	/** Show/hide the skeletal body for the death presentation (both server and clients). */
	void SetBodyHiddenForDeath(bool bHide);

public:

	// ---- M2b: prediction / reconciliation, called by UMMOPlayerLocomotionProcessor ----------

	/** True on the machine that predicts this pawn: the owning client, or a standalone/host. */
	bool IsPredictingPawn() const;

	/**
	 * Client owner: record one frame's prediction (one command = StepCount fixed steps) and queue
	 * that command for the server. The server replays the exact same command, so buffer[seq] and
	 * the server's result for seq are the same simulated moment.
	 */
	void RecordPredictedCommand(const FMMOInputCmd& Cmd, const FVector& LocationAfter);

	/** Server only: publish the authoritative post-command state for replication. */
	void PublishServerMove(const FVector& Location, float VelocityZ, bool bGrounded, uint16 InAckSeq);

	/**
	 * Server only: pop the next unprocessed input command (ascending seq). The processor runs
	 * Out.StepCount steps for it. Returns false when the queue is drained.
	 */
	bool DequeueServerCommand(FMMOInputCmd& Out);

	/** Server: queue input commands for replay (the body of Server_SendCommands; the load test uses it directly). */
	void EnqueueCommands(TConstArrayView<FMMOInputCmd> Cmds);

	/** Server: seq of the last command the processor consumed (for the ack). */
	uint16 GetLastProcessedSeq() const { return LastProcessedSeq; }

	/** Client: allocate the next DENSE command sequence (incremented only per real command). */
	uint16 NextClientCommandSeq() { return ++ClientCommandSeq; }

	/** Diagnostics for the server command queue. */
	int32 DebugQueueNum() const { return ServerCommandQueue.Num(); }
	int32 DebugQueueFrontSeq() const { return ServerCommandQueue.Num() ? (int32)ServerCommandQueue[0].Seq : -1; }

	/**
	 * Client-owned prediction position, held ON the character so it is immune to the RTS entity
	 * plumbing that still touches the fragment transform (ActorToFragmentSync, the ~15 s registry
	 * reconcile). The processor reads THIS for the owned pawn, not the fragment — so an external
	 * fragment reset to spawn is overwritten next frame instead of teleporting the player. Traced
	 * 2026-07-17: a rare once-per-run reset drove actorX to ~19 (origin).
	 */
	bool HasClientPrediction() const { return bHasClientPrediction; }
	FVector GetClientPredictedLocation() const { return ClientPredictedLocation; }
	void SetClientPredictedLocation(const FVector& Loc) { ClientPredictedLocation = Loc; bHasClientPrediction = true; }

private:
	UPROPERTY(Transient)
	TObjectPtr<class AMMOMount> Mount;

	int32 MountSeat = INDEX_NONE;
	bool bMoveParamsDirty = false;
	bool bCrowdBody = false;
	FTransform StandingMesh;
	double MountedSince = 0.0;

	/** Writes walking or riding speeds into the movement simulation. Retried until the Mass entity exists. */
	void RefreshMoveParams();

	/** Server: attacks are made on foot. */
	void DismountToAct();

	/** Held button bits (edge-driven via SetInputButton) and the per-frame input sequence. */
	uint8 PendingButtons = 0;
	uint16 InputSeqCounter = 0;

	/** Throttle for the MMO.Loco.TagDebug dump. */
	float TagDumpTimer = 0.f;

	// ---- M2b state ---------------------------------------------------------------------------

	/** Client owner: commands generated but not yet acked. Sent (batched) each Tick. */
	TArray<FMMOInputCmd> UnackedCommands;

	/** Client owner: predicted result per command, for reconciliation replay. */
	struct FMMOPredictedCommand
	{
		FMMOInputCmd Cmd;
		FVector LocationAfter = FVector::ZeroVector;
	};
	TArray<FMMOPredictedCommand> PredictionBuffer;

	/** Server: queue of commands received from the owning client, processed in seq order. */
	TArray<FMMOInputCmd> ServerCommandQueue;

	/** Client: dense command sequence (one per generated command, NOT per frame — gap-free). */
	uint16 ClientCommandSeq = 0;

	/** Server: last DENSE command seq consumed. The server processes strictly LastProcessedSeq+1. */
	uint16 LastProcessedSeq = 0;

	/** Client-owned prediction position (see HasClientPrediction). */
	FVector ClientPredictedLocation = FVector::ZeroVector;
	bool bHasClientPrediction = false;

	/** Non-owning client: received positions, shown a little late so there is always a next one to move to. */
	struct FMoveSnapshot
	{
		double Time = 0.0;
		FVector Location = FVector::ZeroVector;
		float Yaw = 0.f;
	};
	TArray<FMoveSnapshot> Snapshots;
	float SnapshotInterval = 0.1f;
	void UpdateInterpolation(float DeltaSeconds);

	/** Server: when the owner last got a movement acknowledgement, and the health it last saw. */
	double LastAckTime = 0.0;
	float LastSentHealth = 0.f;

	/** Server: fixed steps the client may still consume. Refilled in real time, so a faster clock gains nothing. */
	float StepBudget = 0.f;
	double StepBudgetTime = 0.0;

	/** Reconcile the local prediction against the just-received server state. */
	void ReconcileWithServer();

	/** Move the fragment + actor to Loc (client-side correction). */
	void ForcePredictionTo(const FVector& Loc, float VelocityZ, bool bGrounded);

public:

	UFUNCTION(BlueprintPure, Category = "MMO")
	EMMOViewMode GetReplicatedViewMode() const { return ReplicatedViewMode; }

protected:
	UFUNCTION()
	void OnRep_VRPose();

	/**
	 * Head and hands of a VR player. Replicated to everyone so flat players see real arms.
	 * Only written while ReplicatedViewMode == VR.
	 */
	UPROPERTY(ReplicatedUsing = OnRep_VRPose, BlueprintReadOnly, Category = "MMO|VR")
	FMMOVRPoseState VRPose;

	/**
	 * Presentation, never gameplay. A client that lies about this gains nothing — it only
	 * changes how other clients animate it.
	 */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO|View")
	EMMOViewMode ReplicatedViewMode = EMMOViewMode::ThirdPerson;

	UFUNCTION(Server, Unreliable)
	void Server_SetViewMode(EMMOViewMode NewMode);

	/** Server-authoritative weapon fire. AimLocation is the world point the shot is directed at. */
	UFUNCTION(Server, Reliable)
	void Server_FirePrimary(FVector_NetQuantize AimLocation);

	/** Server-authoritative ability-bar activation. */
	UFUNCTION(Server, Reliable)
	void Server_ActivateAbilitySlot(int32 Slot);

	UFUNCTION()
	void OnRep_CurrentTarget();

	/**
	 * Client -> server input commands, as a small batch of the most recent unacked ones.
	 * Unreliable, but the batch overlap means a single dropped packet is covered by the next.
	 */
	UFUNCTION(Server, Unreliable)
	void Server_SendCommands(const TArray<FMMOInputCmd>& Cmds);

	/**
	 * Server authoritative move state. Only the owner needs it, about 15 times a second, so it travels in its own small
	 * RPC: replicating it as a property made the server compare the whole pawn with all its components for
	 * every movement step. Other clients read the position from the unit stream, see UpdateInterpolation.
	 */
	UPROPERTY(Transient)
	FMMOMoveState MMOServerMove;

	UFUNCTION(Client, Unreliable)
	void Client_MoveAck(FMMOMoveState State);

private:
	/** Server: point the weapon at a location and pull the trigger. */
	void FirePrimaryAt(const FVector& AimLocation);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USpringArmComponent> SpringArm;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UCameraComponent> Camera;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOCharacterRigComponent> Rig;

	/** WeaponModule weapon. Native subobject so every player is armed without BP wiring; it
	 *  self-registers its UWeaponAttributeSet onto the ASC in its own BeginPlay. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UWeaponComponent> WeaponComp;

	/**
	 * Muzzle point tagged "ProjectileSpawn". WeaponModule's BP_ShootAbility reads
	 * GetComponentsByTag("ProjectileSpawn")[0]->GetWorldLocation() as the spawn origin; RTS units
	 * carry such a component and a plain player would not, so the BP hit an empty array ("Accessed
	 * None"). Providing it here fixes that AND gives projectiles a sensible muzzle. (No BP change.)
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USceneComponent> ProjectileSpawnPoint;

	/** XP/level progression component (kill credit + level-up stat gains). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Progression", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOProgressionComponent> Progression;

	/** Inventory + equipment component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Inventory", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOInventoryComponent> Inventory;

	/** Persistence driver (server-side load/autosave/save-on-logout). */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Persistence", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOPersistenceComponent> Persistence;

	/** Quest log component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Quest", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOQuestComponent> Quests;

	/** Talent tree component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Talents", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOTalentComponent> Talents;

	/** Party component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Party", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOPartyComponent> Party;

	/** Duel component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Duel", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMODuelComponent> Duel;

	/** Achievements + titles component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Achievements", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOAchievementComponent> Achievements;

	/** Guild component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Guild", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOGuildComponent> Guild;

	/** Trade component. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Trade", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOTradeComponent> Trade;
};
