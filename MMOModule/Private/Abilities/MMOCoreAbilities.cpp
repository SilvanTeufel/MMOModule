// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/MMOCoreAbilities.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"
#include "UI/MMOIcons.h"
#include "UObject/ConstructorHelpers.h"
#include "Visual/MMOEffects.h"

/** Looks are content. A Blueprint of the ability can point to another one. */
#define MMO_DEFAULT_VISUAL(Name) \
	{ static ConstructorHelpers::FObjectFinder<UMMOAbilityVisual> Found(TEXT("/MMOModule/MMOModule/Effects/Abilities/" Name "." Name)); \
	Visual = Found.Object; }

// ---- 1: projectile ----------------------------------------------------------------------------

UMMOProjectileAbility::UMMOProjectileAbility()
{
	CooldownSeconds = 0.8f;
	ManaCost = 10.f;
	HitDelay = 0.2f;
	FlightSpeed = 2600.f;
	DisplayName = NSLOCTEXT("MMO", "Ability_Projectile", "Projektil");
	Description = NSLOCTEXT("MMO", "Ability_Projectile_Desc", "Schleudert ein Geschoss auf das Ziel.");
	Symbol = uint8(EMMOIcon::Bolt);
	SymbolColor = FLinearColor(1.f, 0.42f, 0.08f);
	MMO_DEFAULT_VISUAL("DA_MMO_Ability_Projectile");
}

void UMMOProjectileAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	AActor* Target = GetTargetActor(ActorInfo);
	FText Unused;
	if (Caster && CanUse(*Caster, Target, Unused))
	{
		ApplyDamageAfter(Target, Damage, Caster, Launch(*Caster, Target, Target->GetActorLocation()));
	}
	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

// ---- 5: heavy shot ----------------------------------------------------------------------------

UMMOHeavyShotAbility::UMMOHeavyShotAbility()
{
	Damage = 150.f;
	CooldownSeconds = 8.f;
	ManaCost = 40.f;
	CastTime = 2.f;
	HitDelay = 0.12f;
	FlightSpeed = 3400.f;
	DisplayName = NSLOCTEXT("MMO", "Ability_HeavyShot", "Schwerer Schuss");
	Description = NSLOCTEXT("MMO", "Ability_HeavyShot_Desc", "Nach langem Zielen ein Treffer mit großer Wucht.");
	Symbol = uint8(EMMOIcon::HeavyShot);
	SymbolColor = FLinearColor(0.35f, 0.6f, 1.f);
	MMO_DEFAULT_VISUAL("DA_MMO_Ability_HeavyShot");
}

// ---- 2: melee ---------------------------------------------------------------------------------

UMMOMeleeAbility::UMMOMeleeAbility()
{
	CooldownSeconds = 1.2f;
	Damage = 70.f;
	ManaCost = 5.f;
	HitDelay = 0.3f;
	DisplayName = NSLOCTEXT("MMO", "Ability_Melee", "Nahkampf");
	Description = NSLOCTEXT("MMO", "Ability_Melee_Desc", "Ein kräftiger Hieb aus nächster Nähe.");
	Symbol = uint8(EMMOIcon::Slash);
	SymbolColor = FLinearColor(0.95f, 0.2f, 0.12f);
	MMO_DEFAULT_VISUAL("DA_MMO_Ability_Melee");
}

void UMMOMeleeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	AActor* Target = GetTargetActor(ActorInfo);
	FText Unused;
	if (Caster && CanUse(*Caster, Target, Unused))
	{
		ApplyDamageAfter(Target, Damage, Caster, Launch(*Caster, Target, Target->GetActorLocation()));
	}
	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

// ---- 3: area ----------------------------------------------------------------------------------

UMMOAoeAbility::UMMOAoeAbility()
{
	CooldownSeconds = 3.f;
	Damage = 35.f;
	ManaCost = 25.f;
	HitDelay = 0.4f;
	DisplayName = NSLOCTEXT("MMO", "Ability_AOE", "Flächenschlag");
	Description = NSLOCTEXT("MMO", "Ability_AOE_Desc", "Trifft alle Gegner rund um das Ziel, ohne Ziel rund um dich.");
	Symbol = uint8(EMMOIcon::Shockwave);
	SymbolColor = FLinearColor(1.f, 0.62f, 0.1f);
	MMO_DEFAULT_VISUAL("DA_MMO_Ability_Aoe");
}

void UMMOAoeAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo))
	{
		AActor* Target = GetTargetActor(ActorInfo);
		AActor* Middle = Target && IsHostile(Caster, Target) && IsInRange(Caster, Target, MaxRange) ? Target : Caster;
		const FVector Center = Middle->GetActorLocation();
		const float Seconds = Launch(*Caster, Middle, Center);
		// Who stands there when it goes off counts, not who stood there when the key was pressed.
		FTimerHandle Timer;
		Caster->GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateWeakLambda(Caster, [Caster, Center, Radius = Radius, Damage = Damage]()
		{
			TArray<AActor*> Hits;
			GatherHostilesInRadius(Caster, Caster, Center, Radius, Hits);
			for (AActor* Hit : Hits) { ApplyEffectDamage(Hit, -Damage, Caster); }
		}), FMath::Max(0.01f, Seconds), false);
	}
	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}

// ---- 4: heal ----------------------------------------------------------------------------------

UMMOHealAbility::UMMOHealAbility()
{
	CooldownSeconds = 5.f;
	ManaCost = 30.f;
	CastTime = 1.5f;
	DisplayName = NSLOCTEXT("MMO", "Ability_Heal", "Heilung");
	Description = NSLOCTEXT("MMO", "Ability_Heal_Desc", "Heilt ein befreundetes Ziel, sonst dich selbst.");
	Symbol = uint8(EMMOIcon::Heal);
	SymbolColor = FLinearColor(0.25f, 0.9f, 0.35f);
	MMO_DEFAULT_VISUAL("DA_MMO_Ability_Heal");
}

void UMMOHealAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
	if (AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo))
	{
		AActor* Target = GetTargetActor(ActorInfo);
		const AUnitBase* Unit = Cast<AUnitBase>(Target);
		const bool bFriend = Unit && !IsHostile(Caster, Target) && Unit->Attributes && Unit->Attributes->GetHealth() > 0.f && IsInRange(Caster, Target, MaxRange);
		AActor* Healed = bFriend ? Target : Caster;
		Launch(*Caster, Healed, Healed->GetActorLocation());
		ApplyEffectDamage(Healed, HealAmount, Caster);
	}
	EndAbility(Handle, ActorInfo, ActivationInfo, true, false);
}
