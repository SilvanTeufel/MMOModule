// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Replication/MMOReplicationGraph.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Engine/ChildConnection.h"
#include "Engine/NetDriver.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameModes/MMOZoneGameMode.h"
#include "HAL/IConsoleManager.h"
#include "MassEntityManager.h"
#include "MassReplicationFragments.h"
#include "MassReplicationProcessor.h"
#include "Party/MMOPartyComponent.h"
#include "Mass/Replication/UnitRegistryReplicator.h"
#include "Replication/MMOUnitStream.h"
#include "Settings/MMOModuleSettings.h"
#include "UObject/UObjectIterator.h"
#include "MMOLog.h"

namespace
{
	int32 GMMONetGraph = 1;
	FAutoConsoleVariableRef CVarMMONetGraph(TEXT("MMO.Net.Graph"), GMMONetGraph,
		TEXT("1 = zone maps use UMMOReplicationGraph (distance-based relevancy). Read when the server starts listening."));

	bool GFactoryBound = false;

	UReplicationDriver* CreateDriver(UNetDriver* Driver, const FURL&, UWorld* World)
	{
		if (GMMONetGraph != 0 && Driver && Driver->NetDriverName == NAME_GameNetDriver && World
			&& World->GetAuthGameMode<AMMOZoneGameMode>())
		{
			UE_LOG(LogMMO, Log, TEXT("Zone replication graph active for %s."), *World->GetMapName());
			return NewObject<UMMOReplicationGraph>(GetTransientPackage());
		}
		// Not a zone: do what the engine does without a factory.
		UClass* Configured = Driver ? ToRawPtr(Driver->ReplicationDriverClass) : nullptr;
		return Configured ? NewObject<UReplicationDriver>(GetTransientPackage(), Configured) : nullptr;
	}

	/** Never routed: the unit bubble is only the source of the streams, and the debug actors would go to everyone. */
	bool IsIgnored(const AActor* Actor)
	{
		return Actor->IsA<AUnitClientBubbleInfo>() || Actor->IsA<AReplicationGraphDebugActor>();
	}

	bool IsSpatial(const AActor* Actor)
	{
		return !Actor->bAlwaysRelevant && !Actor->bOnlyRelevantToOwner && Actor->GetRootComponent();
	}

	/** Host multicasts that are pure looks. Pointless for someone who cannot make them out. */
	bool IsCosmeticMulticast(const UFunction* Function)
	{
		static const TSet<FName> Names = {
			TEXT("FireEffects"), TEXT("MultiCastMeeleImpactEvent"), TEXT("FireEffectsAtLocation"), TEXT("MultiCastStartAttackEvent"), TEXT("MultiCastEndAttackEvent"),
			TEXT("Multicast_Ability"), TEXT("Multicast_Conjure"), TEXT("Multicast_Shot"), TEXT("SpawnDamageIndicator"), TEXT("MulticastShowRangeRing"), TEXT("MulticastGroundShockwave") };
		return Names.Contains(Function->GetFName());
	}
}

// ---- UMMONearbyUnitsNode ----------------------------------------------------------------------

void UMMONearbyUnitsNode::ResetBuckets(int32 Count)
{
	Buckets.SetNum(FMath::Max(1, Count));
	for (FActorRepListRefView& Bucket : Buckets) { Bucket.Reset(); }
	Fresh.Reset();
	FreshFrame = 0;
}

void UMMONearbyUnitsNode::AddActor(AActor* Actor, int32 Offset)
{
	// Keyed by the actor, so it stays in its bucket when the selection is rebuilt.
	Buckets[(Actor->GetUniqueID() + Offset) % Buckets.Num()].Add(Actor);
}

bool UMMONearbyUnitsNode::NotifyRemoveNetworkActor(const FNewReplicatedActorInfo& ActorInfo, bool)
{
	Fresh.RemoveFast(ActorInfo.Actor);
	bool bRemoved = false;
	for (FActorRepListRefView& Bucket : Buckets) { bRemoved |= Bucket.RemoveFast(ActorInfo.Actor); }
	return bRemoved;
}

