// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Status/MMOStatusComponent.h"
#include "Spawning/MMOThreatComponent.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Engine/World.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/GameStateBase.h"
#include "Mass/MMOPlayerLocomotionProcessor.h"
#include "Mass/UnitMassTag.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "Net/UnrealNetwork.h"
#include "UI/MMOIcons.h"
#include "UObject/ConstructorHelpers.h"
#include "Visual/MMOEffects.h"

namespace
{
	bool IsControl(EMMOStatus Type)
	{
		return Type == EMMOStatus::Stun || Type == EMMOStatus::Sleep || Type == EMMOStatus::Root || Type == EMMOStatus::Slow || Type == EMMOStatus::Taunt;
	}
	bool IsDamage(EMMOStatus Type) { return Type == EMMOStatus::Bleed || Type == EMMOStatus::Burn || Type == EMMOStatus::Poison; }
	bool IsPeriodic(EMMOStatus Type) { return IsDamage(Type) || Type == EMMOStatus::Regen || Type == EMMOStatus::Insight; }

	FMassEntityManager* EntityOf(AUnitBase& Unit, FMassEntityHandle& Out)
	{
		FMassEntityManager* EM = nullptr;
		return Unit.GetMassEntityData(EM, Out) && EM && Out.IsSet() && EM->IsEntityValid(Out) ? EM : nullptr;
	}

	FName EffectKey(EMMOStatus Type)
	{
		static const FName Base(TEXT("MMOStatus"));
		return FName(Base, int32(Type) + 1);
	}
}

const FMMOStatusInfo& MMOGetStatusInfo(EMMOStatus Status)
{
	static const FMMOStatusInfo Infos[int32(EMMOStatus::Count)] =
	{
		{ NSLOCTEXT("MMO", "StatusStun", "Stunned"), uint8(EMMOIcon::Stun), FLinearColor(1.f, 0.85f, 0.2f), true },
		{ NSLOCTEXT("MMO", "StatusSleep", "Asleep"), uint8(EMMOIcon::Sleep), FLinearColor(0.6f, 0.55f, 1.f), true },
		{ NSLOCTEXT("MMO", "StatusRoot", "Rooted"), uint8(EMMOIcon::Root), FLinearColor(0.45f, 0.75f, 1.f), true },
		{ NSLOCTEXT("MMO", "StatusSlow", "Slowed"), uint8(EMMOIcon::Slow), FLinearColor(0.4f, 0.65f, 0.9f), true },
		{ NSLOCTEXT("MMO", "StatusBleed", "Bleeding"), uint8(EMMOIcon::Blood), FLinearColor(0.95f, 0.05f, 0.05f), true },
		{ NSLOCTEXT("MMO", "StatusBurn", "Burning"), uint8(EMMOIcon::Flame), FLinearColor(1.f, 0.4f, 0.05f), true },
		{ NSLOCTEXT("MMO", "StatusPoison", "Poisoned"), uint8(EMMOIcon::Poison), FLinearColor(0.35f, 0.9f, 0.1f), true },
		{ NSLOCTEXT("MMO", "StatusRegen", "Renewal"), uint8(EMMOIcon::Leaf), FLinearColor(0.3f, 1.f, 0.45f), false },
		{ NSLOCTEXT("MMO", "StatusShield", "Shielded"), uint8(EMMOIcon::Bubble), FLinearColor(0.5f, 0.8f, 1.f), false },
		{ NSLOCTEXT("MMO", "StatusMight", "Strengthened"), uint8(EMMOIcon::Might), FLinearColor(1.f, 0.55f, 0.15f), false },
		{ NSLOCTEXT("MMO", "StatusSwift", "Swift"), uint8(EMMOIcon::Swift), FLinearColor(0.7f, 1.f, 0.9f), false },
		{ NSLOCTEXT("MMO", "StatusWeak", "Vulnerable"), uint8(EMMOIcon::Mark), FLinearColor(0.85f, 0.35f, 0.75f), true },
		{ NSLOCTEXT("MMO", "StatusThorns", "Thorns"), uint8(EMMOIcon::Thorns), FLinearColor(0.8f, 0.7f, 0.45f), false },
		{ NSLOCTEXT("MMO", "StatusTaunt", "Taunted"), uint8(EMMOIcon::Shout), FLinearColor(1.f, 0.5f, 0.2f), true },
		{ NSLOCTEXT("MMO", "StatusGuard", "Armored"), uint8(EMMOIcon::Guard), FLinearColor(0.45f, 0.65f, 1.f), false },
		{ NSLOCTEXT("MMO", "StatusVigor", "Vigor"), uint8(EMMOIcon::Vigor), FLinearColor(1.f, 0.25f, 0.3f), false },
		{ NSLOCTEXT("MMO", "StatusInsight", "Clarity"), uint8(EMMOIcon::Insight), FLinearColor(0.35f, 0.6f, 1.f), false },
		{ NSLOCTEXT("MMO", "StatusHaste", "Haste"), uint8(EMMOIcon::Haste), FLinearColor(1.f, 0.9f, 0.35f), false },
		{ NSLOCTEXT("MMO", "StatusFeeble", "Enfeebled"), uint8(EMMOIcon::Feeble), FLinearColor(0.75f, 0.5f, 0.35f), true },
		{ NSLOCTEXT("MMO", "StatusWound", "Wounded"), uint8(EMMOIcon::Wound), FLinearColor(0.8f, 0.1f, 0.25f), true },
	};
	return Infos[FMath::Clamp(int32(Status), 0, int32(EMMOStatus::Count) - 1)];
}

