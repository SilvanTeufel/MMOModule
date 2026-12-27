// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Abilities/MMOGameplayAbility.h"
#include "Components/PrimitiveComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Spawning/MMOThreatComponent.h"
#include "Status/MMOStatusComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Combat/MMODuelComponent.h"
#include "Instances/MMOInstance.h"
#include "Inventory/MMOInventoryComponent.h"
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
	// What the client saw when the key was pressed is a few centimetres old by now.
	return DistanceToBody(Caster->GetActorLocation(), *Target, Caster->GetSimpleCollisionHalfHeight()) <= MaxRange + 30.0;
}

double UMMOGameplayAbility::DistanceToBody(const FVector& Point, const AActor& Unit, double HalfHeight)
{
	const FVector To = Unit.GetActorLocation() - Point;
	const double Flat = FMath::Max(0.0, To.Size2D() - FMath::Min(200.f, Unit.GetSimpleCollisionRadius()));
	const double High = FMath::Max(0.0, FMath::Abs(To.Z) - HalfHeight - Unit.GetSimpleCollisionHalfHeight());
	return FMath::Sqrt(Flat * Flat + High * High);
}

namespace
{
	/** The first thing on the way that would stop a body. Others may only have an area to be touched there. */
	bool FindWall(const AActor& Caster, const FVector& From, const FVector& To, FVector& OutPoint)
	{
		TArray<FHitResult> Hits;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MMOAim), false, &Caster);
		Caster.GetWorld()->LineTraceMultiByObjectType(Hits, From, To, FCollisionObjectQueryParams(ECC_WorldStatic), Params);
		for (const FHitResult& Hit : Hits)
		{
			const UPrimitiveComponent* Component = Hit.GetComponent();
			if (Component && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block) { OutPoint = Hit.ImpactPoint; return true; }
		}
		return false;
	}
}

AActor* UMMOGameplayAbility::FindInDirection(const AMMOPlayerCharacter& Caster, const FVector& Direction, float Range, FVector& OutEnd)
{
	const FVector At = Caster.GetActorLocation(), Eyes = At + FVector(0.0, 0.0, 0.6 * Caster.GetSimpleCollisionHalfHeight());
	FVector Look = Direction.GetSafeNormal();
	if (Look.IsNearlyZero()) { Look = Caster.GetActorForwardVector(); }
	const FVector Flat = Look.GetSafeNormal2D().IsNearlyZero() ? Caster.GetActorForwardVector().GetSafeNormal2D() : Look.GetSafeNormal2D();
	const double Pitch = FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Look.Z, -1.0, 1.0)));

	TArray<AActor*> Near;
	GatherHostilesInRadius(&Caster, &Caster, At, Range, Near);
	Near.Sort([&At](const AActor& A, const AActor& B) { return FVector::DistSquared2D(At, A.GetActorLocation()) < FVector::DistSquared2D(At, B.GetActorLocation()); });
	for (AActor* Unit : Near)
	{
		const FVector Way = Unit->GetActorLocation() - At;
		const double Along = FVector::DotProduct(Way, Flat), Beside = FMath::Sqrt(FMath::Max(0.0, Way.SizeSquared2D() - Along * Along));
		const bool bInArm = Way.Size2D() < 450.0 && Along > 0.5 * Way.Size2D(); // a blow sweeps 60 degrees to either side
		if (Along <= 0.0 || (!bInArm && Beside > 70.0 + Unit->GetSimpleCollisionRadius() + 0.06 * Along)) { continue; }
		const double Rise = FMath::RadiansToDegrees(FMath::Atan2(Way.Z, FMath::Max(1.0, Way.Size2D())));
		if (Pitch > Rise + 25.0 || Rise > Pitch + 60.0) { continue; } // over their heads
		FVector Wall;
		const FVector Chest = Unit->GetActorLocation() + FVector(0.0, 0.0, 0.5 * Unit->GetSimpleCollisionHalfHeight());
		if (FindWall(Caster, Eyes, Chest, Wall) && DistanceToBody(Wall, *Unit) > 60.0) { continue; }
		OutEnd = Unit->GetActorLocation();
		return Unit;
	}
	OutEnd = At + Look * Range;
	if (Pitch > -20.0 && Pitch < 28.0)
	{
		// Hardly anybody holds the camera exactly level. It flies at the height of the chest along the ground, and up or
		// down only for those who clearly look there.
		OutEnd = At + Flat * Range;
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MMOAimGround), false, &Caster);
		if (Caster.GetWorld()->LineTraceSingleByObjectType(Ground, OutEnd + FVector(0.0, 0.0, 300.0), OutEnd - FVector(0.0, 0.0, 0.35 * Range + 300.0), FCollisionObjectQueryParams(ECC_WorldStatic), Params))
		{
			OutEnd.Z = Ground.ImpactPoint.Z + Caster.GetSimpleCollisionHalfHeight();
		}
	}
	FindWall(Caster, At, OutEnd, OutEnd);
	return nullptr;
}

AActor* UMMOGameplayAbility::ResolveTarget(const AMMOPlayerCharacter& Caster, AActor* Selected, float Range, FVector& OutEnd)
{
	const bool bEnemy = Selected && IsHostile(&Caster, Selected);
	if (bEnemy && IsInRange(&Caster, Selected, Range)) { OutEnd = Selected->GetActorLocation(); return Selected; }
	return FindInDirection(Caster, bEnemy ? Selected->GetActorLocation() - Caster.GetActorLocation() : Caster.GetAimDirection(), Range, OutEnd);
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
			SignedAmount *= (1.f + Caster->GetRaceTrait(EMMORaceTrait::Damage)) * (1.f + Caster->GetInventory()->GetSetPower());
			if (UMMOProgressionComponent* Prog = Caster->GetProgression())
			{
				Prog->MarkEngaged(Cast<AUnitBase>(Target)); // before the damage, it may kill
			}
		}
		if (const UMMOStatusComponent* Own = UMMOStatusComponent::Find(Instigator)) { SignedAmount *= Own->GetDamageDealtFactor(); }
		if (const UMMOStatusComponent* Theirs = UMMOStatusComponent::Find(Target)) { SignedAmount *= Theirs->GetDamageTakenFactor(); }
	}
	else
	{
		if (const AMMOPlayerCharacter* Healer = Cast<AMMOPlayerCharacter>(Instigator)) { SignedAmount *= 1.f + Healer->GetInventory()->GetSetPower(); }
		if (const UMMOStatusComponent* Theirs = UMMOStatusComponent::Find(Target)) { SignedAmount *= Theirs->GetHealingFactor(); }
	}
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
	if (Unit && Unit->Attributes)
	{
		AMMOPlayerCharacter* Author = Cast<AMMOPlayerCharacter>(Instigator);
		const float Change = Unit->Attributes->GetHealth() - Before;
		if (SignedAmount > 0.f) { UMMOThreatComponent::NoteHealing(Author, Unit, Change); }
		// What a shield swallowed was meant as well.
		else if (UMMOThreatComponent* Threat = Author ? UMMOThreatComponent::Find(Target) : nullptr) { Threat->Add(Author, FMath::Max(-Change, -SignedAmount)); }
	}
	if (UMMOStatusComponent* Status = Unit && Unit->Attributes ? UMMOStatusComponent::Find(Target) : nullptr) { Status->NoteDamage(Before - Unit->Attributes->GetHealth()); }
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
		if (DistanceToBody(Center, *Unit, 90.0) <= Radius)
		{
			OutTargets.Add(Unit);
		}
	}
}