void UMMONearbyUnitsNode::GatherActorListsForConnection(const FConnectionGatherActorListParameters& Params)
{
	if (Buckets.Num() > 0)
	{
		const FActorRepListRefView& Bucket = Buckets[Turn++ % Buckets.Num()];
		if (Bucket.Num() > 0) { Params.OutGatheredReplicationLists.AddReplicationActorList(Bucket); }
	}
	if (Fresh.Num() > 0 && Params.ReplicationFrameNum != FreshFrame)
	{
		if (FreshFrame != 0) { Fresh.Reset(); FreshFrame = 0; }
		else { Params.OutGatheredReplicationLists.AddReplicationActorList(Fresh); FreshFrame = Params.ReplicationFrameNum; }
	}
}

// ---- UMMOReplicationGraph ---------------------------------------------------------------------

void UMMOReplicationGraph::RegisterFactory()
{
	FCreateReplicationDriver& Factory = UReplicationDriver::CreateReplicationDriverDelegate();
	if (Factory.IsBound())
	{
		UE_LOG(LogMMO, Warning, TEXT("The project already creates its own replication driver; zones run without UMMOReplicationGraph."));
		return;
	}
	Factory.BindStatic(&CreateDriver);
	GFactoryBound = true;
}

void UMMOReplicationGraph::UnregisterFactory()
{
	if (GFactoryBound)
	{
		UReplicationDriver::CreateReplicationDriverDelegate().Unbind();
		GFactoryBound = false;
	}
}

void UMMOReplicationGraph::InitGlobalActorClassSettings()
{
	Super::InitGlobalActorClassSettings();

	// A multicast reaches those who already have the unit. It must not introduce it to all the others.
	RPC_Multicast_OpenChannelForClass.Set(AUnitBase::StaticClass(), false);

	for (TObjectIterator<UClass> It; It; ++It)
	{
		UClass* Class = *It;
		const AActor* CDO = Cast<AActor>(Class->GetDefaultObject(false));
		if (!CDO || !CDO->GetIsReplicated() || Class->GetName().StartsWith(TEXT("SKEL_")) || Class->GetName().StartsWith(TEXT("REINST_")))
		{
			continue;
		}
		FClassReplicationInfo Info;
		// Vendors, pickups, the game state and so on: a tenth of a second is soon enough for all of them.
		const bool bDebugger = Class->GetName().StartsWith(TEXT("GameplayDebugger"));
		Info.ReplicationPeriodFrame = GetReplicationPeriodFrameForFrequency(FMath::Clamp(CDO->GetNetUpdateFrequency(), 0.1f, bDebugger ? 1.f : 10.f));
		Info.ActorChannelFrameTimeout = 30; // about a second of grace at the edge of the relevancy circle
		if (Class->IsChildOf<AUnitBase>())
		{
			// UMMONearbyUnitsNode decides who is relevant and how often. The actor channel only carries health,
			// equipment and the like: movement of everything but the own pawn arrives through the unit stream.
			Info.ReplicationPeriodFrame = 1;
			// Longer than the longest round of either node (a quarter of 0.5 Hz under load). A shorter one closes the
			// channel before its next turn, and every reopening sends the unit's complete state again.
			Info.ActorChannelFrameTimeout = 300;
		}
		else if (Class->IsChildOf<APlayerState>())
		{
			Info.ReplicationPeriodFrame = GetReplicationPeriodFrameForFrequency(0.5f); // names and levels
			Info.ActorChannelFrameTimeout = 300;
		}
		else if (!CDO->bAlwaysRelevant && !CDO->bOnlyRelevantToOwner)
		{
			Info.SetCullDistanceSquared(CDO->GetNetCullDistanceSquared());
		}
		else
		{
			Info.DistancePriorityScale = 0.f;
		}
		GlobalActorReplicationInfoMap.SetClassInfo(Class, Info);
	}
}

void UMMOReplicationGraph::InitGlobalGraphNodes()
{
	GridNode = CreateNewNode<UReplicationGraphNode_GridSpatialization2D>();
	GridNode->CellSize = FMath::Max(1000.f, UMMOModuleSettings::Get()->RelevancyRadius * 0.5f);
	GridNode->SpatialBias = FVector2D(-HALF_WORLD_MAX1 * 0.01, -HALF_WORLD_MAX1 * 0.01);
	AddGlobalGraphNode(GridNode);

	GlobalNode = CreateNewNode<UReplicationGraphNode_ActorList>();
	AddGlobalGraphNode(GlobalNode);
}

