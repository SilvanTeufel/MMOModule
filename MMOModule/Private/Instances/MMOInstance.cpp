// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Instances/MMOInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "GAS/AttributeSetBase.h"
#include "Instances/MMOInstanceSubsystem.h"
#include "MMOLog.h"
#include "Net/UnrealNetwork.h"
#include "Spawning/MMOMobSpawner.h"
#include "Status/MMOStatusComponent.h"
#include "TimerManager.h"
#include "World/MMOMount.h"

AMMOInstance::AMMOInstance()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;
	SetNetUpdateFrequency(4.f);
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Entries.Add(FTransform::Identity);
}

void AMMOInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMOInstance, Members);
	DOREPLIFETIME(AMMOInstance, bTaken);
}

void AMMOInstance::BeginPlay()
{
	Super::BeginPlay();
	if (UMMOInstanceSubsystem* All = HasAuthority() ? UMMOInstanceSubsystem::Get(this) : nullptr)
	{
		All->Register(*this);
		GetWorldTimerManager().SetTimer(PollTimer, this, &AMMOInstance::Poll, 0.5f, true, FMath::FRandRange(0.1f, 0.6f));
	}
}

void AMMOInstance::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UMMOInstanceSubsystem* All = UMMOInstanceSubsystem::Get(this)) { All->Unregister(*this); }
	Super::EndPlay(Reason);
}

FTransform AMMOInstance::GetEntry(const AMMOPlayerCharacter& Player) const
{
	const int32 Place = FMath::Max(0, Members.IndexOfByPredicate([&](const AMMOPlayerCharacter* M) { return M == &Player; }));
	const int32 Entry = Entries.Num() ? Player.GetInstanceTeam() % Entries.Num() : INDEX_NONE;
	const FTransform At = (Entry >= 0 ? Entries[Entry] : FTransform::Identity) * GetActorTransform();
	// Side by side, not inside each other.
	const float Side = ((Place % 5) - 2) * 130.f;
	return FTransform(At.GetRotation(), At.TransformPosition(FVector(-(Place / 5) * 130.f, Side, 0.f)) + FVector(0.0, 0.0, Player.GetSimpleCollisionHalfHeight() + 10.0));
}

void AMMOInstance::Enter(AMMOPlayerCharacter& Player, int32 Team)
{
	if (Player.GetInstance() == this) { return; }
	if (AMMOInstance* Old = Player.GetInstance()) { Old->Leave(Player); }
	Player.DismountToAct();
	const bool bFirst = !bTaken;
	bTaken = true;
	Members.AddUnique(&Player);
	Player.SetInstance(this, Team, Player.GetActorTransform());
	const FTransform At = GetEntry(Player);
	Player.TeleportServer(At.GetLocation());
	Player.SetActorRotation(At.Rotator());
	Player.ResetTarget();
	ForceNetUpdate();
	UE_LOG(LogMMO, Log, TEXT("%s entered %s (team %d)."), *Player.GetName(), *GetName(), Team);
	if (bFirst) { OnTaken(); }
}

void AMMOInstance::Expel(AMMOPlayerCharacter& Player)
{
	const FTransform Back = Player.GetReturnTransform();
	Player.SetInstance(nullptr, 0, Back);
	if (UMMOStatusComponent* Status = Player.GetStatus()) { Status->Clear(true); }
	Player.ResetTarget();
	if (Player.IsMMODead()) { Player.ReviveAt(Back); }
	else { Player.TeleportServer(Back.GetLocation()); }
}

void AMMOInstance::Leave(AMMOPlayerCharacter& Player)
{
	if (Player.GetInstance() != this) { return; }
	Members.Remove(&Player);
	Expel(Player);
	ForceNetUpdate();
	UE_LOG(LogMMO, Log, TEXT("%s left %s."), *Player.GetName(), *GetName());
}

void AMMOInstance::Poll()
{
	if (!bTaken) { return; }
	// From a copy, because leaving changes the list.
	const TArray<TObjectPtr<AMMOPlayerCharacter>> Now = Members;
	Members.RemoveAll([this](const AMMOPlayerCharacter* M) { return !IsValid(M) || M->GetInstance() != this; });
	for (AMMOPlayerCharacter* Member : Now)
	{
		if (!IsValid(Member) || Member->GetInstance() != this) { continue; }
		if (!MayStay(*Member)) { Leave(*Member); }
		else if (FVector::Dist2D(Member->GetActorLocation(), GetActorLocation()) > Extent)
		{
			Member->TeleportServer(GetEntry(*Member).GetLocation()); // no way out but the portal
		}
	}
	if (Members.IsEmpty())
	{
		RemoveMobs();
		OnReleased();
		bTaken = false;
		ForceNetUpdate();
		UE_LOG(LogMMO, Log, TEXT("%s is free again."), *GetName());
		return;
	}
	Step(0.5f);
}

void AMMOInstance::SpawnMobs(TSubclassOf<AUnitBase> Class, const FVector& Around, int32 Num, float Radius, float Aggro, FName Tag, int32 Level)
{
	const FVector Middle = GetActorTransform().TransformPosition(Around);
	for (int32 i = 0; i < Num && Class; ++i)
	{
		const double Angle = UE_TWO_PI * i / Num;
		const FVector Offset = Num == 1 ? FVector::ZeroVector : FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0) * Radius;
		if (AUnitBase* Mob = AMMOMobSpawner::SpawnMob(GetWorld(), Class, Middle + Offset + FVector(0.0, 0.0, 120.0), 2, UnitData::Patrol, 3000.f, Middle + Offset, Aggro, Level))
		{
			Mob->Tags.Add(Tag);
			Mobs.Add(Mob);
		}
	}
}

int32 AMMOInstance::CountMobs(FName Tag) const
{
	int32 Num = 0;
	for (const TWeakObjectPtr<AUnitBase>& Mob : Mobs)
	{
		if (Mob.IsValid() && Mob->ActorHasTag(Tag) && Mob->Attributes && Mob->Attributes->GetHealth() > 0.f) { ++Num; }
	}
	return Num;
}

void AMMOInstance::RemoveMobs()
{
	for (const TWeakObjectPtr<AUnitBase>& Mob : Mobs) { if (Mob.IsValid()) { Mob->Destroy(); } }
	Mobs.Reset();
}