UMMOStatusComponent::UMMOStatusComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickInterval = 0.1f;
	SetIsReplicatedByDefault(true);
	static ConstructorHelpers::FObjectFinder<UMMOStatusVisuals> Found(TEXT("/MMOModule/MMOModule/Effects/Status/DA_MMO_StatusVisuals.DA_MMO_StatusVisuals"));
	Visuals = Found.Object;
}

void UMMOStatusComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOStatusComponent, Shown);
}

void UMMOStatusComponent::BeginPlay()
{
	Super::BeginPlay();
	if (Shown.Num()) { OnRep_Shown(); } // came with the first packet
}

void UMMOStatusComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Shown.Reset();
	UpdateVisuals();
	Super::EndPlay(Reason);
}

AUnitBase* UMMOStatusComponent::GetUnit() const
{
	return Cast<AUnitBase>(GetOwner());
}

float UMMOStatusComponent::Now() const
{
	const UWorld* World = GetWorld();
	const AGameStateBase* State = World ? World->GetGameState() : nullptr;
	return State ? float(State->GetServerWorldTimeSeconds()) : World ? World->GetTimeSeconds() : 0.f;
}

float UMMOStatusComponent::GetRemaining(const FMMOStatusView& View) const
{
	return FMath::Clamp(View.EndTime - Now(), 0.f, View.Duration);
}

UMMOStatusComponent* UMMOStatusComponent::Find(const AActor* Unit)
{
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Unit);
	return Player ? Player->GetStatus() : IsValid(Unit) ? Unit->FindComponentByClass<UMMOStatusComponent>() : nullptr;
}

UMMOStatusComponent* UMMOStatusComponent::FindOrAdd(AActor* Unit)
{
	UMMOStatusComponent* Status = Find(Unit);
	if (!Status && IsValid(Unit) && Unit->HasAuthority() && Unit->IsA<AUnitBase>())
	{
		Status = NewObject<UMMOStatusComponent>(Unit, TEXT("MMOStatus"));
		Status->RegisterComponent();
	}
	return Status;
}

bool UMMOStatusComponent::Apply(AActor* Unit, const FMMOStatusApply& Status, AActor* Instigator)
{
	const AUnitBase* Target = Cast<AUnitBase>(Unit);
	if (!Target || !Target->HasAuthority() || !Target->Attributes || Target->Attributes->GetHealth() <= 0.f) { return false; }
	UMMOStatusComponent* Component = FindOrAdd(Unit);
	return Component && Component->Add(Status, Instigator);
}