void UMMOReplicationGraph::InitConnectionGraphNodes(UNetReplicationGraphConnection* ConnectionManager)
{
	Super::InitConnectionGraphNodes(ConnectionManager);
	DisablePerClientHostBubbles();

	FMMOGraphConnection& Conn = GraphConnections.AddDefaulted_GetRef();
	Conn.NetConnection = ConnectionManager->NetConnection;
	Conn.Manager = ConnectionManager;
	Conn.OwnerNode = CreateNewNode<UReplicationGraphNode_AlwaysRelevant_ForConnection>();
	AddConnectionGraphNode(Conn.OwnerNode, ConnectionManager);
	Conn.UnitsNode = CreateNewNode<UMMONearbyUnitsNode>();
	AddConnectionGraphNode(Conn.UnitsNode, ConnectionManager);
	Conn.FarNode = CreateNewNode<UMMONearbyUnitsNode>();
	AddConnectionGraphNode(Conn.FarNode, ConnectionManager);
}

void UMMOReplicationGraph::RemoveClientConnection(UNetConnection* NetConnection)
{
	const int32 Index = GraphConnections.IndexOfByPredicate([NetConnection](const FMMOGraphConnection& C) { return C.NetConnection == NetConnection; });
	if (Index != INDEX_NONE)
	{
		AMMOUnitStream* Stream = GraphConnections[Index].Stream;
		GraphConnections.RemoveAtSwap(Index);
		if (IsValid(Stream)) { Stream->Destroy(); }
	}
	Super::RemoveClientConnection(NetConnection);
}

FMMOGraphConnection* UMMOReplicationGraph::FindConnection(const UNetConnection* NetConnection)
{
	if (const UChildConnection* Child = Cast<UChildConnection>(NetConnection))
	{
		NetConnection = Child->Parent;
	}
	return NetConnection
		? GraphConnections.FindByPredicate([NetConnection](const FMMOGraphConnection& C) { return C.NetConnection == NetConnection; })
		: nullptr;
}

void UMMOReplicationGraph::RouteAddNetworkActorToNodes(const FNewReplicatedActorInfo& ActorInfo, FGlobalActorReplicationInfo& GlobalInfo)
{
	AActor* Actor = ActorInfo.Actor;
	if (IsIgnored(Actor) || Actor->IsA<APlayerState>())
	{
		return; // player states travel with their pawn, see SelectUnits
	}
	if (Actor->IsA<AUnitRegistryReplicator>())
	{
		Registry = Actor; // see SelectUnits
	}
	else if (AUnitBase* Unit = Cast<AUnitBase>(Actor))
	{
		FUnitEntry& Entry = Units.AddDefaulted_GetRef();
		Entry.Key = Unit;
		Entry.Unit = Unit;
	}
	else if (IsSpatial(Actor))
	{
		GridNode->AddActor_Dynamic(ActorInfo, GlobalInfo);
	}
	else if (Actor->bOnlyRelevantToOwner)
	{
		// Controllers are added by the per-connection node itself; the rest once their owner is connected.
		if (!Actor->IsA<APlayerController>()) { PendingOwnerActors.Add(Actor); }
	}
	else
	{
		GlobalNode->NotifyAddNetworkActor(ActorInfo);
	}
}

void UMMOReplicationGraph::RouteRemoveNetworkActorToNodes(const FNewReplicatedActorInfo& ActorInfo)
{
	AActor* Actor = ActorInfo.Actor;
	if (IsIgnored(Actor))
	{
		return;
	}
	if (Actor->IsA<AUnitBase>() || Actor->IsA<APlayerState>())
	{
		Units.RemoveAllSwap([Actor](const FUnitEntry& E) { return E.Unit == Actor; }, EAllowShrinking::No);
		for (FMMOGraphConnection& Conn : GraphConnections) 
		{
			Conn.UnitsNode->NotifyRemoveNetworkActor(ActorInfo, false);
			Conn.FarNode->NotifyRemoveNetworkActor(ActorInfo, false);
		}
	}
	else if (IsSpatial(Actor))
	{
		GridNode->RemoveActor_Dynamic(ActorInfo);
	}
	else if (Actor->bOnlyRelevantToOwner)
	{
		if (!Actor->IsA<APlayerController>() && PendingOwnerActors.RemoveSwap(Actor) == 0)
		{
			// The owner may be gone already, so do not rely on it to find the list.
			for (FMMOGraphConnection& Conn : GraphConnections) { Conn.OwnerNode->NotifyRemoveNetworkActor(ActorInfo, false); }
		}
	}
	else
	{
		GlobalNode->NotifyRemoveNetworkActor(ActorInfo);
		SetActorDestructionInfoToIgnoreDistanceCulling(Actor);
	}
}

