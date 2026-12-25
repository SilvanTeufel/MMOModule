// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Info.h"
#include "Mass/Replication/UnitClientBubbleInfo.h"
#include "MMOUnitStream.generated.h"

class AMMOUnitStream;

/**
 * Forwards delta serialization to RTSUnitTemplate's own unit array: on the server to this player's
 * filtered copy, on the client straight into the local AUnitClientBubbleInfo. The host's replication
 * callbacks (arrival stamps, projectile visuals, shot prediction) therefore run unchanged.
 */
USTRUCT()
struct FMMOUnitStreamArray
{
	GENERATED_BODY()

	AMMOUnitStream* Owner = nullptr;

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms);
};

template<>
struct TStructOpsTypeTraits<FMMOUnitStreamArray> : public TStructOpsTypeTraitsBase2<FMMOUnitStreamArray>
{
	enum { WithNetDeltaSerializer = true };
};

/**
 * Per-player unit feed. RTSUnitTemplate keeps every unit of the world in one bubble actor, which suits
 * an RTS (everyone sees the battlefield) but not a zone with a thousand units. UMMOReplicationGraph
 * gives each connection one of these, filled only with units near its pawn.
 */
UCLASS(NotBlueprintable, NotPlaceable)
class MMOMODULE_API AMMOUnitStream : public AInfo
{
	GENERATED_BODY()

public:
	AMMOUnitStream();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void PostInitializeComponents() override;

	/** One unit this player should know about. */
	struct FVisibleUnit
	{
		uint32 NetID = 0;
		/** Near units move at the full stream rate, the others only when bIncludeFar is set. */
		bool bNear = false;
	};

	/** Server: copy the listed units from the host's bubble. Returns true if anything has to be sent. */
	bool UpdateFrom(const AUnitClientBubbleInfo& Source, TConstArrayView<FVisibleUnit> Visible, bool bIncludeFar, int32 MaxNewUnits);

	int32 Num() const { return ServerUnits.Items.Num(); }

private:
	friend struct FMMOUnitStreamArray;

	struct FEntry
	{
		int32 Index = INDEX_NONE;
		int32 SourceKey = INDEX_NONE;
		uint32 SeenPass = 0;
	};

	UPROPERTY(Replicated)
	FMMOUnitStreamArray Units;

	UPROPERTY(ReplicatedUsing = OnRep_SharedState)
	TArray<FProjectileStyle> ProjectileStyles;

	UPROPERTY(ReplicatedUsing = OnRep_SharedState)
	TArray<FPlayerMouseData> PlayerMouseDatas;

	UFUNCTION()
	void OnRep_SharedState();

	AUnitClientBubbleInfo* GetLocalBubble();

	/** Server: this player's filtered copy. */
	FUnitReplicationArray ServerUnits;
	TMap<uint32, FEntry> Entries;
	uint32 Pass = 0;

	TWeakObjectPtr<AUnitClientBubbleInfo> LocalBubble;
};
