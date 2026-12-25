// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Spawning/MMOLeashComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "Controller/PlayerController/CustomControllerBase.h"
#include "Engine/World.h"
#include "GAS/AttributeSetBase.h"
#include "Mass/MassActorBindingComponent.h"
#include "Mass/UnitMassTag.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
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

	const float Distance = FVector::Dist2D(Unit->GetActorLocation(), Home);
	if (!bReturning && Distance <= Radius) { return; }
	if (bReturning && Distance <= FMath::Min(400.f, Radius * 0.5f))
	{
		bReturning = false; // the run order ends by itself, and with it the host looks for targets again
		return;
	}

	const bool bStart = !bReturning;
	bReturning = true;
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