void UMMOReplicationGraph::DisablePerClientHostBubbles()
{
	for (TObjectIterator<UMassReplicationProcessor> It; It; ++It)
	{
		if (It->GetWorld() == GetWorld() && It->IsActive()) { It->MakeInactive(); }
	}
}

AUnitClientBubbleInfo* UMMOReplicationGraph::GetHostBubble()
{
	if (!HostBubble.IsValid())
	{
		if (TActorIterator<AUnitClientBubbleInfo> It(GetWorld()); It) { HostBubble = *It; }
	}
	return HostBubble.Get();
}

int32 UMMOReplicationGraph::ServerReplicateActors(float DeltaSeconds)
{
	++Frame;
	for (int32 i = PendingOwnerActors.Num() - 1; i >= 0; --i)
	{
		AActor* Actor = PendingOwnerActors[i];
		FMMOGraphConnection* Conn = IsValid(Actor) ? FindConnection(Actor->GetNetConnection()) : nullptr;
		if (Conn) { Conn->OwnerNode->NotifyAddNetworkActor(FNewReplicatedActorInfo(Actor)); }
		if (Conn || !IsValid(Actor)) { PendingOwnerActors.RemoveAtSwap(i, EAllowShrinking::No); }
	}

	RefreshUnitTable();
	const AUnitClientBubbleInfo* Source = GetHostBubble();
	for (int32 i = 0; i < GraphConnections.Num(); ++i)
	{
		UpdateConnection(GraphConnections[i], i, Source);
	}

	// The unit stream runs at 10 Hz and movement acknowledgements are RPCs, so a client gains nothing from being
	// served in each of 30 frames a second. A slow server skips less, else its clients would wait even longer.
	SmoothedDelta = SmoothedDelta > 0.f ? FMath::Lerp(SmoothedDelta, DeltaSeconds, 0.05f) : DeltaSeconds;
	const float WantedHz = FMath::Max(1.f, UMMOModuleSettings::Get()->ConnectionHz);
	ServeEvery = FMath::Clamp(FMath::RoundToInt(1.f / (FMath::Max(SmoothedDelta, 1e-3f) * WantedHz)), 1, 6);
	ServeEvery = FMath::Clamp(ServeEvery, 1, FMath::Max(1, Connections.Num())); // no turn without a client, the base class would divide by zero
	if (ServeEvery == 1)
	{
		return Super::ServerReplicateActors(DeltaSeconds);
	}
	TArray<TObjectPtr<UNetReplicationGraphConnection>> Turns;
	for (int32 i = Frame % ServeEvery; i < Connections.Num(); i += ServeEvery) { Turns.Add(Connections[i]); }
	TArray<TObjectPtr<UNetReplicationGraphConnection>> All = MoveTemp(Connections);
	Connections = Turns;
	const int32 Result = Super::ServerReplicateActors(DeltaSeconds);
	for (const TObjectPtr<UNetReplicationGraphConnection>& Manager : Turns)
	{
		if (!Connections.Contains(Manager)) { All.Remove(Manager); } // dropped while being served
	}
	Connections = MoveTemp(All);
	return Result;
}

int32 UMMOReplicationGraph::GetTurns(float Hz) const
{
	return FMath::Max(1, GetReplicationPeriodFrameForFrequency(Hz) / ServeEvery);
}

void UMMOReplicationGraph::RefreshUnitTable()
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (FUnitEntry& Entry : Units)
	{
		Entry.Location = Entry.Unit->GetActorLocation();
		if (Entry.NetID == 0)
		{
			FMassEntityManager* EM = nullptr;
			FMassEntityHandle Entity;
			if (Entry.Unit->GetMassEntityData(EM, Entity) && EM && EM->IsEntityValid(Entity))
			{
				const FMassNetworkIDFragment* Id = EM->GetFragmentDataPtr<FMassNetworkIDFragment>(Entity);
				Entry.NetID = Id ? Id->NetID.GetValue() : 0;
				Entry.Born = Now;
			}
		}
	}
}

