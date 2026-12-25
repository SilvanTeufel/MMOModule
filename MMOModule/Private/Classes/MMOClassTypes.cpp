// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Classes/MMOClassTypes.h"

#define LOCTEXT_NAMESPACE "MMOClass"

int32 UMMOClassData::NumTalents() const
{
	int32 Num = 0;
	for (const FMMOClassBranch& Branch : Branches) { Num += Branch.Talents.Num(); }
	return Num;
}

const FMMOClassTalent* UMMOClassData::GetTalent(int32 Index, int32* OutBranch) const
{
	for (int32 b = 0; b < Branches.Num() && Index >= 0; ++b)
	{
		if (Branches[b].Talents.IsValidIndex(Index))
		{
			if (OutBranch) { *OutBranch = b; }
			return &Branches[b].Talents[Index];
		}
		Index -= Branches[b].Talents.Num();
	}
	return nullptr;
}

namespace
{
	void Raise(TArray<FMMOStatusApply>& List, const FMMOStatusApply& Status, float Magnitude)
	{
		FMMOStatusApply* Known = List.FindByPredicate([&Status](const FMMOStatusApply& S) { return S.Type == Status.Type; });
		if (!Known) { Known = &List.Add_GetRef(Status); Known->Magnitude = 0.f; }
		Known->Magnitude += Magnitude;
		Known->Seconds = FMath::Max(Known->Seconds, Status.Seconds);
	}
}

const FMMOSpell* UMMOClassData::GetBase(int32 Index) const
{
	const TArray<FMMOSpell>* List = &Spells;
	if (Index >= MaxSpells)
	{
		Index -= MaxSpells;
		const int32 Branch = Index / MaxBuffs - 1;
		if (Branch >= Branches.Num()) { return nullptr; }
		List = Branch < 0 ? &Buffs : &Branches[Branch].Buffs;
		Index %= MaxBuffs;
	}
	return List->IsValidIndex(Index) ? &(*List)[Index] : nullptr;
}

int32 UMMOClassData::NumBuffs(int32 Branch) const
{
	Branch = FMath::Max(0, Branch);
	return FMath::Min<int32>(MaxBuffs, Buffs.Num()) + (Branches.IsValidIndex(Branch) ? FMath::Min<int32>(MaxBuffs, Branches[Branch].Buffs.Num()) : 0);
}

int32 UMMOClassData::IndexOfSlot(int32 Slot, int32 Branch) const
{
	if (Slot < MaxSpells) { return Spells.IsValidIndex(Slot) ? Slot : INDEX_NONE; }
	Slot -= MaxSpells;
	if (Slot >= NumBuffs(Branch)) { return INDEX_NONE; }
	const int32 Own = FMath::Min<int32>(MaxBuffs, Buffs.Num());
	return MaxSpells + (Slot < Own ? Slot : MaxBuffs * (1 + FMath::Max(0, Branch)) + Slot - Own);
}

