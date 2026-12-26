// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/MMOGameplayAbility.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Status/MMOStatusComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Combat/MMODuelComponent.h"
#include "Instances/MMOInstance.h"
#include "Progression/MMOProgressionComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"
#include "AbilitySystemComponent.h"
#include "AbilitySystemInterface.h"
#include "GameplayEffect.h"
#include "EngineUtils.h"
#include "MMOLog.h"

UMMOGameplayAbility::UMMOGameplayAbility()
{
	// Player abilities are instanced per activation so per-cast state (target snapshot) is safe.
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	// Server executes, result replicates — no client-side prediction for damage/heal (authority-only).
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	UseAbilityQue = false;
	bStopMovementOnActivation = false; // an MMO caster keeps moving; abilities are instant
}

AMMOPlayerCharacter* UMMOGameplayAbility::GetMMOCaster(const FGameplayAbilityActorInfo* ActorInfo) const
{
	return ActorInfo ? Cast<AMMOPlayerCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
}

AActor* UMMOGameplayAbility::GetTargetActor(const FGameplayAbilityActorInfo* ActorInfo) const
{
	const AMMOPlayerCharacter* Caster = GetMMOCaster(ActorInfo);
	return Caster ? Caster->GetCurrentTarget() : nullptr;
}

bool UMMOGameplayAbility::IsHostile(const AActor* Caster, const AActor* Target)
{
	const AUnitBase* CasterUnit = Cast<AUnitBase>(Caster);
	const AUnitBase* TargetUnit = Cast<AUnitBase>(Target);
	if (!CasterUnit || !TargetUnit || !TargetUnit->Attributes)
	{
		return false;
	}
	if (TargetUnit->Attributes->GetHealth() <= 0.f)
	{
		return false;
	}
	// Duel opponents are hostile to each other even on the same team.
	if (const AMMOPlayerCharacter* CasterP = Cast<AMMOPlayerCharacter>(Caster))
	{
		if (CasterP->GetDuel() && CasterP->GetDuel()->GetOpponent() == Target)
		{
			return true;
		}
		if (const AMMOPlayerCharacter* TargetP = Cast<AMMOPlayerCharacter>(Target))
		{
			if (TargetP->IsMMODead()) { return false; }
			const AMMOInstance* Instance = CasterP->GetInstance();
			if (Instance && Instance == TargetP->GetInstance() && Instance->AreFoes(*CasterP, *TargetP)) { return true; }
		}
	}
	return TargetUnit->TeamId != CasterUnit->TeamId;
}

bool UMMOGameplayAbility::IsInRange(const AActor* Caster, const AActor* Target, float MaxRange)
{
	if (!Caster || !Target)
	{
		return false;
	}
	if (MaxRange <= 0.f)
	{
		return true;
	}
	return FVector::Dist(Caster->GetActorLocation(), Target->GetActorLocation()) <= MaxRange;
}