void UMMOReplicationGraph::SelectUnits(FMMOGraphConnection& Conn)
{
	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();
	AMMOPlayerCharacter* Pawn = Conn.Pawn.Get();
	const FVector View = Pawn->GetActorLocation();
	const UMMOPartyComponent* Party = Pawn->GetParty();
	const FGuid PartyId = Party && Party->IsInParty() ? Party->GetPartyId() : FGuid();
	const double RadiusSq = FMath::Square(double(Settings->RelevancyRadius));

	struct FCandidate { int32 Index; double Rank; };
	TArray<FCandidate, TInlineAllocator<512>> Candidates;
	for (int32 i = 0; i < Units.Num(); ++i)
	{
		const FUnitEntry& Entry = Units[i];
		if (Entry.Unit == Pawn || Entry.NetID == 0)
		{
			continue; // the own pawn is in the owner node; units without a NetID are still spawning
		}
		// An instance is a layer: its members and everybody else never see each other, wherever they stand.
		const AMMOPlayerCharacter* OtherPlayer = Cast<AMMOPlayerCharacter>(Entry.Unit);
		const bool bOtherLayer = OtherPlayer && OtherPlayer->GetInstance() != Pawn->GetInstance();
		double Rank = bOtherLayer ? TNumericLimits<double>::Max() : FVector::DistSquared2D(Entry.Location, View);
		// Known units rank 15 % closer: no flicker at the edge or between equally distant ones.
		if (Conn.VisibleIds.Contains(Entry.NetID)) { Rank /= FMath::Square(1.15); }

		const AMMOPlayerCharacter* Other = PartyId.IsValid() ? OtherPlayer : nullptr;
		if (Entry.Unit == Pawn->GetCurrentTarget() || (Other && Other->GetParty() && Other->GetParty()->GetPartyId() == PartyId))
		{
			Rank = -1.0;
		}
		if (Rank <= RadiusSq) { Candidates.Add({ i, Rank }); }
	}
	if (Candidates.Num() > Settings->MaxRelevantUnits)
	{
		Candidates.Sort([](const FCandidate& A, const FCandidate& B) { return A.Rank < B.Rank; });
		Candidates.SetNum(Settings->MaxRelevantUnits, EAllowShrinking::No);
	}

	const double NearSq = FMath::Square(double(Settings->NearRadius));
	bool bMissing = false;
	const double Now = GetWorld()->GetTimeSeconds();
	const TSet<uint32> Known = MoveTemp(Conn.VisibleIds);
	Conn.Visible.Reset();
	Conn.VisibleIds.Reset();
	// The host builds an entity on a client only for units it finds in the bubble, and without an entity the own
	// pawn can neither predict nor send input. It leads the stream; its actor is in the owner node.
	if (const FUnitEntry* Own = Units.FindByPredicate([Pawn](const FUnitEntry& E) { return E.Unit == Pawn; }); Own && Own->NetID != 0)
	{
		Conn.Visible.Add({ Own->NetID, false });
		Conn.VisibleIds.Add(Own->NetID);
		bMissing |= Own->Born > Conn.RegistryTime - 1.5;
	}
	// A server that falls behind sends the slow state (equipment, buffs) less often, before movement and input suffer.
	const float Ease = FMath::Clamp(0.05f / FMath::Max(SmoothedDelta, 1e-3f), 0.25f, 1.f);
	Conn.FarNode->ResetBuckets(GetTurns(0.5f * Ease));
	const int32 Rounds = GetTurns(FMath::Max(0.1f, Settings->UnitActorHz) * Ease);
	Conn.UnitsNode->ResetBuckets(Rounds);
	// The own state as well, the pawn itself is not among the candidates. Without it a client never learns its own name.
	if (APlayerState* Mine = Pawn->GetPlayerState(); Mine && IsActorValidForReplicationGather(Mine))
	{
		for (int32 Round = 0; Round < Rounds; ++Round) { Conn.UnitsNode->AddActor(Mine, Round); }
		Conn.Manager->ActorInfoMap.FindOrAdd(Mine).ReplicationPeriodFrame = GetReplicationPeriodFrameForFrequency(2.f);
	}
	const AActor* Target = Pawn->GetCurrentTarget();
	for (const FCandidate& C : Candidates)
	{
		const FUnitEntry& Entry = Units[C.Index];
		const bool bNear = C.Rank <= NearSq;
		Conn.Visible.Add({ Entry.NetID, bNear });
		Conn.VisibleIds.Add(Entry.NetID);
		if (Entry.Unit == Target)
		{
			for (int32 Round = 0; Round < Rounds; ++Round) { Conn.UnitsNode->AddActor(Entry.Unit, Round); } // every time
		}
		else { (bNear ? Conn.UnitsNode : Conn.FarNode)->AddActor(Entry.Unit); }
		const bool bFresh = !Known.Contains(Entry.NetID);
		if (bFresh) { Conn.FarNode->AddFresh(Entry.Unit); }
		bMissing |= Entry.Born > Conn.RegistryTime - 1.5; // the host lists a unit a little after its birth
		APlayerState* State = Entry.Unit->GetPlayerState();
		if (State && IsActorValidForReplicationGather(State)) 
		{
			Conn.FarNode->AddActor(State);
			if (bFresh) { Conn.FarNode->AddFresh(State); }
		}
	}
	// The host's list of all units links actors to stream entries. The host forces an update to everybody with each
	// spawn and death; here a client gets it when it meets someone who is not on its copy yet, else every five seconds.
	// Measured with 250 players on Zone_Talstadt: a quarter less traffic than sending it for every new encounter.
	if (AActor* List = Registry.Get(); List && (bMissing || Now - Conn.RegistryTime > 5.0))
	{
		Conn.FarNode->AddFresh(List);
		Conn.RegistryTime = Now;
	}
}

