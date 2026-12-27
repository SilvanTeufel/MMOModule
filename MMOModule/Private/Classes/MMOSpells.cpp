// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Classes/MMOSpells.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Characters/MMOPlayerCharacter.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "Components/PrimitiveComponent.h"
#include "Mass/MMOPlayerLocomotionProcessor.h"
#include "Status/MMOStatusComponent.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "MMOSpells"

namespace
{
	bool IsAlive(const AUnitBase* Unit) { return IsValid(Unit) && Unit->Attributes && Unit->Attributes->GetHealth() > 0.f; }

	bool IsFriend(const AMMOPlayerCharacter& Caster, const AActor* Other)
	{
		const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Other);
		return Player && IsAlive(Player) && !Player->IsMMODead() && (Player == &Caster || !UMMOGameplayAbility::IsHostile(&Caster, Player));
	}

	/** Where the caster looks: at the enemy if there is one, otherwise with the camera. */
	FVector Facing(const AMMOPlayerCharacter& Caster, const AActor* Target)
	{
		const FVector To = Target && Target != &Caster ? (Target->GetActorLocation() - Caster.GetActorLocation()).GetSafeNormal2D() : FVector::ZeroVector;
		if (!To.IsNearlyZero()) { return To; }
		const FVector Aim = Caster.GetAimDirection().GetSafeNormal2D();
		return Aim.IsNearlyZero() ? Caster.GetActorForwardVector().GetSafeNormal2D() : Aim;
	}

	void Hit(AMMOPlayerCharacter& Caster, const FMMOSpell& Spell, AActor* Target, float Amount)
	{
		AUnitBase* Unit = Cast<AUnitBase>(Target);
		if (!IsAlive(Unit)) { return; }
		if (Spell.IsFriendly())
		{
			if (Spell.bCleanses) { if (UMMOStatusComponent* Status = UMMOStatusComponent::Find(Unit)) { Status->Clear(true); } }
			if (Spell.Heal > 0.f) { UMMOGameplayAbility::ApplyEffectDamage(Unit, Amount, &Caster); }
		}
		else
		{
			if (!UMMOGameplayAbility::IsHostile(&Caster, Unit)) { return; }
			const UAttributeSetBase& A = *Unit->Attributes;
			float Factor = 1.f;
			if (Spell.ExecuteBonus > 0.f && A.GetHealth() < 0.35f * A.GetMaxHealth()) { Factor += Spell.ExecuteBonus; }
			const FVector Away = (Unit->GetActorLocation() - Caster.GetActorLocation()).GetSafeNormal2D();
			if (Spell.BehindBonus > 0.f && FVector::DotProduct(Unit->GetActorForwardVector(), Away) > 0.3) { Factor += Spell.BehindBonus; }
			if (Amount > 0.f)
			{
				UMMOGameplayAbility::ApplyEffectDamage(Unit, -Amount * Factor, &Caster);
				if (Spell.LifeSteal > 0.f) { UMMOGameplayAbility::ApplyEffectDamage(&Caster, Amount * Factor * Spell.LifeSteal, &Caster); }
			}
			if (IsAlive(Unit) && Spell.Knockback > 0.f) { UMMOStatusComponent::Push(Unit, Away, Spell.Knockback); }
		}
		// After the damage: whoever is put to sleep by it would wake up at once.
		for (const FMMOStatusApply& Status : Spell.Statuses) { UMMOStatusComponent::Apply(Unit, Status, &Caster); }
	}

	void After(AMMOPlayerCharacter& Caster, float Seconds, TFunction<void()> Do)
	{
		if (Seconds <= 0.f) { Do(); return; }
		FTimerHandle Handle;
		Caster.GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(&Caster, MoveTemp(Do)), Seconds, false);
	}

	void SortByDistance(TArray<AActor*>& Units, const FVector& From)
	{
		Units.Sort([&From](const AActor& A, const AActor& B)
		{
			return FVector::DistSquared(A.GetActorLocation(), From) < FVector::DistSquared(B.GetActorLocation(), From);
		});
	}

	void MoveCaster(AMMOPlayerCharacter& Caster, const FMMOSpell& Spell, const AActor* Target)
	{
		if (Spell.Move == EMMOSpellMove::None || Caster.IsRooted()) { return; }
		const FVector From = Caster.GetActorLocation(), Look = Facing(Caster, Target);
		const float Radius = Caster.GetSimpleCollisionRadius(), Half = Caster.GetSimpleCollisionHalfHeight();
		FVector To = From;
		if (Spell.Move == EMMOSpellMove::Back)
		{
			To = UMMOPlayerLocomotionProcessor::Slide(*Caster.GetWorld(), From, Look * -500.0, Radius, Half);
		}
		else if (Target)
		{
			const double Reach = 80.0 + Radius + Target->GetSimpleCollisionRadius();
			if (Spell.Move == EMMOSpellMove::Charge)
			{
				To = UMMOPlayerLocomotionProcessor::Slide(*Caster.GetWorld(), From, Look * FMath::Max(0.0, FVector::Dist2D(From, Target->GetActorLocation()) - Reach), Radius, Half);
			}
			else
			{
				// From the target backwards, so that a wall behind it is respected.
				const FVector Start = Target->GetActorLocation() + FVector(0.0, 0.0, Half - Target->GetSimpleCollisionHalfHeight());
				To = UMMOPlayerLocomotionProcessor::Slide(*Caster.GetWorld(), Start, Target->GetActorForwardVector().GetSafeNormal2D() * -Reach, Radius, Half, true);
			}
		}
		else
		{
			// Nobody there: straight ahead all the same.
			To = UMMOPlayerLocomotionProcessor::Slide(*Caster.GetWorld(), From, Look * (Spell.Move == EMMOSpellMove::Charge ? FMath::Clamp(0.5 * Spell.Range, 300.0, 800.0) : 450.0), Radius, Half);
		}
		Caster.DashTo(To);
	}

	/** Where something falls that is meant for a place and not for somebody: what the camera looks at, on the ground. */
	FVector GroundAhead(const AMMOPlayerCharacter& Caster, float Range)
	{
		const FVector At = Caster.GetActorLocation(), Look = Caster.GetAimDirection();
		const double Feet = Caster.GetSimpleCollisionHalfHeight();
		// The usual view looks down a little from behind the shoulder, see GetAimDirection.
		const double Down = FMath::DegreesToRadians(FMath::RadiansToDegrees(FMath::Asin(FMath::Clamp(Look.Z, -1.0, 1.0))) + AMMOPlayerCharacter::NeutralViewPitch);
		const double Far = FMath::Clamp(Down < -0.01 ? (Feet + 60.0) / FMath::Tan(-Down) : double(Range), 250.0, FMath::Max(250.0, double(Range)));
		FVector End = At + Look.GetSafeNormal2D() * Far;
		FHitResult Wall, Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MMOGround), false, &Caster);
		const UWorld& World = *Caster.GetWorld();
		if (World.LineTraceSingleByChannel(Wall, At, End, ECC_Pawn, Params)) { End = Wall.ImpactPoint - Look.GetSafeNormal2D() * 30.0; }
		if (World.LineTraceSingleByObjectType(Ground, End + FVector(0.0, 0.0, 400.0), End - FVector(0.0, 0.0, 1200.0), FCollisionObjectQueryParams(ECC_WorldStatic), Params)) { End.Z = Ground.ImpactPoint.Z + Feet; }
		return End;
	}
}

