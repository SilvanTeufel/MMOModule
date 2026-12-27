// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Visual/MMOCrowdBodyComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "Status/MMOStatusComponent.h"
#include "System/MMOServerUnit.h"
#include "Visual/MMOCrowdLook.h"
#include "Visual/MMOCrowdSubsystem.h"

void UMMOCrowdBodyComponent::BeginPlay()
{
	Super::BeginPlay();
	LastLocation = GetOwner()->GetActorLocation();
	if (MMOCrowd::AreMobsBaked() && Look && GetUnit()) { MMOServerUnit::RemoveSkeleton(*GetUnit()); }
	// None on a dedicated server.
	if (UMMOCrowdSubsystem* Crowd = GetWorld()->GetSubsystem<UMMOCrowdSubsystem>()) { Crowd->AddBody(this); }
}

void UMMOCrowdBodyComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UMMOCrowdSubsystem* Crowd = GetWorld()->GetSubsystem<UMMOCrowdSubsystem>()) { Crowd->RemoveBody(this); }
	Super::EndPlay(Reason);
}

AUnitBase* UMMOCrowdBodyComponent::GetUnit() const
{
	return Cast<AUnitBase>(GetOwner());
}

bool UMMOCrowdBodyComponent::IsDead() const
{
	const AUnitBase* Unit = GetUnit();
	return !Unit || Unit->UnitState == UnitData::Dead
		|| (Unit->Attributes && Unit->Attributes->GetMaxHealth() > 0.f && Unit->Attributes->GetHealth() <= 0.f);
}

FVector4f UMMOCrowdBodyComponent::Animate(float DeltaTime, double Now)
{
	const FVector Here = GetOwner()->GetActorLocation();
	if (DeltaTime > UE_SMALL_NUMBER)
	{
		Pace = FMath::FInterpTo(Pace, float(FVector::Dist2D(Here, LastLocation)) / DeltaTime, DeltaTime, 6.f);
	}
	LastLocation = Here;

	const auto Seconds = [](const FIntPoint& Range) { return double(Range.Y - Range.X + 1) / UMMOCrowdLook::SampleRate; };
	const auto Has = [](const FIntPoint& Range) { return Range.Y > Range.X; };
	// The material loops over the world's time. This offset makes a loop begin at Start.
	const auto Once = [&Seconds](const FIntPoint& Range, double Start)
	{
		const double Length = Seconds(Range);
		return FVector4f(float(Length - FMath::Fmod(Start, Length)), 1.f, float(Range.X), float(Range.Y));
	};

	const auto LieDown = [&](double& Start)
	{
		if (Start < 0.0) { Start = Now; }
		// Stop a frame early, else the first one of the next round flashes up.
		if (Now - Start > Seconds(Look->Death) - 2.0 / UMMOCrowdLook::SampleRate) { return FVector4f(0.f, 1.f, float(Look->Death.Y), float(Look->Death.Y)); }
		return Once(Look->Death, Start);
	};
	if (IsDead() && Has(Look->Death))
	{
		// Who is killed asleep already lies there.
		if (DeathStart < 0.0 && SleepStart >= 0.0) { DeathStart = SleepStart; }
		return LieDown(DeathStart);
	}
	DeathStart = -1.0;
	const UMMOStatusComponent* Status = UMMOStatusComponent::Find(GetOwner());
	if (Status && Status->Has(EMMOStatus::Sleep) && Has(Look->Death)) { return LieDown(SleepStart); }
	SleepStart = -1.0;
	if (Status && Status->Has(EMMOStatus::Stun)) // sways slowly on the spot
	{
		AttackStart = -1.0;
		return FVector4f((GetUniqueID() % 97) * 0.13f, 0.35f, float(Look->Idle.X), float(Look->Idle.Y));
	}

	if (Has(Look->Attack))
	{
		const double Length = Seconds(Look->Attack);
		const bool bSwinging = AttackStart >= 0.0 && Now - AttackStart < Length - 1.0 / UMMOCrowdLook::SampleRate;
		if (!bSwinging) { AttackStart = GetUnit()->UnitState == UnitData::Attack ? Now : -1.0; }
		if (AttackStart >= 0.0 && Pace < 60.f) { return Once(Look->Attack, AttackStart); }
	}
	const bool bRuns = Pace > Look->RunAbove * (Gait == 2 ? 0.88f : 1.f), bWalks = !bRuns && Pace > (Gait == 1 ? 20.f : 30.f);
	const float Natural = bRuns ? Look->RunSpeed : bWalks ? Look->WalkSpeed : 0.f;
	if (Phase < 0.0) { Phase = (GetUniqueID() % 97) * 0.13; }
	if (Natural > 0.f)
	{
		// The feet follow the ground: counted here, because a rate that changes would make the material jump.
		const FIntPoint Steps = bRuns ? Look->Run : Look->Walk;
		const double Length = Seconds(Steps), Rate = FMath::Clamp(Pace * float(1.0 / FMath::Max(0.1, GetUnit()->GetMesh()->GetComponentScale().X)) / Natural, 0.5f, 1.8f);
		Gait = bRuns ? 2 : 1;
		Phase = FMath::Fmod(Phase + DeltaTime * Rate, Length);
		// (Now + Offset) * Rate has to be the phase, in every frame anew.
		const double Offset = Phase - FMath::Fmod(Now, Length);
		return FVector4f(float(Offset < 0.0 ? Offset + Length : Offset), 1.f, float(Steps.X), float(Steps.Y));
	}
	Gait = 0;
	const FIntPoint Range = bRuns ? Look->Run : bWalks ? Look->Walk : Look->Idle;
	return FVector4f((GetUniqueID() % 97) * 0.13f, 1.f, float(Range.X), float(Range.Y)); // the offset keeps a crowd from marching in step
}
