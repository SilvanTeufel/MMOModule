// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Instances/MMODungeonInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/WeaponComponent.h"
#include "Inventory/MMOInventoryComponent.h"
#include "MMOLog.h"
#include "Net/UnrealNetwork.h"
#include "Party/MMOPartyComponent.h"
#include "Progression/MMOProgressionComponent.h"

namespace
{
	FName TagOf(int32 Group) { return FName(TEXT("MMODungeonGroup"), Group + 1); }

	FGuid PartyOf(const AMMOPlayerCharacter& Player)
	{
		return Player.GetParty() && Player.GetParty()->IsInParty() ? Player.GetParty()->GetPartyId() : FGuid();
	}
}

void AMMODungeonInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMODungeonInstance, GroupsLeft);
	DOREPLIFETIME(AMMODungeonInstance, bWon);
}

bool AMMODungeonInstance::IsFor(const AMMOPlayerCharacter& Player) const
{
	const FGuid Party = PartyOf(Player);
	return !IsFree() && (Party.IsValid() ? Party == PartyId : Alone.Get() == &Player);
}

bool AMMODungeonInstance::MayStay(const AMMOPlayerCharacter& Player) const
{
	return IsFor(Player);
}

void AMMODungeonInstance::OnTaken()
{
	AMMOPlayerCharacter* First = Members[0];
	PartyId = PartyOf(*First);
	Alone = PartyId.IsValid() ? static_cast<AMMOPlayerCharacter*>(nullptr) : First;
	bWon = bEngaged = false;
	Age = WonFor = 0.f;
	GroupsLeft = 0;
	for (int32 i = 0; i < Groups.Num(); ++i)
	{
		SpawnMobs(Groups[i].Class, Groups[i].Location, Groups[i].Num, Groups[i].Radius, Groups[i].bBoss ? 1100.f : 900.f, TagOf(i), MobLevel + (Groups[i].bBoss ? 2 : 0));
		GroupsLeft += Groups[i].bBoss ? 0 : 1;
	}
	UE_LOG(LogMMO, Log, TEXT("Dungeon %s: %d groups for %s."), *GetName(), Groups.Num(), PartyId.IsValid() ? TEXT("a party") : TEXT("one player"));
}

void AMMODungeonInstance::OnReleased()
{
	PartyId.Invalidate();
	Alone = nullptr;
	bWon = false;
	GroupsLeft = 0;
}

void AMMODungeonInstance::Step(float Seconds)
{
	// Somebody who was alone and now founds a party keeps the dungeon and can bring the others.
	if (!PartyId.IsValid() && Alone.IsValid()) { PartyId = PartyOf(*Alone); }

	if (bWon)
	{
		WonFor += Seconds;
		if (WonFor > CloseAfterSeconds)
		{
			const TArray<TObjectPtr<AMMOPlayerCharacter>> Now = Members;
			for (AMMOPlayerCharacter* Member : Now) { if (IsValid(Member)) { Leave(*Member); } }
		}
		return;
	}
	Age += Seconds;
	int32 Left = 0, Bosses = 0, Alive = 0;
	bool bHasBoss = false;
	for (int32 i = 0; i < Groups.Num(); ++i)
	{
		const int32 Num = CountMobs(TagOf(i));
		Alive += Num;
		(Groups[i].bBoss ? Bosses : Left) += Num > 0 ? 1 : 0;
		bHasBoss |= Groups[i].bBoss;
	}
	GroupsLeft = Left;
	bEngaged |= Alive > 0;
	if (!bEngaged || Age < 3.f || (bHasBoss ? Bosses : Left) > 0) { return; } // mobs need a moment to come to life

	bWon = true;
	ForceNetUpdate();
	UE_LOG(LogMMO, Log, TEXT("Dungeon %s cleared after %.0f s by %d players."), *GetName(), Age, Members.Num());
	for (AMMOPlayerCharacter* Member : Members)
	{
		if (!IsValid(Member)) { continue; }
		if (Member->GetWeaponComponent()) { Member->GetWeaponComponent()->AddGold(RewardGold); }
		if (Member->GetProgression()) { Member->GetProgression()->GrantXP(RewardXP); }
		if (Member->GetInventory() && RewardItems.Num()) { Member->GetInventory()->AddToBagById(RewardItems[FMath::RandHelper(RewardItems.Num())]); }
	}
}