float MMOSpells::GetAmount(const AMMOPlayerCharacter& Caster, const FMMOSpell& Spell)
{
	float Damage = 0.f, Interval = 0.f, Range = 0.f;
	Caster.GetAttackStats(Damage, Interval, Range);
	const float Base = Spell.IsFriendly() ? Spell.Heal : Spell.Damage;
	return Base > 0.f ? Base + Damage * Spell.WeaponPart : 0.f;
}

bool MMOSpells::CanUse(const AMMOPlayerCharacter& Caster, const FMMOSpell& Spell, const AActor* Target, FText& OutWhy)
{
	// Neither a missing nor a distant enemy is a reason: then it goes off in the direction of the camera, or towards them.
	if (Spell.Move != EMMOSpellMove::None && Caster.IsRooted()) { OutWhy = LOCTEXT("Rooted", "You cannot move"); return false; }
	return true;
}

void MMOSpells::Release(AMMOPlayerCharacter& Caster, int32 Class, int32 Index, const FMMOSpell& Spell, AActor* Target)
{
	FVector End = FVector::ZeroVector;
	if (!Spell.IsFriendly())
	{
		const bool bEnemy = Target && UMMOGameplayAbility::IsHostile(&Caster, Target);
		if (Spell.Shape == EMMOSpellShape::Enemy || Spell.Shape == EMMOSpellShape::Chain || Spell.Shape == EMMOSpellShape::AroundTarget || Spell.Move == EMMOSpellMove::Charge || Spell.Move == EMMOSpellMove::Behind)
		{
			AActor* Found = UMMOGameplayAbility::ResolveTarget(Caster, Target, Spell.Range, End);
			if (!Found && Spell.Shape == EMMOSpellShape::AroundTarget)
			{
				const FVector Way = bEnemy ? Target->GetActorLocation() - Caster.GetActorLocation() : FVector::ZeroVector;
				End = bEnemy ? Caster.GetActorLocation() + Way.GetSafeNormal() * FMath::Min<double>(Way.Size(), Spell.Range) : GroundAhead(Caster, Spell.Range);
			}
			Target = Found;
		}
		else if (!bEnemy) { Target = nullptr; }
	}
	MoveCaster(Caster, Spell, Target);

	const FVector At = Caster.GetActorLocation(), Look = Facing(Caster, Target);
	const float Amount = GetAmount(Caster, Spell);
	TArray<AActor*> Targets;
	// Without anybody it is still seen: a missile flies on, a blow cuts the air in front.
	FVector Center = End.IsZero() ? At : Spell.FlightSpeed > 0.f || Spell.Shape == EMMOSpellShape::AroundTarget ? End : At + Look * FMath::Min(150.f, Spell.Range * 0.5f);
	bool bArea = false;
	switch (Spell.Shape)
	{
	case EMMOSpellShape::Enemy:
		if (Target) { Targets.Add(Target); }
		break;
	case EMMOSpellShape::Chain:
		if (Target)
		{
			Targets.Add(Target);
			TArray<AActor*> Near;
			while (Targets.Num() < Spell.MaxTargets)
			{
				const FVector From = Targets.Last()->GetActorLocation();
				UMMOGameplayAbility::GatherHostilesInRadius(&Caster, &Caster, From, Spell.Radius, Near);
				Near.RemoveAll([&Targets](const AActor* A) { return Targets.Contains(A); });
				if (Near.IsEmpty()) { break; }
				SortByDistance(Near, From);
				Targets.Add(Near[0]);
			}
		}
		break;
	case EMMOSpellShape::Cone:
	{
		UMMOGameplayAbility::GatherHostilesInRadius(&Caster, &Caster, At, Spell.Range, Targets);
		const double Least = FMath::Cos(FMath::DegreesToRadians(FMath::Min(360.f, Spell.Angle) * 0.5));
		Targets.RemoveAll([&](const AActor* A)
		{
			const FVector To = A->GetActorLocation() - At;
			return To.SizeSquared2D() > FMath::Square(120.0) && FVector::DotProduct(To.GetSafeNormal2D(), Look) < Least; // who stands on your feet is hit
		});
		SortByDistance(Targets, At);
		if (Target && Targets.Remove(Target)) { Targets.Insert(Target, 0); }
		if (Spell.MaxTargets > 0 && Targets.Num() > Spell.MaxTargets) { Targets.SetNum(Spell.MaxTargets); }
		Center = At + Look * Spell.Range * 0.7;
		break;
	}
	case EMMOSpellShape::AroundCaster:
		bArea = true;
		break;
	case EMMOSpellShape::AroundTarget:
		bArea = true;
		if (Target) { Center = Target->GetActorLocation(); }
		break;
	case EMMOSpellShape::Friend:
		Targets.Add(IsFriend(Caster, Target) && UMMOGameplayAbility::IsInRange(&Caster, Target, Spell.Range) ? Target : &Caster);
		break;
	case EMMOSpellShape::FriendsAround:
		for (TActorIterator<AMMOPlayerCharacter> It(Caster.GetWorld()); It; ++It)
		{
			if (IsFriend(Caster, *It) && FVector::Dist(It->GetActorLocation(), At) <= Spell.Radius) { Targets.Add(*It); }
		}
		break;
	case EMMOSpellShape::Self:
		Targets.Add(&Caster);
		break;
	}
	if (Targets.Num() && Spell.Shape != EMMOSpellShape::Cone && Spell.Shape != EMMOSpellShape::FriendsAround) { Center = Targets[0]->GetActorLocation(); }

	Caster.ShowSpell(Class, Index, Targets, Center, Spell);
	for (const FMMOStatusApply& Status : Spell.SelfStatuses) { UMMOStatusComponent::Apply(&Caster, Status, &Caster); }

	auto Flight = [&](const FVector& To) { return Spell.FlightSpeed > 0.f ? float(FVector::Dist(At, To)) / Spell.FlightSpeed : 0.f; };
	const TSharedRef<FMMOSpell> Kept = MakeShared<FMMOSpell>(Spell);
	AMMOPlayerCharacter* Self = &Caster;
	if (bArea)
	{
		// Who stands there when it goes off counts, not who stood there when the key was pressed.
		for (int32 Pulse = 0; Pulse < FMath::Max(1, Spell.Pulses); ++Pulse)
		{
			After(Caster, FMath::Max(0.01f, Spell.HitDelay + Flight(Center) + Pulse * Spell.PulseSeconds), [Self, Kept, Center, Amount]()
			{
				TArray<AActor*> Hits;
				UMMOGameplayAbility::GatherHostilesInRadius(Self, Self, Kept->Shape == EMMOSpellShape::AroundCaster ? Self->GetActorLocation() : Center, Kept->Radius, Hits);
				for (AActor* Unit : Hits) { Hit(*Self, *Kept, Unit, Amount); }
			});
		}
		return;
	}
	float Before = 0.f;
	FVector From = At;
	for (int32 i = 0; i < Targets.Num(); ++i)
	{
		float Seconds = Flight(Targets[i]->GetActorLocation());
		if (Spell.Shape == EMMOSpellShape::Chain) // it jumps from one to the next
		{
			Seconds = Before + (Spell.FlightSpeed > 0.f ? float(FVector::Dist(From, Targets[i]->GetActorLocation())) / Spell.FlightSpeed : 0.12f * i);
			Before = Seconds;
			From = Targets[i]->GetActorLocation();
		}
		After(Caster, Spell.HitDelay + Seconds, [Self, Kept, Unit = TWeakObjectPtr<AActor>(Targets[i]), Amount]() { Hit(*Self, *Kept, Unit.Get(), Amount); });
	}
}