void UMMOReplicationGraph::UpdateConnection(FMMOGraphConnection& Conn, int32 ConnIndex, const AUnitClientBubbleInfo* Source)
{
	APlayerController* PC = Conn.NetConnection ? Conn.NetConnection->PlayerController : nullptr;
	AMMOPlayerCharacter* Pawn = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
	if (!Pawn)
	{
		return;
	}
	const uint32 Slot = Frame + ConnIndex; // spreads the work of all connections over the frames
	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();

	const bool bNewPawn = Conn.Pawn != Pawn;
	Conn.Pawn = Pawn;
	if (bNewPawn || Slot % GetReplicationPeriodFrameForFrequency(3.f) == 0)
	{
		SelectUnits(Conn);
		// Movement has its own RPC, and hits and casts force an update.
		Conn.Manager->ActorInfoMap.FindOrAdd(Pawn).ReplicationPeriodFrame = GetReplicationPeriodFrameForFrequency(5.f);
		Conn.Manager->ActorInfoMap.FindOrAdd(PC).ReplicationPeriodFrame = GetReplicationPeriodFrameForFrequency(10.f);
	}

	if (!Conn.Stream)
	{
		FActorSpawnParameters Params;
		Params.Owner = PC;
		Conn.Stream = GetWorld()->SpawnActor<AMMOUnitStream>(Params);
	}
	if (Source && Conn.Stream && Slot % GetReplicationPeriodFrameForFrequency(FMath::Max(0.5f, Settings->UnitStreamHz)) == 0)
	{
		if (Conn.Stream->UpdateFrom(*Source, Conn.Visible, Conn.StreamUpdates++ % 3 == 0, 50))
		{
			ForceNetUpdate(Conn.Stream);
		}
	}
}

bool UMMOReplicationGraph::ProcessRemoteFunction(AActor* Actor, UFunction* Function, void* Parameters, FOutParmRec* OutParms, FFrame* Stack, UObject* SubObject)
{
	if (!Actor || !Function || !(Function->FunctionFlags & FUNC_NetMulticast) || !Actor->IsA<AUnitBase>() || !IsCosmeticMulticast(Function))
	{
		return Super::ProcessRemoteFunction(Actor, Function, Parameters, OutParms, Stack, SubObject);
	}

	const double NearSq = FMath::Square(double(UMMOModuleSettings::Get()->NearRadius));
	const FVector Location = Actor->GetActorLocation();
	TArray<TObjectPtr<UNetReplicationGraphConnection>> Near;
	for (const FMMOGraphConnection& Conn : GraphConnections)
	{
		const AMMOPlayerCharacter* Viewer = Conn.Pawn.Get();
		if (!Viewer || FVector::DistSquared2D(Viewer->GetActorLocation(), Location) > NearSq || !IsValid(Conn.Manager) || !Conn.Manager->NetConnection) { continue; }
		Near.Add(Conn.Manager);
	}
	if (Near.Num() == 0)
	{
		return true;
	}
	// The base class serializes once and loops over Connections, so narrow that list for this call.
	TGuardValue<TArray<TObjectPtr<UNetReplicationGraphConnection>>> Narrowed(Connections, Near);
	return Super::ProcessRemoteFunction(Actor, Function, Parameters, OutParms, Stack, SubObject);
}
