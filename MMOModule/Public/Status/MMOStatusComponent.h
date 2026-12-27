// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "Status/MMOStatusTypes.h"
#include "MMOStatusComponent.generated.h"

class AUnitBase;

/**
 * Crowd control, damage and healing over time, shields and the like, for players and mobs.
 *
 * Players own one from the start. A mob gets one the first time something is put on it, so a zone full of mobs pays
 * nothing. The server decides; everybody else receives a short list to draw icons, effects and poses from. The owning
 * client also reads its own speed from it, so that a root or a slow is predicted and does not rubber-band.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOStatusComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOStatusComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	UFUNCTION(BlueprintPure, Category = "MMO|Status")
	static UMMOStatusComponent* Find(const AActor* Unit);
	/** Server. */
	static UMMOStatusComponent* FindOrAdd(AActor* Unit);

	/** Server: put a status on a unit. Returns false if it is dead, immune, or not a unit. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Status")
	static bool Apply(AActor* Unit, const FMMOStatusApply& Status, AActor* Instigator);

	/** Server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Status")
	void Remove(EMMOStatus Type);
	/** Server: everything harmful, or everything at all. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Status")
	void Clear(bool bOnlyHarmful = false);

	/** Server: push a unit away along the ground. Walls stop it. Players are moved at once and glide on the screen. */
	static void Push(AActor* Unit, const FVector& Direction, float Distance);

	UFUNCTION(BlueprintPure, Category = "MMO|Status") bool Has(EMMOStatus Type) const;
	/** Stunned or asleep. */
	UFUNCTION(BlueprintPure, Category = "MMO|Status") bool IsIncapacitated() const { return Has(EMMOStatus::Stun) || Has(EMMOStatus::Sleep); }
	/** 0 while the unit cannot walk. */
	UFUNCTION(BlueprintPure, Category = "MMO|Status") float GetSpeedFactor() const;
	UFUNCTION(BlueprintPure, Category = "MMO|Status") float GetDamageDealtFactor() const { return (1.f + MagnitudeOf(EMMOStatus::Might)) * (1.f - FMath::Min(0.8f, MagnitudeOf(EMMOStatus::Feeble))); }
	UFUNCTION(BlueprintPure, Category = "MMO|Status") float GetDamageTakenFactor() const { return (1.f + MagnitudeOf(EMMOStatus::Weak)) * (1.f - FMath::Min(0.8f, MagnitudeOf(EMMOStatus::Guard))); }
	UFUNCTION(BlueprintPure, Category = "MMO|Status") float GetHealingFactor() const { return 1.f - FMath::Min(0.95f, MagnitudeOf(EMMOStatus::Wound)); }
	/** Above 1 everything is ready sooner. */
	UFUNCTION(BlueprintPure, Category = "MMO|Status") float GetHasteFactor() const { return 1.f + MagnitudeOf(EMMOStatus::Haste); }

	/** Server: health that went through UMMOGameplayAbility, where the factors above are applied already. */
	void NoteDamage(float Amount) { Counted += Amount; }

	/** Server: helpful statuses with more than a minute left, for savegames. */
	void SaveLong(TArray<FMMOSavedStatus>& Out) const;
	void RestoreLong(const TArray<FMMOSavedStatus>& In);

	/** Statuses that last longer count as buffs for the day: they stand beside the short ones of the same kind. */
	static constexpr float LongSeconds = 120.f;

	const UMMOStatusVisuals* GetVisuals() const { return Visuals; }
	/** For drawing, on every machine. */
	const TArray<FMMOStatusView>& GetShown() const { return Shown; }
	/** Seconds left, by the server's clock. */
	float GetRemaining(const FMMOStatusView& View) const;

	/** Units that nothing can stun, root, slow or put to sleep. Set it on a boss, on a component placed in its Blueprint. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Status") bool bImmuneToControl = false;

	/**
	 * Players: the second control effect of the same kind within this many seconds lasts half as long, the third a
	 * quarter, and then none works until the time is over. 0 switches that off.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Status", meta = (ClampMin = "0", Units = "s")) float DiminishingSeconds = 18.f;

private:
	struct FActive
	{
		EMMOStatus Type;
		TWeakObjectPtr<AActor> Instigator;
		float Magnitude = 0.f;
		float EndTime = 0.f, Duration = 0.f, NextTick = 0.f;
		int32 Stacks = 1;
		bool bLong = false;
		/** An asset, kept by the ability it belongs to. */
		TWeakObjectPtr<UMMOAbilityVisual> Visual;
	};
	/** Server only. */
	TArray<FActive> Active;

	UPROPERTY(ReplicatedUsing = OnRep_Shown) TArray<FMMOStatusView> Shown;
	UPROPERTY(Transient) TObjectPtr<UMMOStatusVisuals> Visuals;

	UFUNCTION() void OnRep_Shown();

	bool Add(const FMMOStatusApply& Status, AActor* Instigator);
	void Finish(int32 Index);
	/** Rebuilds Shown from Active and applies whatever changed. */
	void Publish();
	void ApplyControl();
	void ApplySpeed();
	/** Maximum health of players, and the strength of mobs, whose blows RTSUnitTemplate deals. */
	void ApplyStrength();
	void ApplyShield(float Amount);
	void WatchHealth();
	void StepPush(float DeltaTime);
	void UpdateVisuals();
	float MagnitudeOf(EMMOStatus Type) const;
	float Now() const;
	AUnitBase* GetUnit() const;

	bool bStopsMoving = false, bStopsFighting = false, bCouldMove = true, bCouldAttack = true;
	bool bSpeedChanged = false;
	float BaseRunSpeed = 0.f, BaseMaxShield = 0.f;
	float LastHealth = 0.f, Counted = 0.f;
	float VigorBonus = 0.f, BaseAttackDamage = 0.f;
	bool bStrengthChanged = false;
	FVector PushVelocity = FVector::ZeroVector;
	float PushSeconds = 0.f;

	struct FFatigue { int32 Count = 0; float Until = 0.f; };
	TMap<EMMOStatus, FFatigue> Fatigue;
	TSet<EMMOStatus> VisibleEffects;
	/** End of the last one an effect was shown for. */
	TMap<EMMOStatus, float> Announced;
};
