// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Characters/Unit/UnitBase.h"
#include "Core/MMOTypes.h"
#include "Core/MMOVRPoseState.h"
#include "Net/MMONetTypes.h"
#include "Mass/MMOMovementFragments.h"
#include "Animation/MMOAnimInstance.h"
#include "Classes/MMOClassTypes.h"
#include "Characters/MMOAppearance.h"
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

/** What a spell looks like with the talents of its caster. */
USTRUCT()
struct FMMOSpellLook
{
	GENERATED_BODY()
	UPROPERTY() float Radius = 0.f;
	UPROPERTY() float Range = 0.f;
	UPROPERTY() uint8 Angle = 0; // in steps of two degrees
	UPROPERTY() uint8 Shots = 1;
	UPROPERTY() uint8 Pulses = 1;
};

/** Somebody a mob is angry at. */
USTRUCT(BlueprintType)
struct FMMOThreatLine
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category = "MMO") TObjectPtr<class AMMOPlayerCharacter> Player;
	/** Of the threat of the one who is attacked, in percent. */
	UPROPERTY(BlueprintReadOnly, Category = "MMO") uint8 Percent = 0;
	UPROPERTY(BlueprintReadOnly, Category = "MMO") bool bVictim = false;
	bool operator==(const FMMOThreatLine& Other) const { return Player == Other.Player && Percent == Other.Percent && bVictim == Other.bVictim; }
};

/** One slot of the action bar as the interface draws it. */
struct FMMOSlotInfo
{
	FText Name;
	class UTexture2D* Icon = nullptr;
	uint8 Symbol = 0;
	FLinearColor Color = FLinearColor::White;
	float ManaCost = 0.f, Cooldown = 0.f, CastTime = 0.f;
	/** How many are left, for things that are used up. -1 = not one of them. */
	int32 Count = -1;
	/** Missiles that circle the player and are fired by the next use. */
	int32 Charges = 0;
};

