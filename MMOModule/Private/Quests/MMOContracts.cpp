// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Quests/MMOContracts.h"
#include "Characters/Unit/UnitBase.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Spawning/MMOMobSpawner.h"

#define LOCTEXT_NAMESPACE "MMOContracts"

static const TCHAR* ContractPrefix = TEXT("Contract_");

UMMOContractSubsystem* UMMOContractSubsystem::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UMMOContractSubsystem>() : nullptr;
}

FName UMMOContractSubsystem::IdOf(const AMMOMobSpawner& Spawner)
{
	if (Spawner.AreaId.IsNone() || !Spawner.MobClass) { return NAME_None; }
	FString Kind = Spawner.MobClass->GetName();
	Kind.RemoveFromEnd(TEXT("_C"));
	int32 At;
	if (Kind.FindLastChar(TEXT('_'), At)) { Kind.RightChopInline(At + 1); }
	return FName(ContractPrefix + Spawner.AreaId.ToString() + TEXT("_") + Kind);
}

bool UMMOContractSubsystem::IsContract(FName Id) { return Id.ToString().StartsWith(ContractPrefix); }

const TArray<FMMOContract>& UMMOContractSubsystem::GetAll()
{
	// Again now and then: sublevels may stream in and designers move things.
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now - BuiltAt < 10.0) { return All; }
	BuiltAt = Now;
	All.Reset();
	for (TActorIterator<AMMOMobSpawner> It(GetWorld()); It; ++It)
	{
		const FName Id = IdOf(**It);
		if (Id.IsNone()) { continue; }
		FMMOContract* One = All.FindByPredicate([Id](const FMMOContract& C) { return C.Id == Id; });
		if (!One)
		{
			One = &All.AddDefaulted_GetRef();
			One->Id = Id;
			One->Area = It->AreaName.IsEmpty() ? FText::FromName(It->AreaId) : It->AreaName;
			FString Kind = Id.ToString();
			int32 At;
			if (Kind.FindLastChar(TEXT('_'), At)) { Kind.RightChopInline(At + 1); }
			One->Mob = It->MobName.IsEmpty() ? FText::FromString(Kind) : It->MobName;
			One->MinLevel = One->MaxLevel = It->MobLevel;
		}
		One->MinLevel = FMath::Min(One->MinLevel, It->MobLevel);
		One->MaxLevel = FMath::Max(One->MaxLevel, It->MobLevel);
		One->Population += It->MaxAlive;
		One->bElite |= It->bElite;
	}
	All.Sort([](const FMMOContract& A, const FMMOContract& B) { return A.GetLevel() != B.GetLevel() ? A.GetLevel() < B.GetLevel() : A.Id.LexicalLess(B.Id); });
	return All;
}

const FMMOContract* UMMOContractSubsystem::Find(FName Id)
{
	return GetAll().FindByPredicate([Id](const FMMOContract& C) { return C.Id == Id; });
}

bool UMMOContractSubsystem::MakeQuest(FName Id, FMMOQuestDef& Out)
{
	const FMMOContract* One = IsContract(Id) ? Find(Id) : nullptr;
	if (!One) { return false; }
	const int32 Level = One->GetLevel();
	const float More = 1.f + 0.15f * (Level - 1);
	const bool bRare = One->bElite;
	const int32 Count = bRare ? FMath::Clamp(One->Population, 1, 2) : FMath::Clamp(One->Population / 2, 5, 10);
	Out = FMMOQuestDef();
	Out.QuestId = Id;
	Out.Level = Level;
	Out.bRepeatable = true;
	Out.Objective.Type = EMMOObjectiveType::Kill;
	Out.Objective.Count = Count;
	Out.Objective.EnemyLabel = One->Mob;
	Out.Objective.KillTag = Id;
	Out.RewardGold = FMath::RoundToInt((bRare ? 90.f : 12.f) * Count * More);
	Out.RewardXP = FMath::RoundToInt((bRare ? 120.f : 18.f) * Count * More);
	Out.Theme = One->Area;
	Out.Title = FText::Format(LOCTEXT("Title", "{0}: {1}"), One->Area, One->Mob);
	Out.Description = FText::Format(LOCTEXT("What", "Im Gebiet {0} sind {1} der Stufen {2} bis {3} unterwegs. Erlege {4} davon und melde dich am Brett."), One->Area, One->Mob, One->MinLevel, One->MaxLevel, Count);
	return true;
}

AMMOMobSpawner* UMMOContractSubsystem::FindNearest(FName Id, const FVector& Location) const
{
	AMMOMobSpawner* Best = nullptr;
	double Nearest = TNumericLimits<double>::Max();
	for (TActorIterator<AMMOMobSpawner> It(GetWorld()); It; ++It)
	{
		const double D = FVector::DistSquared2D(It->GetActorLocation(), Location);
		if (D < Nearest && IdOf(**It) == Id) { Nearest = D; Best = *It; }
	}
	return Best;
}

EMMOQuestRank UMMOContractSubsystem::RankOf(int32 Level)
{
	static const int32 Up[] = { 5, 7, 9, 11, 13, 15 }; // the first level of E, D, C, B, A, S
	int32 Rank = 0;
	for (const int32 From : Up) { Rank += Level >= From ? 1 : 0; }
	return EMMOQuestRank(Rank);
}

FString UMMOContractSubsystem::RankName(EMMOQuestRank Rank)
{
	static const TCHAR* Names[] = { TEXT("F"), TEXT("E"), TEXT("D"), TEXT("C"), TEXT("B"), TEXT("A"), TEXT("S") };
	return Names[FMath::Min(int32(Rank), 6)];
}

FLinearColor UMMOContractSubsystem::RankColor(EMMOQuestRank Rank)
{
	static const FLinearColor Colors[] = { { 0.55f, 0.55f, 0.55f }, { 0.75f, 0.85f, 0.75f }, { 0.25f, 0.8f, 0.3f }, { 0.25f, 0.55f, 1.f }, { 0.65f, 0.35f, 1.f }, { 1.f, 0.5f, 0.1f }, { 1.f, 0.15f, 0.12f } };
	return Colors[FMath::Min(int32(Rank), 6)];
}

#undef LOCTEXT_NAMESPACE