bool UMMOStatusComponent::Has(EMMOStatus Type) const
{
	return Shown.ContainsByPredicate([Type](const FMMOStatusView& View) { return View.Type == Type; });
}

float UMMOStatusComponent::MagnitudeOf(EMMOStatus Type) const
{
	float Sum = 0.f; // at most one short and one long
	for (const FMMOStatusView& View : Shown) { if (View.Type == Type) { Sum += View.Magnitude * View.Stacks; } }
	return Sum;
}

float UMMOStatusComponent::GetSpeedFactor() const
{
	if (IsIncapacitated() || Has(EMMOStatus::Root)) { return 0.f; }
	return (1.f - FMath::Clamp(MagnitudeOf(EMMOStatus::Slow), 0.f, 0.95f)) * (1.f + MagnitudeOf(EMMOStatus::Swift));
}

bool UMMOStatusComponent::Add(const FMMOStatusApply& Status, AActor* Instigator)
{
	AUnitBase* Unit = GetUnit();
	float Seconds = Status.Seconds;
	const float Time = Now();
	if (IsControl(Status.Type))
	{
		if (bImmuneToControl) { return false; }
		const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Unit);
		if (Player && Status.Type == EMMOStatus::Taunt) { return false; } // nobody takes a player's will away
		if (Player) { Seconds *= 1.f - FMath::Clamp(Player->GetRaceTrait(EMMORaceTrait::ControlSeconds), 0.f, 0.9f); }
		if (Player && DiminishingSeconds > 0.f)
		{
			FFatigue& Tired = Fatigue.FindOrAdd(Status.Type);
			if (Time >= Tired.Until) { Tired.Count = 0; }
			if (Tired.Count >= 3) { return false; }
			Seconds *= FMath::Pow(0.5f, Tired.Count);
			++Tired.Count;
			Tired.Until = Time + Seconds + DiminishingSeconds;
		}
	}

	// Damage over time belongs to its author. Everything else exists once, and the stronger one wins.
	const bool bLong = Seconds >= LongSeconds, bOwn = IsPeriodic(Status.Type) && !bLong;
	FActive* Old = Active.FindByPredicate([&](const FActive& A) { return A.Type == Status.Type && A.bLong == bLong && (!bOwn || A.Instigator == Instigator); });
	if (Old && bLong && Old->Magnitude > Status.Magnitude) { return true; } // a weaker one does not prolong a stronger one
	if (!Old)
	{
		Old = &Active.AddDefaulted_GetRef();
		Old->Type = Status.Type;
		Old->Stacks = 0;
		Old->bLong = bLong;
		Old->NextTick = Time + 1.f;
	}
	Old->Instigator = Instigator;
	Old->Visual = Status.Visual;
	Old->Stacks = FMath::Min(Old->Stacks + 1, FMath::Max(1, Status.MaxStacks));
	Old->Magnitude = FMath::Max(Old->Magnitude, Status.Magnitude);
	Old->EndTime = FMath::Max(Old->EndTime, Time + Seconds);
	Old->Duration = FMath::Max(Seconds, Old->EndTime - Time);
	LastHealth = Unit->Attributes->GetHealth();
	if (Status.Type == EMMOStatus::Shield) { ApplyShield(Old->Magnitude); }
	Publish();
	if (Status.Type == EMMOStatus::Taunt)
	{
		// Afterwards it stays with whoever taunted, until somebody else hurts it more.
		if (UMMOThreatComponent* Threat = UMMOThreatComponent::Find(Unit)) { Threat->Taunt(Cast<AMMOPlayerCharacter>(Instigator)); }
		Unit->FocusEntityTarget(Cast<AUnitBase>(Instigator));
	}
	SetComponentTickEnabled(true);
	return true;
}

