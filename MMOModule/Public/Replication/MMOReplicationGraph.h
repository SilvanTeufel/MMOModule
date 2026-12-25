// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ReplicationGraph.h"
#include "Replication/MMOUnitStream.h"
#include "MMOReplicationGraph.generated.h"

class AMMOPlayerCharacter;
class AUnitBase;
class AUnitClientBubbleInfo;

/**
 * The units one player knows about, spread over as many frames as an actor update takes. A list with
 * every unit in every frame would cost the graph's prioritization for all of them each time.
 */
UCLASS()
class UMMONearbyUnitsNode : public UReplicationGraphNode
{
	GENERATED_BODY()

public:
	virtual void NotifyAddNetworkActor(const FNewReplicatedActorInfo& Actor) override {}
	virtual bool NotifyRemoveNetworkActor(const FNewReplicatedActorInfo& ActorInfo, bool bWarnIfNotFound = true) override;
	virtual bool NotifyActorRenamed(const FRenamedReplicatedActorInfo& Actor, bool bWarnIfNotFound = true) override { return false; }
	virtual void NotifyResetAllNetworkActors() override { Buckets.Reset(); Fresh.Reset(); }
	virtual void GatherActorListsForConnection(const FConnectionGatherActorListParameters& Params) override;

	void ResetBuckets(int32 Count);
	/** Actors with the same Offset stay in step on all connections, which lets them share serialized data. */
	void AddActor(AActor* Actor, int32 Offset = 0);
	/** Sent with the next gather instead of waiting for the bucket's turn. */
	void AddFresh(AActor* Actor) { Fresh.Add(Actor); }

private:
	TArray<FActorRepListRefView> Buckets;
	FActorRepListRefView Fresh;
	uint32 FreshFrame = 0;
	/** Gathers so far. Not the frame number: a connection is not served in every frame. */
	uint32 Turn = 0;
};

/** Everything the graph keeps for one player connection. */
USTRUCT()
struct FMMOGraphConnection
{
	GENERATED_BODY()

	UPROPERTY() TObjectPtr<UNetConnection> NetConnection = nullptr;
	/** Controller, pawn, unit stream and other actors only this player sees. */
	UPROPERTY() TObjectPtr<UReplicationGraphNode_AlwaysRelevant_ForConnection> OwnerNode = nullptr;
	UPROPERTY() TObjectPtr<UNetReplicationGraphConnection> Manager = nullptr;
	/** Units within NearRadius, group and target. */
	UPROPERTY() TObjectPtr<UMMONearbyUnitsNode> UnitsNode = nullptr;
	/** The other visible units and all player states. */
	UPROPERTY() TObjectPtr<UMMONearbyUnitsNode> FarNode = nullptr;
	UPROPERTY() TObjectPtr<AMMOUnitStream> Stream = nullptr;

	TWeakObjectPtr<AMMOPlayerCharacter> Pawn;
	TArray<AMMOUnitStream::FVisibleUnit> Visible;
	TSet<uint32> VisibleIds;
	uint32 StreamUpdates = 0;
	/** When this client last got the host's list of units. */
	double RegistryTime = -1000.0;
};

/**
 * Relevancy for a zone. RTSUnitTemplate marks every unit as always relevant (an RTS player needs the whole
 * battlefield), so without this graph every player and mob goes to every client. Here a client gets the units nearest to
 * its pawn (at most MaxRelevantUnits), its group and target, and the few actors that concern everyone.
 *
 * Active for worlds whose game mode is an AMMOZoneGameMode; other maps of the project keep their setup.
 * `MMO.Net.Graph 0` before the server starts listening turns it off.
 */
UCLASS(transient)
class MMOMODULE_API UMMOReplicationGraph : public UReplicationGraph
{
	GENERATED_BODY()

public:
	/** Bind/unbind the driver factory. Leaves a factory the project bound itself alone. */
	static void RegisterFactory();
	static void UnregisterFactory();

	virtual void InitGlobalActorClassSettings() override;
	virtual void InitGlobalGraphNodes() override;
	virtual void InitConnectionGraphNodes(UNetReplicationGraphConnection* ConnectionManager) override;
	virtual void RemoveClientConnection(UNetConnection* NetConnection) override;
	virtual void RouteAddNetworkActorToNodes(const FNewReplicatedActorInfo& ActorInfo, FGlobalActorReplicationInfo& GlobalInfo) override;
	virtual void RouteRemoveNetworkActorToNodes(const FNewReplicatedActorInfo& ActorInfo) override;
	virtual int32 ServerReplicateActors(float DeltaSeconds) override;
	virtual bool ProcessRemoteFunction(AActor* Actor, UFunction* Function, void* Parameters, FOutParmRec* OutParms, FFrame* Stack, UObject* SubObject) override;

private:
	struct FUnitEntry
	{
		TObjectKey<AUnitBase> Key;
		AUnitBase* Unit = nullptr; // removed in RouteRemoveNetworkActorToNodes before it dies
		uint32 NetID = 0;
		FVector Location = FVector::ZeroVector;
		/** When the unit got its NetID. */
		double Born = 0.0;
	};

	FMMOGraphConnection* FindConnection(const UNetConnection* NetConnection);
	void UpdateConnection(FMMOGraphConnection& Conn, int32 ConnIndex, const AUnitClientBubbleInfo* Source);
	/** Re-pick the units this player knows about. */
	void SelectUnits(FMMOGraphConnection& Conn);
	TWeakObjectPtr<AActor> Registry;
	void RefreshUnitTable();
	/** Switches off the engine processor that would create (and make the host fill) one full bubble per client. */
	void DisablePerClientHostBubbles();
	AUnitClientBubbleInfo* GetHostBubble();

	UPROPERTY() TObjectPtr<UReplicationGraphNode_GridSpatialization2D> GridNode;
	UPROPERTY() TObjectPtr<UReplicationGraphNode_ActorList> GlobalNode;
	UPROPERTY() TArray<FMMOGraphConnection> GraphConnections;
	/** Owner-only actors whose owner has no connection yet. */
	UPROPERTY() TArray<TObjectPtr<AActor>> PendingOwnerActors;

	TArray<FUnitEntry> Units;
	TWeakObjectPtr<AUnitClientBubbleInfo> HostBubble;
	uint32 Frame = 0;
	/** Every how many frames a connection is served, see UMMOModuleSettings::ConnectionHz. */
	int32 ServeEvery = 1;
	float SmoothedDelta = 0.f;
	int32 GetTurns(float Hz) const;
};
