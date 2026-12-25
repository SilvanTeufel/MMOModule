// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Mass/MMOServerSightProcessor.h"
#include "Mass/MassFragmentTraitsOverrides.h"
#include "GameModes/MMOZoneGameMode.h"
#include "MMOLog.h"

#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "Mass/UnitMassTag.h"
#include "Mass/UnitAIFragments.h"
#include "Mass/UnitSightProcessor.h"
#include "UObject/UObjectIterator.h"

UMMOServerSightProcessor::UMMOServerSightProcessor()
	: UnitQuery(*this)
	, AreaQuery(*this)
{
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	bAutoRegisterWithProcessingPhases = true;
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Server);
	bRequiresGameThreadExecution = true;
}

void UMMOServerSightProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	for (FMassEntityQuery* Query : { &UnitQuery, &AreaQuery })
	{
		Query->AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
		Query->AddRequirement<FMassCombatStatsFragment>(EMassFragmentAccess::ReadOnly);
		Query->AddRequirement<FMassSightFragment>(EMassFragmentAccess::ReadWrite);
		Query->AddRequirement<FMassAllianceFragment>(EMassFragmentAccess::ReadOnly);
		Query->AddRequirement<FMassAIStateFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	}
	UnitQuery.AddRequirement<FMassAgentCharacteristicsFragment>(EMassFragmentAccess::ReadWrite);
	UnitQuery.AddTagRequirement<FMassStateFrozenTag>(EMassFragmentPresence::None);
	UnitQuery.AddTagRequirement<FMassIsEffectAreaTag>(EMassFragmentPresence::None);
	AreaQuery.AddRequirement<FMassAgentCharacteristicsFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
	AreaQuery.AddTagRequirement<FMassIsEffectAreaTag>(EMassFragmentPresence::All);
}

bool UMMOServerSightProcessor::TakeOver(UWorld& World)
{
	if (World.GetNetMode() != NM_DedicatedServer || !World.GetAuthGameMode<AMMOZoneGameMode>())
	{
		return false;
	}
	for (TObjectIterator<UUnitSightProcessor> It; It; ++It)
	{
		if (It->GetWorld() == &World && It->IsActive()) { It->MakeInactive(); }
	}
	UE_LOG(LogMMO, Log, TEXT("Dedicated zone: MMO sight processor replaces the host's."));
	return true;
}

void UMMOServerSightProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = EntityManager.GetWorld();
	if (!World) { return; }
	if (!bDecided)
	{
		bDecided = true;
		if (!TakeOver(*World))
		{
			MakeInactive();
			return;
		}
	}

	const double Now = World->GetTimeSeconds();
	if (Now < NextRunTime) { return; }
	NextRunTime = Now + 0.2; // the host's interval

	struct FEntry
	{
		FVector2f Location;
		float Sight;
		float Capsule;
		int32 Team;
		int64 Allies;
		FMassSightFragment* Fragment;
		FMassAgentCharacteristicsFragment* Character;
		bool bAlive;
		bool bDetectsInvisible;
		bool bCanBeInvisible;
	};
	TArray<FEntry> Entries;
	Entries.Reserve(1024);
	float MaxSight = 0.f;
	float MaxCapsule = 0.f;

	auto Gather = [&](FMassExecutionContext& Chunk)
	{
		const TConstArrayView<FTransformFragment> Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const TConstArrayView<FMassCombatStatsFragment> Stats = Chunk.GetFragmentView<FMassCombatStatsFragment>();
		const TConstArrayView<FMassAllianceFragment> Alliances = Chunk.GetFragmentView<FMassAllianceFragment>();
		const TConstArrayView<FMassAIStateFragment> States = Chunk.GetFragmentView<FMassAIStateFragment>();
		const TArrayView<FMassSightFragment> Sights = Chunk.GetMutableFragmentView<FMassSightFragment>();
		const TArrayView<FMassAgentCharacteristicsFragment> Characters = Chunk.GetMutableFragmentView<FMassAgentCharacteristicsFragment>();

		for (int32 i = 0; i < Chunk.GetNumEntities(); ++i)
		{
			const bool bAlive = Stats[i].Health > 0.f;
			bool bSkip = !bAlive && States.IsEmpty();
			bool bForget = bSkip;
			if (!States.IsEmpty())
			{
				// Same rules as the host: not ready yet, or dead for more than four seconds.
				const float Age = Now - States[i].BirthTime;
				bForget = Now - States[i].DeathTime > 4.f || !States[i].IsInitialized;
				bSkip = bForget || (bAlive && Age >= 0.f && Age < 0.1f);
			}
			if (bSkip)
			{
				if (bForget)
				{
					Sights[i].ConsistentTeamOverlapsPerTeam.Reset();
					Sights[i].ConsistentDetectorOverlapsPerTeam.Reset();
				}
				continue;
			}

			FMassAgentCharacteristicsFragment* Character = Characters.IsEmpty() ? nullptr : &Characters[i];
			FEntry& Entry = Entries.AddDefaulted_GetRef();
			Entry.Location = FVector2f(FVector2D(Transforms[i].GetTransform().GetLocation()));
			Entry.Sight = Stats[i].SightRadius;
			Entry.Capsule = Character ? Character->CapsuleRadius : 0.f;
			Entry.Team = Stats[i].TeamId;
			Entry.Allies = Alliances[i].AlliedTeamsMask;
			Entry.Fragment = &Sights[i];
			Entry.Character = Character;
			Entry.bAlive = bAlive;
			Entry.bDetectsInvisible = Character && Character->bCanDetectInvisible;
			Entry.bCanBeInvisible = Character && Character->bCanBeInvisible;
			if (bAlive) { MaxSight = FMath::Max(MaxSight, Entry.Sight); }
			MaxCapsule = FMath::Max(MaxCapsule, Entry.Capsule);
		}
	};
	UnitQuery.ForEachEntityChunk(Context, Gather);
	AreaQuery.ForEachEntityChunk(Context, Gather);

	// A cell is as wide as the longest possible sight, so the nine cells around a target hold every detector.
	const float CellSize = FMath::Max(500.f, MaxSight + 2.f * MaxCapsule);
	auto CellOf = [CellSize](const FVector2f& P) { return FIntPoint(FMath::FloorToInt32(P.X / CellSize), FMath::FloorToInt32(P.Y / CellSize)); };

	TMap<FIntPoint, TArray<int32>> Detectors;
	for (int32 i = 0; i < Entries.Num(); ++i)
	{
		if (Entries[i].bAlive) { Detectors.FindOrAdd(CellOf(Entries[i].Location)).Add(i); }
	}

	struct FTeamCount { int32 Team; int32 Seen; int32 Detected; };
	TArray<FTeamCount, TInlineAllocator<16>> Counts;
	for (int32 t = 0; t < Entries.Num(); ++t)
	{
		const FEntry& Target = Entries[t];
		Counts.Reset();
		const FIntPoint Center = CellOf(Target.Location);
		for (int32 dx = -1; dx <= 1; ++dx)
		{
			for (int32 dy = -1; dy <= 1; ++dy)
			{
				const TArray<int32>* Cell = Detectors.Find(Center + FIntPoint(dx, dy));
				if (!Cell) { continue; }
				for (const int32 d : *Cell)
				{
					const FEntry& Detector = Entries[d];
					if (Detector.Team == Target.Team) { continue; }
					if (FVector2f::DistSquared(Detector.Location, Target.Location) > FMath::Square(Detector.Sight + Detector.Capsule + Target.Capsule)) { continue; }
					if (Target.Team >= 0 && Target.Team < 64 && (Detector.Allies & (1LL << Target.Team))) { continue; }

					FTeamCount* Count = Counts.FindByPredicate([&](const FTeamCount& C) { return C.Team == Detector.Team; });
					if (!Count) { Count = &Counts.Add_GetRef({ Detector.Team, 0, 0 }); }
					++Count->Seen;
					if (Detector.Character && (!Target.bCanBeInvisible || Detector.bDetectsInvisible)) { ++Count->Detected; }
				}
			}
		}

		TMap<int32, int32>& Seen = Target.Fragment->ConsistentTeamOverlapsPerTeam;
		TMap<int32, int32>& Detected = Target.Fragment->ConsistentDetectorOverlapsPerTeam;
		Seen.Reset();
		Detected.Reset();
		bool bDetected = false;
		for (const FTeamCount& Count : Counts)
		{
			Seen.Add(Count.Team, Count.Seen);
			if (Count.Detected > 0)
			{
				Detected.Add(Count.Team, Count.Detected);
				bDetected = true;
			}
		}
		if (Target.Character) { Target.Character->bIsInvisible = Target.bCanBeInvisible && !bDetected; }
	}
}