void UMMOStatusComponent::ApplyShield(float Amount)
{
	UAttributeSetBase& A = *GetUnit()->Attributes;
	if (Amount > 0.f)
	{
		if (BaseMaxShield <= 0.f) { BaseMaxShield = FMath::Max(1.f, A.GetMaxShield()); }
		A.SetAttributeMaxShield(FMath::Max(BaseMaxShield, Amount));
		A.SetAttributeShield(Amount);
	}
	else if (A.GetHealth() > 0.f)
	{
		A.SetAttributeShield(0.f);
		A.SetAttributeMaxShield(BaseMaxShield);
		BaseMaxShield = 0.f;
	}
	GetUnit()->UpdateEntityHealth(A.GetHealth(), A.GetShield());
}

void UMMOStatusComponent::Finish(int32 Index)
{
	const EMMOStatus Type = Active[Index].Type;
	Active.RemoveAt(Index);
	if (Type == EMMOStatus::Shield) { ApplyShield(0.f); }
	if (Type == EMMOStatus::Taunt)
	{
		GetUnit()->RemoveFocusEntityTarget();
		if (UMMOThreatComponent* Threat = UMMOThreatComponent::Find(GetUnit())) { Threat->Steer(); }
	}
}

void UMMOStatusComponent::Remove(EMMOStatus Type)
{
	bool bAny = false;
	for (int32 i = Active.Num() - 1; i >= 0; --i)
	{
		if (Active[i].Type == Type) { Finish(i); bAny = true; }
	}
	if (bAny) { Publish(); }
}

void UMMOStatusComponent::Clear(bool bOnlyHarmful)
{
	bool bAny = false;
	for (int32 i = Active.Num() - 1; i >= 0; --i)
	{
		if (!bOnlyHarmful || MMOGetStatusInfo(Active[i].Type).bHarmful) { Finish(i); bAny = true; }
	}
	if (bAny) { Publish(); }
}

void UMMOStatusComponent::Publish()
{
	TArray<FMMOStatusView> Next;
	for (const FActive& A : Active)
	{
		FMMOStatusView* View = Next.FindByPredicate([&A](const FMMOStatusView& V) { return V.Type == A.Type && (V.Duration >= LongSeconds) == A.bLong; });
		if (!View) { Next.Add({ A.Type, A.EndTime, A.Duration, A.Magnitude, uint8(A.Stacks), A.Visual.Get() }); continue; }
		// Several authors: one symbol, with all their stacks.
		View->Stacks = uint8(FMath::Min(99, View->Stacks + A.Stacks));
		if (A.EndTime > View->EndTime) { View->EndTime = A.EndTime; View->Duration = A.Duration; }
	}
	if (Next == Shown) { return; }
	Shown = MoveTemp(Next);
	ApplyControl();
	OnRep_Shown();
	GetOwner()->ForceNetUpdate();
}

void UMMOStatusComponent::OnRep_Shown()
{
	if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner())) { Player->OnStatusChanged(); }
	UpdateVisuals();
}

