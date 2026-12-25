// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/MMOGameplayAbility.h"
#include "MMOCoreAbilities.generated.h"

/** A missile at the tab target. */
UCLASS()
class MMOMODULE_API UMMOProjectileAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()

public:
	UMMOProjectileAbility();
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Damage = 45.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MaxRange = 2500.f;

	virtual bool CanUse(const AMMOPlayerCharacter& Caster, const AActor* Target, FText& OutWhy) const override { return CheckEnemy(Caster, Target, MaxRange, OutWhy); }
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

/** The same with a long cast, for much more damage. */
UCLASS()
class MMOMODULE_API UMMOHeavyShotAbility : public UMMOProjectileAbility
{
	GENERATED_BODY()

public:
	UMMOHeavyShotAbility();
};

/** One strong blow at arm's length. */
UCLASS()
class MMOMODULE_API UMMOMeleeAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()

public:
	UMMOMeleeAbility();
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Damage = 40.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MeleeReach = 300.f;

	virtual bool CanUse(const AMMOPlayerCharacter& Caster, const AActor* Target, FText& OutWhy) const override { return CheckEnemy(Caster, Target, MeleeReach, OutWhy); }
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

/** Hits every enemy around the target, or around the caster if there is no target in range. */
UCLASS()
class MMOMODULE_API UMMOAoeAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()

public:
	UMMOAoeAbility();
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Damage = 20.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Radius = 600.f;
	/** Max distance to the target for the blast to centre on it. */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MaxRange = 2500.f;

	virtual float GetEffectRadius() const override { return Radius; }
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

/** Heals a friendly target, or the caster. */
UCLASS()
class MMOMODULE_API UMMOHealAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()

public:
	UMMOHealAbility();
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float HealAmount = 120.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MaxRange = 2500.f;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};
