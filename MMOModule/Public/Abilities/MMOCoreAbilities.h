// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/MMOGameplayAbility.h"
#include "MMOCoreAbilities.generated.h"

class AProjectile;

/**
 * Key 1 — ranged projectile. Fires a real RTSUnitTemplate projectile at the tab target (or the
 * caster's forward if no target) AND applies guaranteed hitscan damage, so it lands even if the
 * projectile's own collision misses a fast-moving target. Range-gated.
 */
UCLASS()
class MMOMODULE_API UMMOProjectileAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()
public:
	UMMOProjectileAbility();

	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Damage = 45.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MaxRange = 2500.f;

	/** Cosmetic/real projectile spawned toward the target. If null, only the hitscan damage lands. */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") TSubclassOf<AProjectile> ProjectileClass;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

/** Key 2 — melee strike. Instant damage to the tab target when within melee reach. */
UCLASS()
class MMOMODULE_API UMMOMeleeAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()
public:
	UMMOMeleeAbility();

	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Damage = 40.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MeleeReach = 300.f;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

/** Key 3 — area of effect. Damages every hostile within Radius of the target (or the caster). */
UCLASS()
class MMOMODULE_API UMMOAoeAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()
public:
	UMMOAoeAbility();

	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Damage = 20.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Radius = 600.f;
	/** How far the target may be for the AOE to be cast on it (0 = unlimited). */
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MaxRange = 2500.f;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};

/** Key 4 — heal. Restores health to a friendly tab target, or to the caster if the target is not friendly. */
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

/** Key 5 — heavy shot. A slow, hard-hitting single-target nuke that punches through a shield fast. */
UCLASS()
class MMOMODULE_API UMMOHeavyShotAbility : public UMMOGameplayAbility
{
	GENERATED_BODY()
public:
	UMMOHeavyShotAbility();

	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float Damage = 150.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") float MaxRange = 2500.f;
	UPROPERTY(EditDefaultsOnly, Category = "MMO|Ability") TSubclassOf<AProjectile> ProjectileClass;

	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
};