void UMMOStatusComponent::UpdateVisuals()
{
	UMMOEffectSubsystem* Effects = GetWorld() && GetNetMode() != NM_DedicatedServer ? GetWorld()->GetSubsystem<UMMOEffectSubsystem>() : nullptr;
	if (!Effects || !Visuals) { return; }
	for (auto It = VisibleEffects.CreateIterator(); It; ++It)
	{
		if (!Has(*It))
		{
			Effects->StopCast(GetOwner(), EffectKey(*It));
			It.RemoveCurrent();
		}
	}
	for (const FMMOStatusView& View : Shown)
	{
		const TObjectPtr<UMMOAbilityVisual>* Visual = View.Visual ? &View.Visual : Visuals->Visuals.Find(View.Type);
		if (!Visual || !*Visual) { continue; }
		// Prolonged ones go on without starting again.
		float Longest = GetRemaining(View);
		for (const FMMOStatusView& Other : Shown) { if (Other.Type == View.Type) { Longest = FMath::Max(Longest, GetRemaining(Other)); } }
		// Freshly put on, or renewed. Not when a unit only comes into sight, and not with every stack of a wound.
		const float* Before = Announced.Find(View.Type);
		const bool bFresh = View.Duration - GetRemaining(View) < 1.5f && (!Before || View.EndTime > *Before + (IsDamage(View.Type) ? View.Duration : 0.5f));
		if (bFresh)
		{
			Effects->PlayRelease(*Visual, GetOwner(), GetOwner(), GetOwner()->GetActorLocation(), 0.f, 0.f, 0.f, false, false);
		}
		Announced.Add(View.Type, View.EndTime);
		if (View.Duration >= LongSeconds)
		{
			if (bFresh) { Effects->PlayCast(*Visual, GetOwner(), 6.f, TEXT("MMOBuff")); } // nobody wants to glow for an hour
			continue;
		}
		if (VisibleEffects.Contains(View.Type)) { Effects->ProlongCast(GetOwner(), EffectKey(View.Type), Longest); continue; }
		VisibleEffects.Add(View.Type);
		Effects->PlayCast(*Visual, GetOwner(), Longest, EffectKey(View.Type));
	}
}

void UMMOStatusComponent::ApplyControl()
{
	AUnitBase* Unit = GetUnit();
	if (!GetOwner()->HasAuthority() || Unit->IsA<AMMOPlayerCharacter>()) { return; } // players: AMMOPlayerCharacter::OnStatusChanged
	const bool bFight = IsIncapacitated(), bMove = bFight || Has(EMMOStatus::Root);
	FMassEntityHandle Entity;
	FMassEntityManager* EM = EntityOf(*Unit, Entity);
	FMassAIStateFragment* AI = EM ? EM->GetFragmentDataPtr<FMassAIStateFragment>(Entity) : nullptr;

	// Written to the actor, which the host copies into the entity each frame, and to the entity, so that it counts at once.
	if (bMove != bStopsMoving)
	{
		if (bMove) { bCouldMove = Unit->CanMove; }
		bStopsMoving = bMove;
		Unit->CanMove = bMove ? false : bCouldMove;
		if (AI) { AI->CanMove = Unit->CanMove; }
	}
	if (bFight != bStopsFighting)
	{
		if (bFight) { bCouldAttack = Unit->CanAttack; }
		bStopsFighting = bFight;
		Unit->CanAttack = bFight ? false : bCouldAttack;
		if (AI) { AI->CanAttack = Unit->CanAttack; }
		if (bFight)
		{
			// The host's attack state never asks for CanAttack, only losing its tag ends it.
			if (EM)
			{
				EM->RemoveTagFromEntity(Entity, FMassStateAttackTag::StaticStruct());
				EM->RemoveTagFromEntity(Entity, FMassStateChaseTag::StaticStruct());
			}
			Unit->RemoveFocusEntityTarget();
			Unit->SwitchEntityTagByState(UnitData::Idle, UnitData::Idle);
		}
		else if (EM && bCouldAttack && Unit->GetUnitState() != UnitData::Dead)
		{
			EM->AddTagToEntity(Entity, FMassStateDetectTag::StaticStruct()); // looks for enemies again
		}
	}
	ApplySpeed();
	ApplyStrength();
}

void UMMOStatusComponent::ApplyStrength()
{
	AUnitBase* Unit = GetUnit();
	UAttributeSetBase& A = *Unit->Attributes;
	if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Unit))
	{
		// Folded into the default like the bonuses of items, so that both can come and go in any order.
		const float Bonus = FMath::RoundToFloat((Player->DefaultMaxHealth - VigorBonus) * MagnitudeOf(EMMOStatus::Vigor));
		const float More = Bonus - VigorBonus;
		if (FMath::IsNearlyZero(More)) { return; }
		VigorBonus = Bonus;
		Player->DefaultMaxHealth += More;
		A.SetAttributeMaxHealth(Player->DefaultMaxHealth);
		if (A.GetHealth() > 0.f) { A.SetAttributeHealth(FMath::Clamp(A.GetHealth() + FMath::Max(0.f, More), 1.f, Player->DefaultMaxHealth)); }
		LastHealth = A.GetHealth();
		return;
	}
	const float Factor = GetDamageDealtFactor();
	const bool bChange = !FMath::IsNearlyEqual(Factor, 1.f);
	if (!bChange && !bStrengthChanged) { return; }
	if (!bStrengthChanged) { BaseAttackDamage = A.GetAttackDamage(); }
	bStrengthChanged = bChange;
	A.SetAttributeAttackDamage(BaseAttackDamage * Factor);
}