/** What the cast bar shows: a spell, a scroll, a meal or something being made. */
struct FMMOCastView
{
	FText Name;
	class UTexture2D* Icon = nullptr;
	FLinearColor Color = FLinearColor::White;
	float Progress = 0.f, SecondsLeft = 0.f;
};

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

	/** Stuns, roots, damage over time, shields. */
	class UMMOStatusComponent* GetStatus() const { return Status; }

	/** Class, talents and spells, depending on the weapon. */
	class UMMOClassComponent* GetClasses() const { return Classes; }
	class UMMOOrbComponent* GetOrbs() const { return Orbs; }

	/** Arena ratings and queue. */
	class UMMOArenaComponent* GetArena() const { return Arena; }
	/** Notices on the board of the inn. */
	class UMMOGroupFinderComponent* GetGroupFinder() const { return GroupFinder; }
	/** Potions, food and elixirs. */
	class UMMOSupplyComponent* GetSupplies() const { return Supplies; }
	class UMMOProfessionComponent* GetProfessions() const { return Professions; }
	class UMMOAuctionComponent* GetAuction() const { return Auction; }
	/** Of the character, or of the actor while there is none. */
	FString GetShownName() const;
	/** The server's clock, on every machine. */
	float GetSyncedTimeSeconds() const;
	/** Server time of the last blow given or taken. Only the server knows it. */
	float GetLastFightTime() const { return LastFightTime; }
	void MarkFight() { LastFightTime = GetSyncedTimeSeconds(); }
	/** While both hands are needed for something else. */
	void SetWeaponPutAway(bool bAway);

	/** The dungeon or arena this player is in, or null in the open world. Known to everybody. */
	class AMMOInstance* GetInstance() const { return Instance; }
	int32 GetInstanceTeam() const { return InstanceTeam; }
	/** Server: where the way out leads. */
	const FTransform& GetReturnTransform() const { return ReturnTransform; }
	/** Server, by AMMOInstance. */
	void SetInstance(class AMMOInstance* NewInstance, int32 Team, const FTransform& Return);
	/** Server: whatever they ride, they get off. */
	void DismountToAct();
	/** Server: ends a death at once, at this place. */
	void ReviveAt(const FTransform& Where);

	/** Every machine: the list of statuses has changed. */
	void OnStatusChanged();

	/** Cannot walk: rooted, stunned, asleep, or just climbing onto a mount. */
	UFUNCTION(BlueprintPure, Category = "MMO|Status") bool IsRooted() const;
	/** Stunned or asleep. */
	UFUNCTION(BlueprintPure, Category = "MMO|Status") bool IsIncapacitated() const;

	/** Server: move there at once. Within a few metres everybody sees it as a dash. */
	void DashTo(const FVector& Location);

	// ---- Mounts and interaction --------------------------------------------------------------

	/** What this player rides, or null. */
	UFUNCTION(BlueprintPure, Category = "MMO|Mount")
	class AMMOMount* GetMount() const { return Mount; }

	/** Walks up to the mount and climbs. Until that is over the mount stays where it is and nobody can move. */
	bool IsClimbing() const;
	/** For the animation: 0 to 1 while climbing (1 = sits), below 0 while still walking up to the mount. */
	float GetClimbProgress() const;
	/** How far the picture trails behind the movement after a teleport or a correction. */
	FVector GetShownLag() const;

	/** Rides along without steering. */
	UFUNCTION(BlueprintPure, Category = "MMO|Mount")
	bool IsPassenger() const;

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

	/** Server: everybody near sees a spell of a class go off. */
	void ShowSpell(int32 Class, int32 Index, const TArray<AActor*>& Targets, const FVector& Location, const struct FMMOSpell& Spell);

	/** Lost ones do not matter. Radius, angle and pulses are sent along because others do not know this player's talents. */
	UFUNCTION(NetMulticast, Unreliable)
	void Multicast_Spell(uint8 Class, uint8 Index, EMMOAbilityEvent Event, const TArray<AActor*>& Targets, FVector_NetQuantize Location, float Seconds, FMMOSpellLook Look);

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

	/** That of the chosen body, else CrowdLook. */
	class UMMOCrowdLook* GetCrowdLook() const;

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

	/** The camera usually looks down this much from behind the shoulder. That counts as straight ahead. */
	static constexpr float NeutralViewPitch = -14.f;
	/** Where the camera looks, with NeutralViewPitch taken out. On the owner and on the server exact, elsewhere roughly. */
	FRotator GetAim() const;
	FVector GetAimDirection() const { return GetAim().Vector(); }
	/** The same, relative to the body: yaw to the right, pitch upwards. For the head. */
	FRotator GetLook() const;

	// ---- Action-bar queries (for the HUD) ----------------------------------------------------

	UFUNCTION(BlueprintPure, Category = "MMO|Combat")
	int32 GetAbilityCount(int32 Bar = 0) const;

	/** Attacks, buffs, and what is used up. */
	static constexpr int32 NumBars = 3;

	/** Defaults of the ability on this slot, or null. Null as well while a class fills the bar. */
	const class UMMOGameplayAbility* GetAbilityInfo(int32 Slot) const;
	/** The spell on this slot with all talents, or null without a class. */
	const FMMOSpell* GetSpellInfo(int32 Slot) const;

	/** Server: None is nobody in particular, as tall as a human and without traits. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Classes") void SetRace(FName Id);
	const struct FMMORace* GetRace() const;
	/** What the race adds of this, for the weapon in the hands. */
	float GetRaceTrait(enum class EMMORaceTrait Trait) const;
	/** Server: what the player chose in the character creator. Whatever does not exist becomes something that does. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Appearance") void SetAppearance(const FMMOAppearance& Wanted);
	UFUNCTION(BlueprintPure, Category = "MMO|Appearance") const FMMOAppearance& GetAppearance() const { return Appearance; }
	/** Every machine: puts the body, the hair and the colours on. */
	void RefreshAppearance();

	/** The owner only: who is on the list of the selected mob, the angriest first. */
	const TArray<FMMOThreatLine>& GetTargetThreat() const { return TargetThreat; }

	/** Server: the next automatic attack must not cut the movement of the arms short. */
	void HoldBackAutoAttack(float Seconds = 0.8f);

	/** Of the body, see FMMORace::Scale and FMMOAppearance::Height. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") float GetBodyScale() const;
	/** From the middle of the pawn up to a place on the body that is so far above it in a human. */
	float ScaleHeight(float Height) const { const float Half = GetSimpleCollisionHalfHeight(); return (Height + Half) * GetBodyScale() - Half; }
	/** Everything the interface needs to draw a slot, wherever its ability comes from. */
	bool GetSlotInfo(int32 Slot, FMMOSlotInfo& Out) const;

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

	/** False while nothing takes time. */
	bool GetCastView(FMMOCastView& Out) const;
	/** Server: something of the supplies that takes time. It ends in UMMOSupplyComponent::FinishCast. */
	void BeginSupplyCast(int32 Slot, float Seconds);
	void StopSupplyCast();
	/** Where the player starts in this zone. */
	FTransform FindHome() const;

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

	/** Mana restored per second in a fight. Food, drinks and potions give much more. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Stats")
	float ManaRegenPerSecond = 2.f;

	/** So many times as much, six seconds after the last fight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Stats", meta = (ClampMin = "0"))
	float ManaRegenAtRest = 2.f;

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

	/** Class whose spell is being cast, or -1 for the ability bar. */
	UPROPERTY(Replicated)
	int32 ActiveCastClass = -1;

	/** Server: the enemy selected when the cast began. */
	TWeakObjectPtr<AActor> CastTarget;

	/** Where the cooldown of a slot is kept: the bar first, then five for every class. */
	int32 CooldownIndex(int32 Class, int32 Slot) const;
	/** Server: cooldowns, mana and the global cooldown. */
	bool IsReady(int32 Index, float ManaCost, bool bGCD);
	void PayFor(int32 Index, float ManaCost, float Cooldown, bool bGCD);

	/** Fire the finished cast's effect (server). */
	void CompleteCast();

	/** Abort any in-progress cast (server) — on death, or a new activation. */
	void InterruptCast();

	/** Synced time base shared by server (write) and clients (read) — GameState server time. */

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
	void DropDeadTag(bool bExpected);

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
	bool bStandingKnown = false;
	double MountedSince = 0.0;

	/** Getting on and off: where the body and the pawn were when it began, and how long the way to the mount takes. */
	FTransform BodyFrom;
	FVector PawnFrom = FVector::ZeroVector;
	float ApproachSeconds = 0.f;
	/** Gets on from the side opposite to the one for stepping off. */
	bool bBoardsMirrored = false;
	FVector GetBoardingPoint() const;
	bool bClimbs = false, bClimbShown = false;
	double SteppedOffAt = -1.0;
	void UpdateClimb();
	/**
	 * The height a pawn walks at comes from the navmesh, and that lies up to a hand's breadth above the ground. Only the
	 * body that is shown goes down to what is really there; the pawn stays where client and server agree it is.
	 */
	void StandOnGround(float DeltaSeconds);
	float ShownDrop = 0.f, WantedDrop = 0.f;
	FVector DropFrom = FVector(UE_BIG_NUMBER);

	/** Writes walking or riding speeds into the movement simulation. Retried until the Mass entity exists. */
	void RefreshMoveParams();
	/** Number in UMMOClassSet::Races + 1. */
	UPROPERTY(ReplicatedUsing = OnRep_Race) uint8 Race = 0;
	UFUNCTION() void OnRep_Race();
	UPROPERTY(ReplicatedUsing = OnRep_Appearance) FMMOAppearance Appearance;
	UFUNCTION() void OnRep_Appearance();
	UPROPERTY(Replicated) TArray<FMMOThreatLine> TargetThreat;
	float ThreatTimer = 0.f;
	void UpdateThreat(float DeltaSeconds);
	/** As the Blueprint has it. */
	FVector HumanScale = FVector::ZeroVector;

	/** Server: attacks are made on foot. */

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
	/** Head and hands relative to the actor. Only meaningful in VR. */
	const FMMOVRPoseState& GetVRPose() const { return VRPose; }
	/** Owner: called by the VR rig every frame. Sent on 15 times a second. */
	void SetVRPose(const FMMOVRPoseState& Pose);

