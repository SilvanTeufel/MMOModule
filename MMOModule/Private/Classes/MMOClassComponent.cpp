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
	DOREPLIFETIME_CONDITION(UMMOClassComponent, ChosenClass, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOClassComponent, ChosenBranches, COND_OwnerOnly);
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
	if (const int32 Chosen = FindClass(ChosenClass); Chosen != INDEX_NONE) { return Chosen; }
	const EMMOWeaponStyle Style = Player->GetWeaponStyle();
	return ClassSet->Classes.IndexOfByPredicate([Style](const TObjectPtr<UMMOClassData>& Class) { return Class && Class->WeaponStyles.Contains(Style); });
}

int32 UMMOClassComponent::FindClass(FName Id) const
{
	return ClassSet && !Id.IsNone() ? ClassSet->Classes.IndexOfByPredicate([Id](const TObjectPtr<UMMOClassData>& Class) { return Class && Class->Id == Id; }) : INDEX_NONE;
}

void UMMOClassComponent::ChooseClass(FName Id)
{
	if (GetOwner()->HasAuthority()) { ChosenClass = FindClass(Id) != INDEX_NONE ? Id : FName(); }
}

void UMMOClassComponent::SettleClass()
{
	if (FindClass(ChosenClass) != INDEX_NONE || !GetOwner()->HasAuthority()) { return; }
	const UMMOClassData* Data = GetClassData(FMath::Max(0, GetCurrentIndex()));
	if (Data) { ChooseClass(Data->Id); }
}

bool UMMOClassComponent::AllowsWeapon(EMMOWeaponStyle Style) const
{
	const UMMOClassData* Data = GetClassData(FindClass(ChosenClass));
	return !Data || Data->WeaponStyles.Contains(Style);
}

TConstArrayView<uint8> UMMOClassComponent::RanksOf(int32 Class) const
{
	const int32 First = Class * MaxTalents;
	return Class >= 0 && Ranks.Num() >= First + MaxTalents ? TConstArrayView<uint8>(&Ranks[First], MaxTalents) : TConstArrayView<uint8>();
}

