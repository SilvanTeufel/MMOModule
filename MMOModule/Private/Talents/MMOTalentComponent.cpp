// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Talents/MMOTalentComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "GAS/AttributeSetBase.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

UMMOTalentComponent::UMMOTalentComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UMMOTalentComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOTalentComponent, AvailablePoints);
	DOREPLIFETIME(UMMOTalentComponent, Ranks);
	DOREPLIFETIME_CONDITION(UMMOTalentComponent, Specs, COND_OwnerOnly);
}

void UMMOTalentComponent::BeginPlay()
{
	Super::BeginPlay();
	EnsureSized();
}

void UMMOTalentComponent::EnsureSized()
{
	if (Ranks.Num() < MMOTalents::Num)
	{
		Ranks.SetNumZeroed(MMOTalents::Num);
	}
	if (Specs.Num() < NumSpecSlots)
	{
		Specs.SetNum(NumSpecSlots);
	}
}

AMMOPlayerCharacter* UMMOTalentComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

int32 UMMOTalentComponent::GetRank(EMMOTalent Talent) const
{
	const int32 Idx = (int32)Talent;
	return Ranks.IsValidIndex(Idx) ? Ranks[Idx] : 0;
}

bool UMMOTalentComponent::CanInvest(EMMOTalent Talent) const
{
	return AvailablePoints > 0 && GetRank(Talent) < MaxRankPerTalent && (int32)Talent < MMOTalents::Num;
}

void UMMOTalentComponent::GrantPoints(int32 Count)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Count <= 0)
	{
		return;
	}
	AvailablePoints += Count;
	SyncToLevelData();
	UE_LOG(LogMMO, Log, TEXT("Talents: granted %d point(s) (now %d available)."), Count, AvailablePoints);
}

bool UMMOTalentComponent::InvestTalent(EMMOTalent Talent)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !CanInvest(Talent))
	{
		return false;
	}
	EnsureSized();
	Ranks[(int32)Talent] += 1;
	--AvailablePoints;
	ApplyStatFold();     // Vitality/Wisdom -> Default* (Strength/Haste/Regen are read live)
	SyncToLevelData();
	UE_LOG(LogMMO, Log, TEXT("Talents: invested into %s (rank %d, %d left)."),
		*MMOGetTalentName(Talent).ToString(), GetRank(Talent), AvailablePoints);
	return true;
}

void UMMOTalentComponent::ResetTalents()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	EnsureSized();
	int32 Spent = 0;
	for (uint8& R : Ranks) { Spent += R; R = 0; }
	AvailablePoints += Spent;
	ApplyStatFold();
	SyncToLevelData();
	UE_LOG(LogMMO, Log, TEXT("Talents: reset — refunded %d point(s)."), Spent);
}

void UMMOTalentComponent::ApplyStatFold()
{
	AMMOPlayerCharacter* P = GetPlayer();
	if (!P || !P->Attributes)
	{
		return;
	}
	EnsureSized();
	// Target contribution from the current ranks; apply only the delta so this is idempotent (matches the
	// progression/item Default*-fold pattern — reset and restore never double-count).
	const float TargetHealth = GetRank(EMMOTalent::Vitality) * MMOTalents::HealthPerRank;
	const float TargetMana = GetRank(EMMOTalent::Wisdom) * MMOTalents::ManaPerRank;
	const float DeltaHealth = TargetHealth - HealthFolded; // compute BEFORE updating the folded totals
	const float DeltaMana = TargetMana - ManaFolded;

	P->DefaultMaxHealth = FMath::Max(1.f, P->DefaultMaxHealth + DeltaHealth);
	P->DefaultMaxMana = FMath::Max(0.f, P->DefaultMaxMana + DeltaMana);
	HealthFolded = TargetHealth;
	ManaFolded = TargetMana;

	P->Attributes->SetAttributeMaxHealth(P->DefaultMaxHealth);
	P->Attributes->SetAttributeMaxMana(P->DefaultMaxMana);
	// Grow current health/mana by the gain (so investing Vitality/Wisdom mid-fight also heals that much),
	// never exceeding the new maxima; a negative delta (reset) just re-clamps.
	P->Attributes->SetAttributeHealth(FMath::Clamp(P->Attributes->GetHealth() + FMath::Max(0.f, DeltaHealth), 1.f, P->DefaultMaxHealth));
	P->Attributes->SetAttributeMana(FMath::Clamp(P->Attributes->GetMana() + FMath::Max(0.f, DeltaMana), 0.f, P->DefaultMaxMana));
}