void UMMOStatusComponent::SaveLong(TArray<FMMOSavedStatus>& Out) const
{
	Out.Reset();
	for (const FActive& A : Active)
	{
		const float Left = A.EndTime - Now();
		if (A.bLong && Left > 60.f && !MMOGetStatusInfo(A.Type).bHarmful) { Out.Add_GetRef({}).Status = { A.Type, Left, A.Magnitude, 1 }; }
	}
}

void UMMOStatusComponent::RestoreLong(const TArray<FMMOSavedStatus>& In)
{
	for (const FMMOSavedStatus& Saved : In)
	{
		FMMOStatusApply Status = Saved.Status;
		if (int32(Status.Type) >= int32(EMMOStatus::Count) || MMOGetStatusInfo(Status.Type).bHarmful) { continue; }
		Status.Seconds = FMath::Clamp(Status.Seconds, LongSeconds, 4.f * 3600.f);
		Add(Status, GetOwner());
	}
}

void UMMOStatusComponent::ApplySpeed()
{
	AUnitBase* Unit = GetUnit();
	const float Factor = (1.f - FMath::Clamp(MagnitudeOf(EMMOStatus::Slow), 0.f, 0.95f)) * (1.f + MagnitudeOf(EMMOStatus::Swift));
	const bool bChange = !FMath::IsNearlyEqual(Factor, 1.f);
	if (!bChange && !bSpeedChanged) { return; }
	if (!bSpeedChanged) { BaseRunSpeed = Unit->Attributes->GetRunSpeed(); }
	bSpeedChanged = bChange;
	Unit->Attributes->SetAttributeRunSpeed(BaseRunSpeed * Factor);
}

void UMMOStatusComponent::WatchHealth()
{
	AUnitBase* Unit = GetUnit();
	float Health = Unit->Attributes->GetHealth(), Lost = LastHealth - Health;
	// The blows of mobs are dealt by RTSUnitTemplate, which knows nothing of statuses: made good for here.
	if (const float Raw = Lost - Counted; Raw > 0.5f && Unit->IsA<AMMOPlayerCharacter>())
	{
		if (const float Extra = Raw * (GetDamageTakenFactor() - 1.f); !FMath::IsNearlyZero(Extra))
		{
			Health = FMath::Clamp(Health - Extra, 1.f, Unit->Attributes->GetMaxHealth());
			Unit->Attributes->SetAttributeHealth(Health);
			Lost += Extra;
		}
	}
	Counted = 0.f;
	LastHealth = Health;
	if (Lost <= 0.5f) { return; }
	if (Has(EMMOStatus::Sleep)) { Remove(EMMOStatus::Sleep); }
	if (const float Part = MagnitudeOf(EMMOStatus::Thorns); Part > 0.f)
	{
		TArray<AActor*> Near;
		UMMOGameplayAbility::GatherHostilesInRadius(Unit, Unit, Unit->GetActorLocation(), 380.f, Near);
		for (AActor* Attacker : Near) { UMMOGameplayAbility::ApplyEffectDamage(Attacker, -Lost * Part / Near.Num(), Unit); }
	}
}

void UMMOStatusComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	AUnitBase* Unit = GetUnit();
	if (!Unit || !Unit->HasAuthority() || !Unit->Attributes) { SetComponentTickEnabled(false); return; }
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Unit);
	if (Unit->Attributes->GetHealth() <= 0.f || (Player && Player->IsMMODead()))
	{
		PushSeconds = 0.f;
		Clear();
		SetComponentTickEnabled(false);
		return;
	}
	StepPush(DeltaTime);
	WatchHealth();
	if (Has(EMMOStatus::Shield) && Unit->Attributes->GetShield() <= 0.f) { Remove(EMMOStatus::Shield); }

	const float Time = Now();
	// Damage can kill, and dying clears the list: decide first, act afterwards.
	struct FDue { TWeakObjectPtr<AActor> From; float Amount; };
	float Mana = 0.f;
	TArray<FDue, TInlineAllocator<8>> Due;
	for (FActive& A : Active)
	{
		if (!IsPeriodic(A.Type) || Time < A.NextTick) { continue; }
		A.NextTick += 1.f;
		if (A.Type == EMMOStatus::Insight) { Mana += A.Magnitude * A.Stacks; continue; }
		Due.Add({ A.Instigator, (IsDamage(A.Type) ? -1.f : 1.f) * A.Magnitude * A.Stacks });
	}
	bool bAny = false;
	for (int32 i = Active.Num() - 1; i >= 0; --i)
	{
		if (Time >= Active[i].EndTime) { Finish(i); bAny = true; }
	}
	if (bAny) { Publish(); }
	if (Mana > 0.f) { Unit->Attributes->SetAttributeMana(FMath::Min(Unit->Attributes->GetMana() + Mana, Unit->Attributes->GetMaxMana())); }
	for (const FDue& D : Due)
	{
		if (Unit->Attributes->GetHealth() > 0.f) { UMMOGameplayAbility::ApplyEffectDamage(Unit, D.Amount, D.From.Get()); }
	}
	if (Active.IsEmpty() && PushSeconds <= 0.f) { SetComponentTickEnabled(false); }
}

void UMMOStatusComponent::Push(AActor* Actor, const FVector& Direction, float Distance)
{
	AUnitBase* Unit = Cast<AUnitBase>(Actor);
	if (!Unit || !Unit->HasAuthority() || Distance <= 0.f) { return; }
	const FVector Way = Direction.GetSafeNormal2D() * Distance;
	if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Unit))
	{
		if (!Player->GetMount()) { Player->DashTo(Player->GetActorLocation() + Way); }
		return;
	}
	UMMOStatusComponent* Status = FindOrAdd(Unit);
	if (Status->bImmuneToControl) { return; }
	constexpr float Seconds = 0.28f;
	Status->PushVelocity = Way / Seconds;
	Status->PushSeconds = Seconds;
	Status->LastHealth = Unit->Attributes ? Unit->Attributes->GetHealth() : 0.f;
	Status->SetComponentTickInterval(0.f);
	Status->SetComponentTickEnabled(true);
}

void UMMOStatusComponent::StepPush(float DeltaTime)
{
	if (PushSeconds <= 0.f) { return; }
	const float Step = FMath::Min(DeltaTime, PushSeconds);
	PushSeconds -= Step;
	if (PushSeconds <= 0.f) { SetComponentTickInterval(0.1f); }

	AUnitBase* Unit = GetUnit();
	FMassEntityHandle Entity;
	FMassEntityManager* EM = EntityOf(*Unit, Entity);
	FTransformFragment* Place = EM ? EM->GetFragmentDataPtr<FTransformFragment>(Entity) : nullptr;
	if (!Place) { return; }
	const FVector From = Place->GetTransform().GetLocation();
	const FVector To = UMMOPlayerLocomotionProcessor::Slide(*GetWorld(), From, PushVelocity * Step, Unit->GetSimpleCollisionRadius(), Unit->GetSimpleCollisionHalfHeight());
	Place->GetMutableTransform().SetLocation(To);
	if (FMassAgentCharacteristicsFragment* C = EM->GetFragmentDataPtr<FMassAgentCharacteristicsFragment>(Entity)) { C->PositionedTransform.SetLocation(To); }
	Unit->SetActorLocation(To, false, nullptr, ETeleportType::TeleportPhysics);
}