void UMMOGameplayAbility::ApplyEffectDamage(AActor* Target, float SignedAmount, AActor* Instigator)
{
	if (!Target || FMath::IsNearlyZero(SignedAmount))
	{
		return;
	}
	if (!Target->HasAuthority())
	{
		return;
	}

	IAbilitySystemInterface* ASI = Cast<IAbilitySystemInterface>(Target);
	UAbilitySystemComponent* TargetASC = ASI ? ASI->GetAbilitySystemComponent() : nullptr;
	if (!TargetASC)
	{
		return;
	}

	// Strength talent scales the caster's OUTGOING damage (not heals).
	if (SignedAmount < 0.f)
	{
		if (const AMMOPlayerCharacter* Caster = Cast<AMMOPlayerCharacter>(Instigator))
		{
			if (const UMMOTalentComponent* Tal = Caster->GetTalents())
			{
				SignedAmount *= Tal->GetAbilityDamageMultiplier();
			}
			SignedAmount *= 1.f + Caster->GetRaceTrait(EMMORaceTrait::Damage);
			if (UMMOProgressionComponent* Prog = Caster->GetProgression())
			{
				Prog->MarkEngaged(Cast<AUnitBase>(Target)); // before the damage, it may kill
			}
		}
		if (const UMMOStatusComponent* Own = UMMOStatusComponent::Find(Instigator)) { SignedAmount *= Own->GetDamageDealtFactor(); }
		if (const UMMOStatusComponent* Theirs = UMMOStatusComponent::Find(Target)) { SignedAmount *= Theirs->GetDamageTakenFactor(); }
	}
	else if (const UMMOStatusComponent* Theirs = UMMOStatusComponent::Find(Target)) { SignedAmount *= Theirs->GetHealingFactor(); }
	if (const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Target))
	{
		SignedAmount *= SignedAmount < 0.f ? 1.f - Player->GetRaceTrait(EMMORaceTrait::DamageTaken) : 1.f + Player->GetRaceTrait(EMMORaceTrait::Healing);
	}

	// EffectDamage is RTSUnitTemplate's damage meta-attribute: negative magnitude damages, positive
	// heals (AttributeSetBase::PostGameplayEffectExecute). One instant GE routes through the whole
	// RTS/Mass reaction (health bar, death state) with no extra plumbing.
	UGameplayEffect* GE = NewObject<UGameplayEffect>();
	GE->DurationPolicy = EGameplayEffectDurationType::Instant;

	FGameplayModifierInfo Mod;
	Mod.Attribute = UAttributeSetBase::GetEffectDamageAttribute();
	Mod.ModifierOp = EGameplayModOp::Additive;
	Mod.ModifierMagnitude = FScalableFloat(SignedAmount);
	GE->Modifiers.Add(Mod);

	FGameplayEffectContextHandle Ctx = TargetASC->MakeEffectContext();
	Ctx.AddInstigator(Instigator, Instigator);
	const AUnitBase* Unit = Cast<AUnitBase>(Target);
	const float Before = Unit && Unit->Attributes ? Unit->Attributes->GetHealth() : 0.f;
	TargetASC->ApplyGameplayEffectToSelf(GE, 1.f, Ctx);
	if (UMMOStatusComponent* Status = Unit && Unit->Attributes ? UMMOStatusComponent::Find(Target) : nullptr) { Status->NoteDamage(Before - Unit->Attributes->GetHealth()); }
}

bool UMMOGameplayAbility::CheckEnemy(const AMMOPlayerCharacter& Caster, const AActor* Target, float MaxRange, FText& OutWhy)
{
	if (!Target || !IsHostile(&Caster, Target)) { OutWhy = NSLOCTEXT("MMO", "NoEnemy", "No enemy selected"); return false; }
	if (!IsInRange(&Caster, Target, MaxRange)) { OutWhy = NSLOCTEXT("MMO", "TooFar", "Target is too far away"); return false; }
	return true;
}

float UMMOGameplayAbility::Launch(AMMOPlayerCharacter& Caster, AActor* Target, const FVector& Location) const
{
	const float Flight = FlightSpeed > 0.f ? float(FVector::Dist(Caster.GetActorLocation(), Location)) / FlightSpeed : 0.f;
	Caster.ShowAbility(GetClass(), Target, Location, Flight);
	return HitDelay + Flight;
}

void UMMOGameplayAbility::ApplyDamageAfter(AActor* Target, float Damage, AActor* Instigator, float Seconds)
{
	if (!Target || !Instigator) { return; }
	if (Seconds <= 0.f) { ApplyEffectDamage(Target, -Damage, Instigator); return; }
	FTimerHandle Handle;
	Instigator->GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(Instigator, [Target = TWeakObjectPtr<AActor>(Target), Damage, Instigator]()
	{
		if (Target.IsValid() && IsHostile(Instigator, Target.Get())) { ApplyEffectDamage(Target.Get(), -Damage, Instigator); }
	}), Seconds, false);
}

void UMMOGameplayAbility::GatherHostilesInRadius(const UObject* WorldContext, const AActor* Caster,
	const FVector& Center, float Radius, TArray<AActor*>& OutTargets)
{
	OutTargets.Reset();
	const UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World || Radius <= 0.f)
	{
		return;
	}
	const float RadiusSq = Radius * Radius;
	for (TActorIterator<AUnitBase> It(World); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!Unit || Unit == Caster)
		{
			continue;
		}
		if (!IsHostile(Caster, Unit))
		{
			continue;
		}
		if (FVector::DistSquared(Center, Unit->GetActorLocation()) <= RadiusSq)
		{
			OutTargets.Add(Unit);
		}
	}
}
