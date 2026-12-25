// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/MMOCoreAbilities.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Actors/Projectile.h"
#include "GAS/AttributeSetBase.h"
#include "UObject/ConstructorHelpers.h"
#include "MMOLog.h"

// ---------------------------------------------------------------------------------------------
// Projectile (key 1)
// ---------------------------------------------------------------------------------------------
UMMOProjectileAbility::UMMOProjectileAbility()
{
	CooldownSeconds = 0.8f;

	// Default visual projectile (referencing RTSUnitTemplate content is allowed). If it fails to
	// resolve, ProjectileClass stays null and the ability is a clean hitscan — damage still lands.
	static ConstructorHelpers::FClassFinder<AProjectile> ProjBP(
		TEXT("/RTSUnitTemplate/RTSUnitTemplate/Blueprints/Actors/Projectile/BP_Projectile_4"));
	if (ProjBP.Succeeded())
	{
		ProjectileClass = ProjBP.Class;
	}
	DisplayName = NSLOCTEXT("MMO", "Ability_Projectile", "Projektil");
	ManaCost = 10.f;
}

void UMMOProjectileAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	AActor* Target = GetTargetActor(ActorInfo);

	if (Caster && Target && IsHostile(Caster, Target) && IsInRange(Caster, Target, MaxRange))
	{
		const FVector Aim = Target->GetActorLocation();

		// Cosmetic/real projectile (visual). Damage is applied directly below so it is deterministic.
		if (ProjectileClass)
		{
			SpawnProjectileFromClass(Aim, Caster, ProjectileClass, /*MaxPierced*/1, /*Count*/1,
				/*Spread*/0.f, /*BounceNext*/false, /*BounceBack*/false, /*ZOffset*/60.f, /*Scale*/1.f);
		}

		ApplyEffectDamage(Target, -Damage, Caster);
		UE_LOG(LogMMO, Verbose, TEXT("%s projectile -> %s for %.0f"), *Caster->GetName(), *Target->GetName(), Damage);
	}

	EndAbility(Handle, ActorInfo, ActivationInfo, /*bReplicateEnd*/true, /*bWasCancelled*/false);
}

// ---------------------------------------------------------------------------------------------
// Melee (key 2)
// ---------------------------------------------------------------------------------------------
UMMOMeleeAbility::UMMOMeleeAbility()
{
	CooldownSeconds = 1.2f;
	Damage = 70.f;
	Action = EMMOAction::Melee;
	DisplayName = NSLOCTEXT("MMO", "Ability_Melee", "Nahkampf");
	ManaCost = 5.f;
}

void UMMOMeleeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	AActor* Target = GetTargetActor(ActorInfo);

	if (Caster && Target && IsHostile(Caster, Target) && IsInRange(Caster, Target, MeleeReach))
	{
		ApplyEffectDamage(Target, -Damage, Caster);
		UE_LOG(LogMMO, Verbose, TEXT("%s melee -> %s for %.0f"), *Caster->GetName(), *Target->GetName(), Damage);
	}

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

// ---------------------------------------------------------------------------------------------
// AOE (key 3)
// ---------------------------------------------------------------------------------------------
UMMOAoeAbility::UMMOAoeAbility()
{
	CooldownSeconds = 3.0f;
	Damage = 35.f;
	Action = EMMOAction::Melee;
	DisplayName = NSLOCTEXT("MMO", "Ability_AOE", "Flächenschlag");
	ManaCost = 25.f;
}

void UMMOAoeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	AActor* Target = GetTargetActor(ActorInfo);

	if (Caster)
	{
		// Centre on the target if there is a valid in-range one, else on the caster (self-centred blast).
		const bool bTargetValid = Target && IsHostile(Caster, Target) && IsInRange(Caster, Target, MaxRange);
		const FVector Center = bTargetValid ? Target->GetActorLocation() : Caster->GetActorLocation();

		TArray<AActor*> Hits;
		GatherHostilesInRadius(Caster, Caster, Center, Radius, Hits);
		for (AActor* Hit : Hits)
		{
			ApplyEffectDamage(Hit, -Damage, Caster);
		}
		UE_LOG(LogMMO, Verbose, TEXT("%s AOE at %s hit %d enemies for %.0f"),
			*Caster->GetName(), *Center.ToCompactString(), Hits.Num(), Damage);
	}

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

// ---------------------------------------------------------------------------------------------
// Heal (key 4)
// ---------------------------------------------------------------------------------------------
UMMOHealAbility::UMMOHealAbility()
{
	CooldownSeconds = 5.0f;
	Action = EMMOAction::None; // the cast itself is the gesture
	DisplayName = NSLOCTEXT("MMO", "Ability_Heal", "Heilung");
	ManaCost = 30.f;
	CastTime = 1.5f; // channelled heal — shows a cast bar
}

void UMMOHealAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	if (Caster)
	{
		// Heal a friendly (non-hostile, alive AUnitBase) target if selected and in range; otherwise self.
		AActor* Target = GetTargetActor(ActorInfo);
		const AUnitBase* TargetUnit = Cast<AUnitBase>(Target);
		const bool bFriendlyTarget = TargetUnit && !IsHostile(Caster, Target)
			&& TargetUnit->Attributes && TargetUnit->Attributes->GetHealth() > 0.f
			&& IsInRange(Caster, Target, MaxRange);

		AActor* HealTarget = bFriendlyTarget ? Target : Cast<AActor>(Caster);
		ApplyEffectDamage(HealTarget, +HealAmount, Caster); // positive EffectDamage = heal
		UE_LOG(LogMMO, Verbose, TEXT("%s heal -> %s for %.0f"), *Caster->GetName(), *HealTarget->GetName(), HealAmount);
	}

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

// ---------------------------------------------------------------------------------------------
// Heavy Shot (key 5)
// ---------------------------------------------------------------------------------------------
UMMOHeavyShotAbility::UMMOHeavyShotAbility()
{
	CooldownSeconds = 8.0f;
	DisplayName = NSLOCTEXT("MMO", "Ability_HeavyShot", "Schwerer Schuss");
	ManaCost = 40.f;
	CastTime = 2.0f; // heavy wind-up — shows a cast bar

	static ConstructorHelpers::FClassFinder<AProjectile> ProjBP(
		TEXT("/RTSUnitTemplate/RTSUnitTemplate/Blueprints/Actors/Projectile/BP_Projectile_4"));
	if (ProjBP.Succeeded())
	{
		ProjectileClass = ProjBP.Class;
	}
}

void UMMOHeavyShotAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	AActor* Target = GetTargetActor(ActorInfo);

	if (Caster && Target && IsHostile(Caster, Target) && IsInRange(Caster, Target, MaxRange))
	{
		if (ProjectileClass)
		{
			SpawnProjectileFromClass(Target->GetActorLocation(), Caster, ProjectileClass,
				1, 1, 0.f, false, false, 60.f, 1.6f); // bigger projectile
		}
		ApplyEffectDamage(Target, -Damage, Caster);
		UE_LOG(LogMMO, Verbose, TEXT("%s heavy shot -> %s for %.0f"), *Caster->GetName(), *Target->GetName(), Damage);
	}

	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}
