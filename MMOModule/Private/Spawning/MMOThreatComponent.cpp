// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Spawning/MMOThreatComponent.h"
#include "Mass/MassFragmentTraitsOverrides.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "Mass/MassActorBindingComponent.h"
#include "Mass/UnitMassTag.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "Spawning/MMOLeashComponent.h"
#include "Status/MMOStatusComponent.h"
#include "TimerManager.h"

namespace
{
	/** Somebody else has to be this much worse before the mob turns round: near the mob, and from afar. */
	constexpr float GSwitchNear = 1.1f, GSwitchFar = 1.3f, GNear = 500.f;
	/** Whoever is farther away than this has escaped. */
	constexpr float GForget = 6000.f;

	/** All of a world, for healing. */
	TArray<TWeakObjectPtr<UMMOThreatComponent>> GAngry;

	bool MMOIsFocusedOn(const AUnitBase& Unit, const AUnitBase& Target)
	{
		const UMassEntitySubsystem* Mass = Unit.GetWorld()->GetSubsystem<UMassEntitySubsystem>();
		const FMassEntityHandle Entity = Unit.MassActorBindingComponent ? Unit.MassActorBindingComponent->GetEntityHandle() : FMassEntityHandle();
		if (!Mass || !Mass->GetEntityManager().IsEntityActive(Entity)) { return false; }
		const FMassAITargetFragment* Aim = Mass->GetEntityManager().GetFragmentDataPtr<FMassAITargetFragment>(Entity);
		return Aim && Aim->IsFocusedOnTarget && Target.MassActorBindingComponent && Aim->TargetEntity == Target.MassActorBindingComponent->GetEntityHandle();
	}

	bool IsAlive(const AUnitBase* Unit) { return IsValid(Unit) && Unit->Attributes && Unit->Attributes->GetHealth() > 0.f; }
}

UMMOThreatComponent* UMMOThreatComponent::Find(const AActor* Unit)
{
	return Unit ? Unit->FindComponentByClass<UMMOThreatComponent>() : nullptr;
}

AUnitBase* UMMOThreatComponent::GetUnit() const
{
	return Cast<AUnitBase>(GetOwner());
}

void UMMOThreatComponent::BeginPlay()
{
	Super::BeginPlay();
	if (GetOwner()->HasAuthority())
	{
		GetWorld()->GetTimerManager().SetTimer(Timer, this, &UMMOThreatComponent::Check, 0.25f, true, FMath::FRandRange(0.1f, 0.35f));
	}
}

void UMMOThreatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	GAngry.RemoveSwap(this);
	Super::EndPlay(Reason);
}

float UMMOThreatComponent::GetThreat(const AMMOPlayerCharacter* Player) const
{
	const FEntry* Mine = List.FindByPredicate([Player](const FEntry& One) { return One.Player == Player; });
	return Mine ? Mine->Threat : 0.f;
}

void UMMOThreatComponent::Add(AMMOPlayerCharacter* Player, float Amount, bool bCalls)
{
	AUnitBase* Unit = GetUnit();
	const UMMOLeashComponent* Leash = Unit ? Unit->FindComponentByClass<UMMOLeashComponent>() : nullptr;
	if (!Unit || !Unit->HasAuthority() || Amount <= 0.f || !IsAlive(Unit) || !IsAlive(Player) || Player->TeamId == Unit->TeamId || (Leash && Leash->IsReturning())) { return; }
	FEntry* Mine = List.FindByPredicate([Player](const FEntry& One) { return One.Player == Player; });
	const bool bNew = !Mine;
	if (bNew)
	{
		Mine = &List.AddDefaulted_GetRef();
		Mine->Player = Player;
		GAngry.AddUnique(this);
	}
	Mine->Threat += Amount;
	List.Sort([](const FEntry& A, const FEntry& B) { return A.Threat > B.Threat; });
	Steer();
	if (bCalls && HelpRadius > 0.f && (bNew || GetWorld()->GetTimeSeconds() - CalledAt > 3.0)) { CallHelp(*Player); }
}

