// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Spawning/MMOLeashComponent.h"
#include "Actors/Waypoint.h"
#include "Characters/Unit/UnitBase.h"
#include "Controller/PlayerController/CustomControllerBase.h"
#include "Engine/World.h"
#include "GAS/AttributeSetBase.h"
#include "Mass/MassActorBindingComponent.h"
#include "Mass/UnitMassTag.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassSignalSubsystem.h"
#include "Mass/Signals/MySignals.h"
#include "Spawning/MMOThreatComponent.h"
#include "TimerManager.h"

namespace
{
	/** The actor's own state lags behind, only the Mass tags tell whether a hit has pulled it back into the fight. */
	bool IsRunningHome(const AUnitBase& Unit)
	{
		const UMassEntitySubsystem* Mass = Unit.GetWorld()->GetSubsystem<UMassEntitySubsystem>();
		const FMassEntityHandle Entity = Unit.MassActorBindingComponent ? Unit.MassActorBindingComponent->GetEntityHandle() : FMassEntityHandle();
		if (!Mass || !Mass->GetEntityManager().IsEntityActive(Entity)) { return true; } // no entity, no orders
		const FMassArchetypeCompositionDescriptor& Has = Mass->GetEntityManager().GetArchetypeComposition(Mass->GetEntityManager().GetArchetypeForEntity(Entity));
		return Has.GetTags().Contains<FMassStateRunTag>() && !Has.GetTags().Contains<FMassStateDetectTag>()
			&& !Has.GetTags().Contains<FMassStateChaseTag>() && !Has.GetTags().Contains<FMassStateAttackTag>() && !Has.GetTags().Contains<FMassStatePauseTag>();
	}
}

bool UMMOLeashComponent::HasTag(const AUnitBase& Unit, const UScriptStruct* Tag)
{
	const UMassEntitySubsystem* Mass = Unit.GetWorld()->GetSubsystem<UMassEntitySubsystem>();
	const FMassEntityHandle Entity = Unit.MassActorBindingComponent ? Unit.MassActorBindingComponent->GetEntityHandle() : FMassEntityHandle();
	if (!Mass || !Mass->GetEntityManager().IsEntityActive(Entity)) { return false; }
	return DoesEntityHaveTag(Mass->GetEntityManager(), Entity, Tag);
}

void UMMOLeashComponent::Patrol(AUnitBase& Unit)
{
	const bool bWalk = HasTag(Unit, FMassStatePatrolRandomTag::StaticStruct());
	if (bWalk || HasTag(Unit, FMassStatePatrolIdleTag::StaticStruct()))
	{
		const FVector Here = Unit.GetActorLocation();
		Stuck = bWalk && FVector::DistSquared2D(Here, Home) < FMath::Square(20.0) ? Stuck + 1 : 0;
		Home = Here;
		if (Stuck < 6) { return; }
		Stuck = 0; // no way to that place: another one
	}
	else if (!HasTag(Unit, FMassStateIdleTag::StaticStruct()) && !HasTag(Unit, FMassStateRunTag::StaticStruct())) { return; } // in a fight
	// The way home or a fight has ended. The host would go on as a guard now, who runs to his post and sees nobody on the way.
	UMassSignalSubsystem* Signals = GetWorld()->GetSubsystem<UMassSignalSubsystem>();
	if (Signals) { Signals->SignalEntity(UnitSignals::PISwitcher, Unit.MassActorBindingComponent->GetEntityHandle()); }
}

void UMMOLeashComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		// Random start, so the mobs of a zone do not all check in the same frame.
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UMMOLeashComponent::Check, 0.5f, true, FMath::FRandRange(0.5f, 1.f));
	}
}

void UMMOLeashComponent::Check()
{
	AUnitBase* Unit = Cast<AUnitBase>(GetOwner());
	if (!Unit || !Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f) { return; }

	if (Waypoint.IsValid() && !bReturning) { Patrol(*Unit); }
	if (Radius <= 0.f) { return; }
	const float Distance = FVector::Dist2D(Unit->GetActorLocation(), Home);
	if (!bReturning && Distance <= Radius) { return; }
	if (bReturning && Distance <= FMath::Min(400.f, Radius * 0.5f))
	{
		bReturning = false; // the run order ends by itself, and with it the host looks for targets again
		return;
	}

	const bool bStart = !bReturning;
	bReturning = true;
	if (UMMOThreatComponent* Threat = bStart ? UMMOThreatComponent::Find(Unit) : nullptr) { Threat->Clear(); }
	const float MaxHealth = Unit->Attributes->GetMaxHealth();
	if (Unit->Attributes->GetHealth() < MaxHealth)
	{
		Unit->Attributes->SetAttributeHealth(MaxHealth);
		Unit->UpdateEntityHealth(MaxHealth, Unit->Attributes->GetShield());
	}

	// The order goes through the host's own function, any controller will do. Without a player nobody lures mobs away.
	ACustomControllerBase* Orders = Cast<ACustomControllerBase>(GetWorld()->GetFirstPlayerController());
	if (Orders && (bStart || !IsRunningHome(*Unit)))
	{
		Unit->ResetTarget();
		Orders->CorrectSetUnitMoveTarget_Implementation(GetWorld(), Unit, Home, Unit->Attributes->GetRunSpeed(), 100.f, false);
	}
}