FMMOSpell UMMOClassData::Resolve(int32 Index, TConstArrayView<uint8> Ranks) const
{
	const FMMOSpell* Found = GetBase(Index);
	if (!Found) { return FMMOSpell(); }
	const FMMOSpell& Base = *Found;
	FMMOSpell S = Base;
	float Duration = 1.f, Power = 1.f;
	for (int32 t = 0; t < Ranks.Num(); ++t)
	{
		const FMMOClassTalent* Talent = Ranks[t] > 0 ? GetTalent(t) : nullptr;
		if (!Talent || (Talent->Spell >= 0 && Talent->Spell != Index)) { continue; }
		const float V = Talent->PerRank * Ranks[t];
		switch (Talent->Effect)
		{
		case EMMOTalentEffect::Damage: S.Damage += Base.Damage * V; S.WeaponPart += Base.IsFriendly() ? 0.f : Base.WeaponPart * V; break;
		case EMMOTalentEffect::Heal: S.Heal += Base.Heal * V; S.WeaponPart += Base.IsFriendly() ? Base.WeaponPart * V : 0.f; break;
		case EMMOTalentEffect::Radius: S.Radius += Base.Radius * V; break;
		case EMMOTalentEffect::Range: S.Range += Base.Range * V; break;
		case EMMOTalentEffect::StatusDuration: Duration += V; break;
		case EMMOTalentEffect::StatusPower: Power += V; break;
		case EMMOTalentEffect::Cooldown: S.Cooldown -= Base.Cooldown * V; break;
		case EMMOTalentEffect::CastTime: S.CastTime -= Base.CastTime * V; break;
		case EMMOTalentEffect::ManaCost: S.ManaCost -= Base.ManaCost * V; break;
		case EMMOTalentEffect::Targets: S.MaxTargets += FMath::RoundToInt(V); break;
		case EMMOTalentEffect::Angle: S.Angle += V; break;
		case EMMOTalentEffect::Pulses: S.Pulses += FMath::RoundToInt(V); break;
		case EMMOTalentEffect::Knockback: S.Knockback += V; break;
		case EMMOTalentEffect::LifeSteal: S.LifeSteal += V; break;
		case EMMOTalentEffect::Execute: S.ExecuteBonus += V; break;
		case EMMOTalentEffect::Behind: S.BehindBonus += V; break;
		case EMMOTalentEffect::AddStatus: Raise(S.Statuses, Talent->Status, V); break;
		case EMMOTalentEffect::AddSelfStatus: Raise(S.SelfStatuses, Talent->Status, V); break;
		}
	}
	S.Cooldown = FMath::Max(Base.Cooldown * 0.3f, S.Cooldown);
	S.CastTime = FMath::Max(0.f, S.CastTime);
	S.ManaCost = FMath::Max(0.f, S.ManaCost);
	S.Angle = FMath::Min(S.Angle, 360.f);
	for (TArray<FMMOStatusApply>* List : { &S.Statuses, &S.SelfStatuses })
	{
		for (FMMOStatusApply& Status : *List) { Status.Seconds *= Duration; Status.Magnitude *= Power; }
	}
	return S;
}

FText UMMOClassData::DescribeTalent(int32 Index, int32 Rank) const
{
	const FMMOClassTalent* T = GetTalent(Index);
	if (!T) { return FText::GetEmpty(); }
	const float V = T->PerRank * FMath::Max(1, Rank);
	const FText Whom = Spells.IsValidIndex(T->Spell) ? Spells[T->Spell].DisplayName : LOCTEXT("AllSpells", "Alle Fähigkeiten");
	const FText Percent = FText::AsNumber(FMath::RoundToInt(V * 100.f)), Number = FText::AsNumber(FMath::RoundToInt(V));
	FText What;
	switch (T->Effect)
	{
	case EMMOTalentEffect::Damage: What = FText::Format(LOCTEXT("Damage", "+{0} % Schaden"), Percent); break;
	case EMMOTalentEffect::Heal: What = FText::Format(LOCTEXT("Heal", "+{0} % Heilung"), Percent); break;
	case EMMOTalentEffect::Radius: What = FText::Format(LOCTEXT("Radius", "+{0} % Radius"), Percent); break;
	case EMMOTalentEffect::Range: What = FText::Format(LOCTEXT("Range", "+{0} % Reichweite"), Percent); break;
	case EMMOTalentEffect::StatusDuration: What = FText::Format(LOCTEXT("Duration", "Wirkungen halten {0} % länger"), Percent); break;
	case EMMOTalentEffect::StatusPower: What = FText::Format(LOCTEXT("Power", "Wirkungen sind {0} % stärker"), Percent); break;
	case EMMOTalentEffect::Cooldown: What = FText::Format(LOCTEXT("Cooldown", "-{0} % Abklingzeit"), Percent); break;
	case EMMOTalentEffect::CastTime: What = FText::Format(LOCTEXT("CastTime", "-{0} % Zauberzeit"), Percent); break;
	case EMMOTalentEffect::ManaCost: What = FText::Format(LOCTEXT("ManaCost", "-{0} % Manakosten"), Percent); break;
	case EMMOTalentEffect::Targets: What = FText::Format(LOCTEXT("Targets", "+{0} {0}|plural(one=Ziel,other=Ziele)"), FMath::RoundToInt(V)); break;
	case EMMOTalentEffect::Angle: What = FText::Format(LOCTEXT("Angle", "{0} Grad breiter"), Number); break;
	case EMMOTalentEffect::Pulses: What = FText::Format(LOCTEXT("Pulses", "+{0} {0}|plural(one=Welle,other=Wellen)"), FMath::RoundToInt(V)); break;
	case EMMOTalentEffect::Knockback: What = FText::Format(LOCTEXT("Knockback", "Stößt {0} m weiter zurück"), FText::AsNumber(V / 100.f)); break;
	case EMMOTalentEffect::LifeSteal: What = FText::Format(LOCTEXT("LifeSteal", "{0} % des Schadens heilen dich"), Percent); break;
	case EMMOTalentEffect::Execute: What = FText::Format(LOCTEXT("Execute", "+{0} % Schaden gegen Ziele unter 35 % Leben"), Percent); break;
	case EMMOTalentEffect::Behind: What = FText::Format(LOCTEXT("Behind", "+{0} % Schaden von hinten"), Percent); break;
	case EMMOTalentEffect::AddStatus:
	case EMMOTalentEffect::AddSelfStatus:
	{
		FMMOStatusApply Status = T->Status;
		Status.Magnitude = V;
		What = MMODescribeStatus(Status);
		if (T->Effect == EMMOTalentEffect::AddSelfStatus) { What = FText::Format(LOCTEXT("OnSelf", "Auf dich: {0}"), What); }
		break;
	}
	}
	return FText::Format(LOCTEXT("TalentLine", "{0}: {1}"), Whom, What);
}