void UMMOThreatComponent::CallHelp(AMMOPlayerCharacter& Player)
{
	CalledAt = GetWorld()->GetTimeSeconds();
	const AUnitBase* Unit = GetUnit();
	for (TActorIterator<AUnitBase> It(GetWorld()); It; ++It)
	{
		if (*It == Unit || It->TeamId != Unit->TeamId || FVector::DistSquared(It->GetActorLocation(), Unit->GetActorLocation()) > FMath::Square(HelpRadius)) { continue; }
		// Who helps does not call further ones, else one arrow would empty a whole camp.
		if (UMMOThreatComponent* Friend = Find(*It); Friend && Friend->GetThreat(&Player) <= 0.f) { Friend->Add(&Player, 1.f, false); }
	}
}

void UMMOThreatComponent::Taunt(AMMOPlayerCharacter* Player)
{
	const float Top = List.Num() ? List[0].Threat : 0.f, Own = GetThreat(Player);
	Add(Player, FMath::Max(1.f, Top * GSwitchFar + 1.f - Own));
}

void UMMOThreatComponent::NoteHealing(AMMOPlayerCharacter* Healer, const AUnitBase* Healed, float Amount)
{
	const AMMOPlayerCharacter* Patient = Cast<AMMOPlayerCharacter>(Healed);
	if (!Healer || !Patient || Amount <= 0.f) { return; }
	TArray<UMMOThreatComponent*, TInlineAllocator<16>> After;
	for (const TWeakObjectPtr<UMMOThreatComponent>& Weak : GAngry)
	{
		UMMOThreatComponent* One = Weak.Get();
		if (One && One->GetWorld() == Healer->GetWorld() && One->GetThreat(Patient) > 0.f) { After.Add(One); }
	}
	for (UMMOThreatComponent* One : After) { One->Add(Healer, Amount * 0.5f / After.Num(), false); }
}

void UMMOThreatComponent::Clear()
{
	List.Reset();
	GAngry.RemoveSwap(this);
	if (Victim.IsValid() || Victim.IsStale())
	{
		Victim.Reset();
		if (AUnitBase* Unit = GetUnit()) { Unit->RemoveFocusEntityTarget(); }
	}
}

void UMMOThreatComponent::Check()
{
	AUnitBase* Unit = GetUnit();
	if (List.IsEmpty() || !Unit) { return; }
	if (!IsAlive(Unit)) { List.Reset(); GAngry.RemoveSwap(this); return; }
	List.RemoveAll([Unit](const FEntry& One)
	{
		const AMMOPlayerCharacter* Player = One.Player.Get();
		return !IsAlive(Player) || Player->TeamId == Unit->TeamId || FVector::DistSquared(Player->GetActorLocation(), Unit->GetActorLocation()) > FMath::Square(GForget);
	});
	if (List.IsEmpty()) { Clear(); }
	else { Steer(); }
}

void UMMOThreatComponent::Steer()
{
	AUnitBase* Unit = GetUnit();
	if (List.IsEmpty() || !IsAlive(Unit)) { return; }
	const UMMOStatusComponent* Status = UMMOStatusComponent::Find(Unit);
	if (Status && (Status->Has(EMMOStatus::Stun) || Status->Has(EMMOStatus::Sleep) || Status->Has(EMMOStatus::Taunt))) { return; } // helpless, or it has no choice
	AMMOPlayerCharacter* Now = Victim.Get();
	AMMOPlayerCharacter* Top = List[0].Player.Get();
	if (Now && Top && Now != Top)
	{
		const float Kept = GetThreat(Now);
		const bool bNear = FVector::DistSquared(Top->GetActorLocation(), Unit->GetActorLocation()) < FMath::Square(GNear);
		if (Kept > 0.f && List[0].Threat < Kept * (bNear ? GSwitchNear : GSwitchFar)) { Top = Now; }
	}
	if (!Top) { return; }
	const bool bChanged = Top != Now;
	Victim = Top;
	if (!bChanged && Unit->UnitToChase == Top && MMOIsFocusedOn(*Unit, *Top)) { return; }
	Unit->UnitToChase = Top;
	if (Unit->FocusEntityTarget(Top) && !UMMOLeashComponent::HasTag(*Unit, FMassStateAttackTag::StaticStruct()) && !UMMOLeashComponent::HasTag(*Unit, FMassStatePauseTag::StaticStruct())
		&& !UMMOLeashComponent::HasTag(*Unit, FMassStateChaseTag::StaticStruct()))
	{
		Unit->SwitchEntityTagByState(UnitData::Chase, Unit->UnitStatePlaceholder);
	}
}
