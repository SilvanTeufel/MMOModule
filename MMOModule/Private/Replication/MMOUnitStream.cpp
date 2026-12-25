// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Replication/MMOUnitStream.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"

namespace
{
	/**
	 * The host's array type is not exported, so its template code cannot be instantiated here. Its
	 * serializer is reachable through the property that holds it in the exported bubble class.
	 */
	UScriptStruct::ICppStructOps* GetHostArrayOps()
	{
		static UScriptStruct::ICppStructOps* Ops = []() -> UScriptStruct::ICppStructOps*
		{
			const FStructProperty* Prop = CastField<FStructProperty>(
				AUnitClientBubbleInfo::StaticClass()->FindPropertyByName(TEXT("Agents")));
			return Prop && Prop->Struct ? Prop->Struct->GetCppStructOps() : nullptr;
		}();
		return Ops;
	}
}

bool FMMOUnitStreamArray::NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
{
	UScriptStruct::ICppStructOps* Ops = GetHostArrayOps();
	if (!Owner || !Ops)
	{
		return false;
	}
	// The per-property mode looks the item layout up by the replicated property, which is this wrapper and
	// not a fast array. Whole items it is; both ends run this line, so the formats match.
	DeltaParms.bSupportsFastArrayDeltaStructSerialization = false;

	if (Owner->GetNetMode() != NM_Client)
	{
		return Ops->NetDeltaSerialize(DeltaParms, &Owner->ServerUnits);
	}
	AUnitClientBubbleInfo* Bubble = Owner->GetLocalBubble();
	return Bubble && Ops->NetDeltaSerialize(DeltaParms, &Bubble->Agents);
}

AMMOUnitStream::AMMOUnitStream()
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	NetPriority = 3.f;
}

void AMMOUnitStream::PostInitializeComponents()
{
	Super::PostInitializeComponents();
	Units.Owner = this;
}

void AMMOUnitStream::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMOUnitStream, Units);
	DOREPLIFETIME(AMMOUnitStream, ProjectileStyles);
	DOREPLIFETIME(AMMOUnitStream, PlayerMouseDatas);
}

bool AMMOUnitStream::UpdateFrom(const AUnitClientBubbleInfo& Source, TConstArrayView<FVisibleUnit> Visible, bool bIncludeFar, int32 MaxNewUnits)
{
	++Pass;
	bool bDirty = false;

	for (const FVisibleUnit& Unit : Visible)
	{
		const FUnitReplicationItem* Src = Source.Agents.FindItemByNetID(FMassNetworkID(Unit.NetID));
		if (!Src)
		{
			continue;
		}
		if (FEntry* Known = Entries.Find(Unit.NetID))
		{
			Known->SeenPass = Pass;
			if (Known->SourceKey != Src->ReplicationKey && (bIncludeFar || Unit.bNear))
			{
				FUnitReplicationItem& Item = ServerUnits.Items[Known->Index];
				const int32 KeepID = Item.ReplicationID; // assignment resets the fast array bookkeeping
				const int32 KeepKey = Item.ReplicationKey;
				Item = *Src;
				Item.ReplicationID = KeepID;
				Item.ReplicationKey = KeepKey;
				ServerUnits.MarkItemDirty(Item);
				Known->SourceKey = Src->ReplicationKey;
				bDirty = true;
			}
		}
		else if (MaxNewUnits > 0) // a full zone in one bunch would exceed the packet limit
		{
			--MaxNewUnits;
			FEntry& Entry = Entries.Add(Unit.NetID);
			Entry.Index = ServerUnits.Items.Add(*Src);
			Entry.SourceKey = Src->ReplicationKey;
			Entry.SeenPass = Pass;
			ServerUnits.MarkItemDirty(ServerUnits.Items[Entry.Index]);
			bDirty = true;
		}
	}

	bool bRemoved = false;
	for (int32 i = ServerUnits.Items.Num() - 1; i >= 0; --i)
	{
		const uint32 Id = ServerUnits.Items[i].NetID.GetValue();
		if (Entries.FindChecked(Id).SeenPass != Pass)
		{
			Entries.Remove(Id);
			ServerUnits.Items.RemoveAt(i, EAllowShrinking::No); // keeps ReplicationIDs, RemoveAtSwap would not
			bRemoved = true;
		}
	}
	if (bRemoved)
	{
		ServerUnits.MarkArrayDirty();
		for (int32 i = 0; i < ServerUnits.Items.Num(); ++i)
		{
			Entries.FindChecked(ServerUnits.Items[i].NetID.GetValue()).Index = i;
		}
		bDirty = true;
	}

	if (ProjectileStyles.Num() != Source.ProjectileStyleRegistry.Num())
	{
		ProjectileStyles = Source.ProjectileStyleRegistry; // append-only registry
		bDirty = true;
	}
	if (PlayerMouseDatas != Source.PlayerMouseDatas)
	{
		PlayerMouseDatas = Source.PlayerMouseDatas;
		bDirty = true;
	}
	return bDirty;
}

AUnitClientBubbleInfo* AMMOUnitStream::GetLocalBubble()
{
	if (!LocalBubble.IsValid())
	{
		UWorld* World = GetWorld();
		if (!World || World->GetNetMode() != NM_Client)
		{
			return nullptr;
		}
		if (TActorIterator<AUnitClientBubbleInfo> It(World); It)
		{
			LocalBubble = *It;
		}
		else
		{
			LocalBubble = World->SpawnActor<AUnitClientBubbleInfo>();
		}
	}
	return LocalBubble.Get();
}

void AMMOUnitStream::OnRep_SharedState()
{
	if (AUnitClientBubbleInfo* Bubble = GetLocalBubble())
	{
		Bubble->ProjectileStyleRegistry = ProjectileStyles;
		Bubble->PlayerMouseDatas = PlayerMouseDatas;
	}
}