FVector MMOSpells::LaunchOrb(AMMOPlayerCharacter& Caster, const FMMOSpell& Spell, const FVector& From, AActor*& Target)
{
	if (Target && (!IsAlive(Cast<AUnitBase>(Target)) || !UMMOGameplayAbility::IsHostile(&Caster, Target))) { Target = nullptr; }
	FVector To;
	Target = UMMOGameplayAbility::ResolveTarget(Caster, Target, Spell.Range, To);
	if (Target)
	{
		const TSharedRef<FMMOSpell> Kept = MakeShared<FMMOSpell>(Spell);
		After(Caster, Spell.FlightSpeed > 0.f ? float(FVector::Dist(From, To)) / Spell.FlightSpeed : 0.f,
			[Self = &Caster, Kept, Unit = TWeakObjectPtr<AActor>(Target), Amount = GetAmount(Caster, Spell)]() { Hit(*Self, *Kept, Unit.Get(), Amount); });
	}
	return To;
}

TArray<FText> MMOSpells::Describe(const AMMOPlayerCharacter& Caster, const FMMOSpell& Spell)
{
	TArray<FText> Lines;
	FNumberFormattingOptions One;
	One.MaximumFractionalDigits = 1;
	auto Meters = [&One](float Cm) { return FText::AsNumber(Cm / 100.f, &One); };
	auto Percent = [](float Part) { return FText::AsNumber(FMath::RoundToInt(Part * 100.f)); };
	if (const float Amount = GetAmount(Caster, Spell); Amount > 0.f)
	{
		const FText Number = FText::AsNumber(FMath::RoundToInt(Amount));
		FText Line = FText::Format(Spell.IsFriendly() ? LOCTEXT("Heals", "Heals {0}") : LOCTEXT("Hurts", "{0} damage"), Number);
		if (Spell.Orbs > 0) { Line = FText::Format(LOCTEXT("Each", "{0} projectiles with {1} each"), Spell.Orbs, Line); }
		if (Spell.Pulses > 1) { Line = FText::Format(LOCTEXT("Times", "{0}, {1} times"), Line, Spell.Pulses); }
		Lines.Add(Line);
	}
	if (Spell.Orbs > 0) { Lines.Add(LOCTEXT("OrbsLine", "Every further use fires one")); }
	if (Spell.Radius > 0.f) { Lines.Add(FText::Format(LOCTEXT("RadiusLine", "Radius {0} m"), Meters(Spell.Radius))); }
	if (Spell.Shape == EMMOSpellShape::Cone || Spell.Shape == EMMOSpellShape::Chain) { Lines.Add(FText::Format(LOCTEXT("TargetsLine", "Up to {0} targets"), Spell.MaxTargets)); }
	if (Spell.Range > 0.f && Spell.Shape != EMMOSpellShape::AroundCaster && Spell.Shape != EMMOSpellShape::Self && Spell.Shape != EMMOSpellShape::FriendsAround)
	{
		Lines.Add(FText::Format(LOCTEXT("RangeLine", "Range {0} m"), Meters(Spell.Range)));
	}
	for (const FMMOStatusApply& Status : Spell.Statuses) { Lines.Add(MMODescribeStatus(Status)); }
	for (const FMMOStatusApply& Status : Spell.SelfStatuses) { Lines.Add(FText::Format(LOCTEXT("SelfLine", "On you: {0}"), MMODescribeStatus(Status))); }
	if (Spell.Knockback > 0.f) { Lines.Add(FText::Format(LOCTEXT("PushLine", "Knocks back {0} m"), Meters(Spell.Knockback))); }
	if (Spell.ExecuteBonus > 0.f) { Lines.Add(FText::Format(LOCTEXT("ExecuteLine", "+{0}% against targets below 35% health"), Percent(Spell.ExecuteBonus))); }
	if (Spell.BehindBonus > 0.f) { Lines.Add(FText::Format(LOCTEXT("BehindLine", "+{0}% from behind"), Percent(Spell.BehindBonus))); }
	if (Spell.LifeSteal > 0.f) { Lines.Add(FText::Format(LOCTEXT("StealLine", "{0}% of the damage heals you"), Percent(Spell.LifeSteal))); }
	if (Spell.bCleanses) { Lines.Add(LOCTEXT("CleanseLine", "Removes harmful effects")); }
	return Lines;
}

#undef LOCTEXT_NAMESPACE