protected:
	UFUNCTION()
	void OnRep_VRPose();

	/** The dungeon or arena this player is in, and where they came from. */
	UPROPERTY(Replicated) TObjectPtr<class AMMOInstance> Instance;
	UPROPERTY(Replicated) uint8 InstanceTeam = 0;
	FTransform ReturnTransform;

	UFUNCTION(Server, Unreliable) void Server_SetVRPose(const FMMOVRPoseState& Pose);
	double VRPoseSentAt = 0.0;
	UPROPERTY(Transient) TObjectPtr<UActorComponent> VRRig;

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

	UFUNCTION(Server, Reliable)
	void Server_SetViewMode(EMMOViewMode NewMode);

	/** Server-authoritative weapon fire. AimLocation is the world point the shot is directed at. */
	UFUNCTION(Server, Reliable)
	void Server_FirePrimary(FVector_NetQuantize AimLocation);

	/** Server-authoritative ability-bar activation. */
	UFUNCTION(Server, Reliable)
	void Server_ActivateAbilitySlot(int32 Slot, uint16 AimYaw, uint16 AimPitch);

	UFUNCTION(Server, Unreliable) void Server_SetLook(FMMOLook NewLook);
	/** For everybody but the owner, who has a camera. */
	UPROPERTY(Replicated) FMMOLook ViewLook;
	FMMOLook LookSent;
	double LookSentAt = 0.0;
	/** Server: where the camera looked when the key was pressed, and how long that is still the truth. */
	FRotator PressedAim = FRotator::ZeroRotator;
	double PressedUntil = 0.0;
	void UpdateLook();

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

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOStatusComponent> Status;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UMMOClassComponent> Classes;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<class UMMOArenaComponent> Arena;
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<class UMMOGroupFinderComponent> GroupFinder;
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<class UMMOSupplyComponent> Supplies;
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<class UMMOOrbComponent> Orbs;
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<class UMMOProfessionComponent> Professions;
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<class UMMOAuctionComponent> Auction;

	void GatherPublicComponents();
	static constexpr int32 NumQuietComponents = 10;
	double ShownUntil[NumQuietComponents] = {};
	uint64 PublicFrame = MAX_uint64;
	TArray<UActorComponent*, TInlineAllocator<24>> PublicComponents; // used in the frame that gathers it
	float LastFightTime = -100.f;

	/** Blows of the same kind in a row look different. Every client counts for itself. */
	class UAnimMontage* NextMontage(const class UMMOAbilityVisual& Visual, EMMOWeaponStyle Style);
	TWeakObjectPtr<const UMMOAbilityVisual> ComboOf;
	double ComboTime = -100.0;
	int32 ComboStep = 0;
	/** Got off an animal, not out of a carriage. */
	bool bLeftSaddle = false;

	/** Whoever wears no weapon holds the one of the WeaponModule. Off: bare hands, which cast spells. */
	UPROPERTY(EditAnywhere, Category = "MMO|Combat", meta = (AllowPrivateAccess = "true"))
	bool bUnarmedHoldsModuleWeapon = false;

	/** Server. */
	void ActivateSpell(int32 Class, int32 Slot);
	void BeginCast(int32 Class, int32 Slot, float Seconds);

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