const FMMOSpell* UMMOClassComponent::GetSpell(int32 Class, int32 Spell) const
{
	if (ClassSet && Class == NumClasses())
	{
		const FMMORace* Race = GetPlayer() ? GetPlayer()->GetRace() : nullptr;
		return Race && Race->Spells.IsValidIndex(Spell) ? &Race->Spells[Spell] : nullptr;
	}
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

bool UMMOClassComponent::FindSlot(int32 Slot, int32& OutClass, int32& OutSpell) const
{
	OutClass = GetCurrentIndex();
	const UMMOClassData* Data = GetClassData(OutClass);
	if (!Data) { return false; }
	if (Slot >= Data->Spells.Num() && Slot < UMMOClassData::MaxSpells)
	{
		OutSpell = Slot - Data->Spells.Num();
		OutClass = NumClasses();
		return GetSpell(OutClass, OutSpell) != nullptr;
	}
	OutSpell = IndexOfSlot(OutClass, Slot);
	return OutSpell != INDEX_NONE;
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

bool UMMOClassComponent::LeadsTo(int32 Class, int32 Talent, const FMMOClassTalent& Next) const
{
	const UMMOClassData* Data = GetClassData(Class);
	const FMMOClassTalent* T = Data ? Data->GetTalent(Talent) : nullptr;
	return T && GetRank(Class, Talent) >= FMath::Clamp(Next.RequiredRank, 1, T->MaxRank);
}

bool UMMOClassComponent::IsOpen(int32 Class, int32 Talent) const
{
	const UMMOClassData* Data = GetClassData(Class);
	int32 Branch = 0;
	const FMMOClassTalent* T = Data ? Data->GetTalent(Talent, &Branch) : nullptr;
	if (!T || GetSpent(Class, Branch) < T->NeedsPoints) { return false; }
	return T->Requires.IsEmpty() || T->Requires.ContainsByPredicate([&](FName Before) { return LeadsTo(Class, Data->FindTalent(Branch, Before), *T); });
}

bool UMMOClassComponent::CanInvest(int32 Class, int32 Talent) const
{
	const UMMOClassData* Data = GetClassData(Class);
	const FMMOClassTalent* T = Data && Talent < MaxTalents ? Data->GetTalent(Talent) : nullptr;
	return T && GetFreePoints(Class) > 0 && GetRank(Class, Talent) < T->MaxRank && IsOpen(Class, Talent);
}

int32 UMMOClassComponent::GetMainBranch(int32 Class) const
{
	if (GetOwnerRole() == ROLE_SimulatedProxy) { return MainBranches.IsValidIndex(Class) ? int32(MainBranches[Class]) - 1 : INDEX_NONE; }
	if (IsBranchChosen(Class)) { return int32(ChosenBranches[Class]) - 1; }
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
	if (GetOwner()->HasAuthority() && GetClassData(Class)) { SetRanks(Class, {}); }
}

void UMMOClassComponent::SetRanks(int32 Class, TConstArrayView<uint8> To)
{
	if (Ranks.Num() < NumClasses() * MaxTalents) { Ranks.SetNumZeroed(NumClasses() * MaxTalents); }
	for (int32 t = 0; t < MaxTalents; ++t) { Ranks[Class * MaxTalents + t] = To.IsValidIndex(t) ? To[t] : 0; }
	OnRep_Ranks();
}

bool UMMOClassComponent::ChooseBranch(int32 Class, int32 Branch)
{
	const UMMOClassData* Data = GetClassData(Class);
	if (!GetOwner()->HasAuthority() || !Data || !Data->Branches.IsValidIndex(Branch)) { return false; }
	const int32 Before = GetMainBranch(Class);
	if (ChosenBranches.Num() < NumClasses()) { ChosenBranches.SetNumZeroed(NumClasses()); }
	ChosenBranches[Class] = uint8(Branch + 1);
	if (Before != INDEX_NONE && Before != Branch)
	{
		Resting.Add(Class * UMMOClassData::MaxBranches + Before, TArray<uint8>(RanksOf(Class)));
		TArray<uint8> Own;
		Resting.RemoveAndCopyValue(Class * UMMOClassData::MaxBranches + Branch, Own);
		SetRanks(Class, Own);
	}
	else { OnRep_Ranks(); }
	return true;
}

void UMMOClassComponent::Server_ChooseBranch_Implementation(int32 Class, int32 Branch)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || Branch == GetMainBranch(Class) && IsBranchChosen(Class)) { return; }
	if (Player->IsMMODead() || Player->IsCasting() || Player->GetSyncedTimeSeconds() - Player->GetLastFightTime() < 6.f)
	{
		Player->Client_Notice(NSLOCTEXT("MMO", "BranchFight", "Not during a fight."));
		return;
	}
	ChooseBranch(Class, Branch);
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
			for (int32 b = 0; b < UMMOClassData::MaxBranches; ++b)
			{
				const TArray<uint8>* Rests = Resting.Find(c * UMMOClassData::MaxBranches + b);
				if (Rests && Rests->IsValidIndex(t) && (*Rests)[t]) { Out.Add(*FString::Printf(TEXT("%s#%d.%s"), *Data->Id.ToString(), b, *Data->GetTalent(t)->Id.ToString()), (*Rests)[t]); }
			}
		}
		if (Data && IsBranchChosen(c)) { Out.Add(*(Data->Id.ToString() + TEXT(".#")), ChosenBranches[c]); }
	}
}

void UMMOClassComponent::Restore(const TMap<FName, int32>& In)
{
	Ranks.Reset();
	Resting.Reset();
	ChosenBranches.Reset();
	OnRep_Ranks();
	for (int32 c = 0; c < NumClasses(); ++c)
	{
		const UMMOClassData* Data = GetClassData(c);
		if (!Data) { continue; }
		auto Spend = [&](const FString& Prefix)
		{
			// From the top down, as the conditions of the tree demand.
			for (bool bAny = true; bAny;)
			{
				bAny = false;
				for (int32 t = 0; t < Data->NumTalents(); ++t)
				{
					const int32* Wanted = In.Find(*(Prefix + TEXT(".") + Data->GetTalent(t)->Id.ToString()));
					while (Wanted && GetRank(c, t) < *Wanted && Invest(c, t)) { bAny = true; }
				}
			}
		};
		// Those at rest go through the same check, and then make room for the active one.
		for (int32 b = 0; b < UMMOClassData::MaxBranches; ++b)
		{
			Spend(FString::Printf(TEXT("%s#%d"), *Data->Id.ToString(), b));
			if (GetSpent(c) > 0)
			{
				Resting.Add(c * UMMOClassData::MaxBranches + b, TArray<uint8>(RanksOf(c)));
				SetRanks(c, {});
			}
		}
		Spend(Data->Id.ToString());
		if (const int32* Chosen = In.Find(*(Data->Id.ToString() + TEXT(".#"))); Chosen && Data->Branches.IsValidIndex(*Chosen - 1))
		{
			if (ChosenBranches.Num() < NumClasses()) { ChosenBranches.SetNumZeroed(NumClasses()); }
			ChosenBranches[c] = uint8(*Chosen);
			OnRep_Ranks();
		}
	}
}
