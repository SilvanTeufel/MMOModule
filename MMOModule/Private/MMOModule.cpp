// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "MMOModule.h"
#include "MMOLog.h"
#include "Misc/CoreDelegates.h"
#include "Persistence/MMOSaveGamePersistence.h"
#include "Mass/MMOMovementFragments.h"
#include "Replication/MMOReplicationGraph.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Mass/MassActorBindingComponent.h"
#include "Mass/UnitMassTag.h"
#include "Engine/World.h"
#include "GameStates/MMOZoneGameState.h"
#include "TimerManager.h"

#define LOCTEXT_NAMESPACE "FMMOModule"

DEFINE_LOG_CATEGORY(LogMMO);
DEFINE_LOG_CATEGORY(LogMMOZone);
DEFINE_LOG_CATEGORY(LogMMOPrediction);

void FMMOModule::OnMassArchetypeBuilding(AActor* Owner, TArray<const UScriptStruct*>& FragmentsAndTags)
{
	if (!Cast<AMMOPlayerCharacter>(Owner))
	{
		return;
	}

	FragmentsAndTags.Add(FMMOPlayerControlledTag::StaticStruct());
	FragmentsAndTags.Add(FMMOPlayerInputFragment::StaticStruct());
	FragmentsAndTags.Add(FMMOLocomotionFragment::StaticStruct());
	FragmentsAndTags.Add(FMMOLocomotionParamsFragment::StaticStruct());

	// Take locomotion away from RTSUnitTemplate by dropping FUnitMassTag from the player's
	// archetype entirely.
	//
	// The first attempt used FMassStateStopMovementTag (which the RTS movers exclude). It does
	// not work: that tag is a TRANSIENT startup-freeze marker, added at spawn
	// (MassActorBindingComponent.cpp:1279) and removed once the unit is "ready"
	// (MassUnitBase.cpp:676). The release strips ours with it, and the entity — verified via
	// MMO.Loco.TagDebug on 2026-07-17 (stopMove=0 idle=1) — rejoins the RTS movement query and
	// its actor gets driven by UActorTransformSyncProcessor.
	//
	// FUnitMassTag is the durable lever. Every RTS locomotion/avoidance processor requires it
	// as All — UnitMovementProcessor, UnitApplyMassMovementProcessor, ActorTransformSyncProcessor,
	// UnitSoftAvoidanceProcessor, UnitSeparationProcessor, MassUnitHoverProcessor. Removing it
	// opts the player out of the entire RTS unit-locomotion system in one deterministic step,
	// with no per-frame tag race. The player keeps FMassCombatStatsFragment (TeamId),
	// FMassAITargetFragment, FMassSightFragment and FTransformFragment, so mob perception — which
	// does NOT gate on FUnitMassTag — still sees it. This is correct, not a hack: a player is not
	// an RTS unit for locomotion purposes.
	//
	// The array already contains FUnitMassTag when this delegate fires (it is broadcast after the
	// hardcoded list is built, before CreateArchetype), so we can remove it here.
	FragmentsAndTags.Remove(FUnitMassTag::StaticStruct());

	UE_LOG(LogMMO, Log, TEXT("Extended Mass archetype for %s: added MMO locomotion, removed FUnitMassTag."), *Owner->GetName());
}

namespace
{
	/**
	 * The timers live in the game instance and outlast a level. AUnitBase::ScheduleDelayedNavigationUpdate of the
	 * RTSUnitTemplate asks for the next tick with nothing but a raw pointer to the unit: if the level changes in
	 * between, that call goes to a unit that no longer exists. While everything is still there, whatever is due is done.
	 */
	void FinishTimersOfLevel(UWorld* World)
	{
		if (World && World->IsGameWorld() && World->GetGameState<AMMOZoneGameState>()) { World->GetTimerManager().Tick(0.001f); }
	}
}

void FMMOModule::StartupModule()
{
	TearDownHandle = FWorldDelegates::OnWorldBeginTearDown.AddStatic(&FinishTimersOfLevel);
	ArchetypeBuildingHandle =
		UMassActorBindingComponent::OnMassArchetypeBuilding.AddStatic(&FMMOModule::OnMassArchetypeBuilding);

	UMMOReplicationGraph::RegisterFactory();
	UMMOSaveGamePersistence::ConvertOldFiles();
	FCoreDelegates::OnEnginePreExit.AddStatic(&UMMOSaveGamePersistence::Flush); // the last saves are written on another thread

	UE_LOG(LogMMO, Log, TEXT("MMOModule started."));
}

void FMMOModule::ShutdownModule()
{
	UMMOReplicationGraph::UnregisterFactory();
	FWorldDelegates::OnWorldBeginTearDown.Remove(TearDownHandle);
	if (ArchetypeBuildingHandle.IsValid())
	{
		UMassActorBindingComponent::OnMassArchetypeBuilding.Remove(ArchetypeBuildingHandle);
		ArchetypeBuildingHandle.Reset();
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FMMOModule, MMOModule)