void UMMOTalentComponent::SyncToLevelData()
{
	// Mirror into the RTST LevelData so its widgets/systems see a consistent point pool.
	AMMOPlayerCharacter* P = GetPlayer();
	if (!P)
	{
		return;
	}
	int32 Used = 0;
	for (uint8 R : Ranks) { Used += R; }
	const FLevelData& LD = P->LevelData;
	P->SetLevelData(LD.Experience, LD.CharacterLevel, AvailablePoints, Used, LD.AbilityPoints, LD.UsedAbilityPoints);
}

float UMMOTalentComponent::GetAbilityDamageMultiplier() const
{
	return 1.f + GetRank(EMMOTalent::Strength) * MMOTalents::DamagePctPerRank;
}

float UMMOTalentComponent::GetCooldownMultiplier() const
{
	const float Reduction = FMath::Min(MMOTalents::MaxHastePct, GetRank(EMMOTalent::Haste) * MMOTalents::HastePctPerRank);
	return 1.f - Reduction;
}

float UMMOTalentComponent::GetBonusHealthRegen() const
{
	return GetRank(EMMOTalent::Regeneration) * MMOTalents::RegenPerRank;
}

bool UMMOTalentComponent::IsSpecSlotSet(int32 Slot) const
{
	return Specs.IsValidIndex(Slot) && Specs[Slot].bSet;
}

void UMMOTalentComponent::SaveSpecToSlot(int32 Slot)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	EnsureSized();
	if (!Specs.IsValidIndex(Slot))
	{
		return;
	}
	Specs[Slot].Name = FName(*FString::Printf(TEXT("Spec %d"), Slot + 1));
	Specs[Slot].Ranks = Ranks;
	Specs[Slot].bSet = true;
	UE_LOG(LogMMO, Log, TEXT("Talents: saved current build to spec slot %d."), Slot);
}

bool UMMOTalentComponent::ApplySpecSlot(int32 Slot)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || !IsSpecSlotSet(Slot))
	{
		return false;
	}
	const FMMOTalentSpec Spec = Specs[Slot];
	int32 Needed = 0;
	for (uint8 R : Spec.Ranks) { Needed += R; }

	// Reset gives back every spent point; the saved build was affordable when created, so at the same or
	// higher level it still fits.
	ResetTalents();
	if (AvailablePoints < Needed)
	{
		UE_LOG(LogMMO, Warning, TEXT("Talents: spec %d needs %d points, have %d — applied partially."), Slot, Needed, AvailablePoints);
	}
	EnsureSized();
	for (int32 i = 0; i < MMOTalents::Num && i < Spec.Ranks.Num(); ++i)
	{
		const int32 Want = FMath::Min((int32)Spec.Ranks[i], MaxRankPerTalent);
		while (Ranks[i] < Want && AvailablePoints > 0)
		{
			Ranks[i] += 1;
			--AvailablePoints;
		}
	}
	ApplyStatFold();
	SyncToLevelData();
	UE_LOG(LogMMO, Log, TEXT("Talents: applied spec slot %d."), Slot);
	return true;
}

void UMMOTalentComponent::Server_SaveSpecToSlot_Implementation(int32 Slot) { SaveSpecToSlot(Slot); }
void UMMOTalentComponent::Server_ApplySpecSlot_Implementation(int32 Slot) { ApplySpecSlot(Slot); }

void UMMOTalentComponent::RestoreTalents(int32 InPoints, const TArray<uint8>& InRanks, const TArray<FMMOTalentSpec>& InSpecs)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	Ranks = InRanks;
	Specs = InSpecs;
	EnsureSized();
	AvailablePoints = FMath::Max(0, InPoints);
	ApplyStatFold();
	SyncToLevelData();
	UE_LOG(LogMMO, Log, TEXT("Talents restored: %d points, ranks V%d/W%d/S%d/H%d/R%d."),
		AvailablePoints, GetRank(EMMOTalent::Vitality), GetRank(EMMOTalent::Wisdom),
		GetRank(EMMOTalent::Strength), GetRank(EMMOTalent::Haste), GetRank(EMMOTalent::Regeneration));
}

void UMMOTalentComponent::Server_InvestTalent_Implementation(EMMOTalent Talent) { InvestTalent(Talent); }
void UMMOTalentComponent::Server_ResetTalents_Implementation() { ResetTalents(); }
