// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Combat/MMOTargetingComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/PlayerController.h"
#include "EngineUtils.h"

UMMOTargetingComponent::UMMOTargetingComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

APlayerController* UMMOTargetingComponent::GetPC() const
{
	return Cast<APlayerController>(GetOwner());
}

AMMOPlayerCharacter* UMMOTargetingComponent::GetOwnerCharacter() const
{
	const APlayerController* PC = GetPC();
	return PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
}

void UMMOTargetingComponent::BuildCandidateList(TArray<AActor*>& OutCandidates) const
{
	OutCandidates.Reset();

	const APlayerController* PC = GetPC();
	AMMOPlayerCharacter* Self = GetOwnerCharacter();
	if (!PC || !Self)
	{
		return;
	}

	const AUnitBase* SelfUnit = Cast<AUnitBase>(Self);
	const int32 SelfTeam = SelfUnit ? SelfUnit->TeamId : -1;

	FVector ViewLoc;
	FRotator ViewRot;
	PC->GetPlayerViewPoint(ViewLoc, ViewRot);
	const FVector ViewFwd = ViewRot.Vector();

	const float MaxRangeSq = MaxTargetRange * MaxTargetRange;

	for (TActorIterator<AUnitBase> It(Self->GetWorld()); It; ++It)
	{
		AUnitBase* Unit = *It;
		if (!Unit || Unit == Self)
		{
			continue;
		}
		if (Unit->TeamId == SelfTeam)
		{
			continue; // friendly/self team — not a hostile target
		}
		if (!Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f)
		{
			continue; // dead or no attributes
		}

		const FVector ToUnit = Unit->GetActorLocation() - ViewLoc;
		if (ToUnit.SizeSquared() > MaxRangeSq)
		{
			continue;
		}
		if (FVector::DotProduct(ViewFwd, ToUnit.GetSafeNormal()) < FrontalDot)
		{
			continue; // behind the camera
		}

		OutCandidates.Add(Unit);
	}

	// Nearest first, measured from the pawn (not the camera) so melee range feels right.
	const FVector Origin = Self->GetActorLocation();
	OutCandidates.Sort([Origin](const AActor& A, const AActor& B)
	{
		return FVector::DistSquared(Origin, A.GetActorLocation()) < FVector::DistSquared(Origin, B.GetActorLocation());
	});
}

void UMMOTargetingComponent::CycleTarget()
{
	AMMOPlayerCharacter* Self = GetOwnerCharacter();
	if (!Self)
	{
		return;
	}

	TArray<AActor*> Candidates;
	BuildCandidateList(Candidates);
	if (Candidates.Num() == 0)
	{
		ClearTarget();
		return;
	}

	const float Now = Self->GetWorld() ? Self->GetWorld()->GetTimeSeconds() : 0.f;
	const bool bContinueCycle = (Now - LastCycleTime) <= CycleResetSeconds && LastSelected.IsValid();
	LastCycleTime = Now;

	int32 PickIndex = 0;
	if (bContinueCycle)
	{
		const int32 PrevIdx = Candidates.IndexOfByKey(LastSelected.Get());
		PickIndex = (PrevIdx == INDEX_NONE) ? 0 : (PrevIdx + 1) % Candidates.Num();
	}

	AActor* Picked = Candidates[PickIndex];
	LastSelected = Picked;
	Self->Server_SetTarget(Picked);
}

void UMMOTargetingComponent::ClearTarget()
{
	SelectTarget(nullptr);
}

void UMMOTargetingComponent::SelectTarget(AActor* Target)
{
	LastSelected = Target;
	if (AMMOPlayerCharacter* Self = GetOwnerCharacter()) { Self->Server_SetTarget(Target); }
}
