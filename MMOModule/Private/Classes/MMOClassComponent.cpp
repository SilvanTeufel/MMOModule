// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Classes/MMOClassComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Net/UnrealNetwork.h"
#include "Progression/MMOProgressionComponent.h"
#include "UObject/ConstructorHelpers.h"

UMMOClassComponent::UMMOClassComponent()
{
	SetIsReplicatedByDefault(true);
	static ConstructorHelpers::FObjectFinder<UMMOClassSet> Found(TEXT("/MMOModule/MMOModule/Classes/DA_MMO_Classes.DA_MMO_Classes"));
	ClassSet = Found.Object;
}

void UMMOClassComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UMMOClassComponent, Ranks, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOClassComponent, MainBranches, COND_SkipOwner);
}

AMMOPlayerCharacter* UMMOClassComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

UMMOClassData* UMMOClassComponent::GetClassData(int32 Class) const
{
	return ClassSet && ClassSet->Classes.IsValidIndex(Class) ? ClassSet->Classes[Class].Get() : nullptr;
}

int32 UMMOClassComponent::GetCurrentIndex() const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || !ClassSet) { return INDEX_NONE; }
	const EMMOWeaponStyle Style = Player->GetWeaponStyle();
	return ClassSet->Classes.IndexOfByPredicate([Style](const TObjectPtr<UMMOClassData>& Class) { return Class && Class->WeaponStyles.Contains(Style); });
}

TConstArrayView<uint8> UMMOClassComponent::RanksOf(int32 Class) const
{
	const int32 First = Class * MaxTalents;
	return Class >= 0 && Ranks.Num() >= First + MaxTalents ? TConstArrayView<uint8>(&Ranks[First], MaxTalents) : TConstArrayView<uint8>();
}

const FMMOSpell* UMMOClassComponent::GetSpell(int32 Class, int32 Spell) const
{
	const UMMOClassData* Data = GetClassData(Class);
	if (!Data || !Data->GetBase(Spell)) { return nullptr; }
	const int32 Key = Class * 100 + Spell;
	const FMMOSpell* Known = Resolved.Find(Key);
	return Known ? Known : &Resolved.Add(Key, Data->Resolve(Spell, RanksOf(Class)));
}

int32 UMMOClassComponent::IndexOfSlot(int32 Class, int32 Slot) const
{
	const UMMOClassData* Data = GetClassData(Class);
	return Data ? Data->IndexOfSlot(Slot, GetMainBranch(Class)) : INDEX_NONE;
}

void UMMOClassComponent::OnRep_Ranks()
{
	Resolved.Reset();
	if (GetOwnerRole() == ROLE_Authority)
	{
		MainBranches.SetNumZeroed(NumClasses());
		for (int32 c = 0; c < MainBranches.Num(); ++c) { MainBranches[c] = uint8(GetMainBranch(c) + 1); }
	}
}

int32 UMMOClassComponent::GetRank(int32 Class, int32 Talent) const
{
	const TConstArrayView<uint8> Own = RanksOf(Class);
	return Own.IsValidIndex(Talent) ? Own[Talent] : 0;
}

int32 UMMOClassComponent::GetSpent(int32 Class, int32 Branch) const
{
	const UMMOClassData* Data = GetClassData(Class);
	int32 Spent = 0;
	for (int32 t = 0; Data && t < Data->NumTalents(); ++t)
	{
		int32 In = 0;
		Data->GetTalent(t, &In);
		if (Branch < 0 || In == Branch) { Spent += GetRank(Class, t); }
	}
	return Spent;
}

int32 UMMOClassComponent::GetFreePoints(int32 Class) const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const int32 Level = Player && Player->GetProgression() ? Player->GetProgression()->Level : 1;
	return GetClassData(Class) ? FMath::Max(0, StartPoints + FMath::Max(0, Level - 1) * PointsPerLevel - GetSpent(Class)) : 0;
}

bool UMMOClassComponent::CanInvest(int32 Class, int32 Talent) const
{
	const UMMOClassData* Data = GetClassData(Class);
	int32 Branch = 0;
	const FMMOClassTalent* T = Data && Talent < MaxTalents ? Data->GetTalent(Talent, &Branch) : nullptr;
	return T && GetFreePoints(Class) > 0 && GetRank(Class, Talent) < T->MaxRank && GetSpent(Class, Branch) >= T->NeedsPoints;
}

int32 UMMOClassComponent::GetMainBranch(int32 Class) const
{
	if (GetOwnerRole() == ROLE_SimulatedProxy) { return MainBranches.IsValidIndex(Class) ? int32(MainBranches[Class]) - 1 : INDEX_NONE; }
	const UMMOClassData* Data = GetClassData(Class);
	int32 Best = INDEX_NONE, Most = 0;
	for (int32 b = 0; Data && b < Data->Branches.Num(); ++b)
	{
		if (const int32 Spent = GetSpent(Class, b); Spent > Most) { Most = Spent; Best = b; }
	}
	return Best;
}

bool UMMOClassComponent::Invest(int32 Class, int32 Talent)
{
	if (!GetOwner()->HasAuthority() || !CanInvest(Class, Talent)) { return false; }
	if (Ranks.Num() < NumClasses() * MaxTalents) { Ranks.SetNumZeroed(NumClasses() * MaxTalents); }
	++Ranks[Class * MaxTalents + Talent];
	OnRep_Ranks();
	return true;
}

void UMMOClassComponent::ResetClass(int32 Class)
{
	if (!GetOwner()->HasAuthority() || RanksOf(Class).IsEmpty()) { return; }
	FMemory::Memzero(&Ranks[Class * MaxTalents], MaxTalents);
	OnRep_Ranks();
}

void UMMOClassComponent::Server_Invest_Implementation(int32 Class, int32 Talent) { Invest(Class, Talent); }
void UMMOClassComponent::Server_ResetClass_Implementation(int32 Class) { ResetClass(Class); }

void UMMOClassComponent::Save(TMap<FName, int32>& Out) const
{
	Out.Reset();
	for (int32 c = 0; c < NumClasses(); ++c)
	{
		const UMMOClassData* Data = GetClassData(c);
		for (int32 t = 0; Data && t < Data->NumTalents(); ++t)
		{
			if (const int32 Rank = GetRank(c, t)) { Out.Add(*FString::Printf(TEXT("%s.%s"), *Data->Id.ToString(), *Data->GetTalent(t)->Id.ToString()), Rank); }
		}
	}
}

void UMMOClassComponent::Restore(const TMap<FName, int32>& In)
{
	Ranks.Reset();
	OnRep_Ranks();
	for (int32 c = 0; c < NumClasses(); ++c)
	{
		const UMMOClassData* Data = GetClassData(c);
		// From the top down, as the conditions of the tree demand.
		for (bool bAny = true; Data && bAny;)
		{
			bAny = false;
			for (int32 t = 0; t < Data->NumTalents(); ++t)
			{
				const int32* Wanted = In.Find(*FString::Printf(TEXT("%s.%s"), *Data->Id.ToString(), *Data->GetTalent(t)->Id.ToString()));
				while (Wanted && GetRank(c, t) < *Wanted && Invest(c, t)) { bAny = true; }
			}
		}
	}
}