FText MMOFormatSeconds(float Seconds)
{
	const int32 S = FMath::CeilToInt(Seconds);
	if (S >= 5400) { return FText::Format(LOCTEXT("Hours", "{0} h"), FMath::RoundToInt(S / 3600.f)); }
	if (S >= 100) { return FText::Format(LOCTEXT("Minutes", "{0} min"), FMath::RoundToInt(S / 60.f)); }
	return FText::Format(LOCTEXT("SecondsRound", "{0} s"), S);
}

FText MMODescribeStatus(const FMMOStatusApply& S)
{
	const FText Name = MMOGetStatusInfo(S.Type).Name;
	FNumberFormattingOptions OneDigit;
	OneDigit.MaximumFractionalDigits = 1;
	const FText Seconds = S.Seconds >= 100.f ? MMOFormatSeconds(S.Seconds) : FText::Format(LOCTEXT("SecondsExact", "{0} s"), FText::AsNumber(S.Seconds, &OneDigit));
	switch (S.Type)
	{
	case EMMOStatus::Bleed: case EMMOStatus::Burn: case EMMOStatus::Poison:
		return FText::Format(LOCTEXT("Dot", "{0}: {1} Schaden/s, {2}"), Name, FText::AsNumber(FMath::RoundToInt(S.Magnitude)), Seconds);
	case EMMOStatus::Insight:
		return FText::Format(LOCTEXT("ManaOverTime", "{0}: {1} Mana/s, {2}"), Name, FText::AsNumber(FMath::RoundToInt(S.Magnitude)), Seconds);
	case EMMOStatus::Regen:
		return FText::Format(LOCTEXT("Hot", "{0}: {1} Leben/s, {2}"), Name, FText::AsNumber(FMath::RoundToInt(S.Magnitude)), Seconds);
	case EMMOStatus::Shield:
		return FText::Format(LOCTEXT("Absorb", "{0}: fängt {1} Schaden ab, {2}"), Name, FText::AsNumber(FMath::RoundToInt(S.Magnitude)), Seconds);
	case EMMOStatus::Slow: case EMMOStatus::Might: case EMMOStatus::Swift: case EMMOStatus::Weak: case EMMOStatus::Thorns:
	case EMMOStatus::Guard: case EMMOStatus::Vigor: case EMMOStatus::Haste: case EMMOStatus::Feeble: case EMMOStatus::Wound:
		return FText::Format(LOCTEXT("Part", "{0}: {1} %, {2}"), Name, FText::AsNumber(FMath::RoundToInt(S.Magnitude * 100.f)), Seconds);
	default:
		return FText::Format(LOCTEXT("Plain", "{0}: {1}"), Name, Seconds);
	}
}

#undef LOCTEXT_NAMESPACE
