// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Instances/MMOArenaComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "GameFramework/GameStateBase.h"
#include "Instances/MMOInstanceSubsystem.h"
#include "Instances/MMOPortal.h"
#include "Net/UnrealNetwork.h"

UMMOArenaComponent::UMMOArenaComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
	Records.SetNum(MaxTeamSize);
}

void UMMOArenaComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UMMOArenaComponent, Records, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOArenaComponent, QueuedSize, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOArenaComponent, QueuedSince, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOArenaComponent, LastChange, COND_OwnerOnly);
}

const FMMOArenaRecord& UMMOArenaComponent::GetRecord(int32 TeamSize) const
{
	static const FMMOArenaRecord None;
	return Records.IsValidIndex(TeamSize - 1) ? Records[TeamSize - 1] : None;
}

void UMMOArenaComponent::SetRecords(const TArray<FMMOArenaRecord>& In)
{
	Records = In;
	Records.SetNum(MaxTeamSize);
}

float UMMOArenaComponent::GetQueuedSeconds() const
{
	const AGameStateBase* State = GetWorld() ? GetWorld()->GetGameState() : nullptr;
	return QueuedSize > 0 && State ? float(FMath::Max(0.0, State->GetServerWorldTimeSeconds() - QueuedSince)) : 0.f;
}

void UMMOArenaComponent::Server_Join_Implementation(int32 TeamSize)
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	UMMOInstanceSubsystem* All = UMMOInstanceSubsystem::Get(this);
	if (!Player || !All || !AMMOPortal::FindNear(*Player, EMMOPortalKind::Arena, 300.f)) { return; }
	FText Why;
	if (!(TeamSize == 0 ? All->StartPractice(*Player, Why) : All->JoinQueue(*Player, TeamSize, Why)) && !Why.IsEmpty()) { Player->Client_Notice(Why); }
}

void UMMOArenaComponent::Server_Leave_Implementation()
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	UMMOInstanceSubsystem* All = UMMOInstanceSubsystem::Get(this);
	if (Player && All) { All->LeaveQueue(*Player); }
}
