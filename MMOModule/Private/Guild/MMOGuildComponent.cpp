// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Guild/MMOGuildComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

UMMOGuildComponent::UMMOGuildComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UMMOGuildComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOGuildComponent, GuildId);
	DOREPLIFETIME(UMMOGuildComponent, GuildName);
	DOREPLIFETIME(UMMOGuildComponent, Rank);
	DOREPLIFETIME_CONDITION(UMMOGuildComponent, PendingGuildName, COND_OwnerOnly);
}

AMMOPlayerCharacter* UMMOGuildComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

void UMMOGuildComponent::SetGuild(const FGuid& InId, const FString& InName, EMMOGuildRank InRank)
{
	GuildId = InId;
	GuildName = InName;
	Rank = InRank;
}

TArray<AMMOPlayerCharacter*> UMMOGuildComponent::GetGuildMembers() const
{
	TArray<AMMOPlayerCharacter*> Members;
	if (!GuildId.IsValid() || !GetWorld())
	{
		if (AMMOPlayerCharacter* Self = GetPlayer()) { Members.Add(Self); }
		return Members;
	}
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		if (It->GetGuild() && It->GetGuild()->GuildId == GuildId)
		{
			Members.Add(*It);
		}
	}
	return Members;
}

bool UMMOGuildComponent::CreateGuild(const FString& Name)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || IsInGuild() || Name.IsEmpty())
	{
		return false;
	}
	SetGuild(FGuid::NewGuid(), Name, EMMOGuildRank::Leader);
	UE_LOG(LogMMO, Log, TEXT("Guild '%s' founded by %s."), *Name, *Me->GetName());
	return true;
}

bool UMMOGuildComponent::InviteNearest()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || !CanInvite() || !GetWorld())
	{
		return false;
	}
	const FVector Origin = Me->GetActorLocation();
	float BestSq = InviteRange * InviteRange;
	AMMOPlayerCharacter* Best = nullptr;
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		AMMOPlayerCharacter* Other = *It;
		if (Other == Me || !Other->GetGuild() || Other->GetGuild()->IsInGuild() || !Cast<APlayerController>(Other->GetController()))
		{
			continue;
		}
		const float DSq = FVector::DistSquared(Origin, Other->GetActorLocation());
		if (DSq <= BestSq) { BestSq = DSq; Best = Other; }
	}
	if (!Best)
	{
		return false;
	}
	UMMOGuildComponent* Their = Best->GetGuild();
	Their->PendingInviter = Me;
	Their->PendingGuildId = GuildId;
	Their->PendingGuildName = GuildName;
	UE_LOG(LogMMO, Log, TEXT("Guild '%s': %s invited %s."), *GuildName, *Me->GetName(), *Best->GetName());
	return true;
}

bool UMMOGuildComponent::AcceptInvite()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || PendingGuildName.IsEmpty() || IsInGuild())
	{
		return false;
	}
	AMMOPlayerCharacter* Inviter = PendingInviter.Get();
	if (!Inviter || !Inviter->GetGuild() || Inviter->GetGuild()->GuildId != PendingGuildId || !PendingGuildId.IsValid())
	{
		DeclineInvite();
		return false;
	}
	SetGuild(PendingGuildId, PendingGuildName, EMMOGuildRank::Member);
	PendingGuildName.Reset();
	PendingInviter = nullptr;
	PendingGuildId.Invalidate();
	UE_LOG(LogMMO, Log, TEXT("%s joined guild '%s'."), *Me->GetName(), *GuildName);
	return true;
}

void UMMOGuildComponent::DeclineInvite()
{
	if (GetPlayer() && GetPlayer()->HasAuthority())
	{
		PendingGuildName.Reset();
		PendingInviter = nullptr;
		PendingGuildId.Invalidate();
	}
}

void UMMOGuildComponent::LeaveGuild()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || !IsInGuild())
	{
		return;
	}
	const bool bWasLeader = Rank == EMMOGuildRank::Leader;
	const FGuid OldId = GuildId;
	SetGuild(FGuid(), FString(), EMMOGuildRank::Member);
	// A leaving leader disbands the guild for everyone online.
	if (bWasLeader && GetWorld())
	{
		for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
		{
			if (UMMOGuildComponent* G = It->GetGuild())
			{
				if (G->GuildId == OldId) { G->SetGuild(FGuid(), FString(), EMMOGuildRank::Member); }
			}
		}
	}
	UE_LOG(LogMMO, Log, TEXT("%s left the guild%s."), *Me->GetName(), bWasLeader ? TEXT(" (disbanded)") : TEXT(""));
}

bool UMMOGuildComponent::PromoteNearest()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || !IsInGuild() || Rank == EMMOGuildRank::Member || !GetWorld())
	{
		return false;
	}
	const FVector Origin = Me->GetActorLocation();
	float BestSq = InviteRange * InviteRange;
	AMMOPlayerCharacter* Best = nullptr;
	for (AMMOPlayerCharacter* Member : GetGuildMembers())
	{
		if (Member == Me || !Member->GetGuild() || Member->GetGuild()->Rank != EMMOGuildRank::Member)
		{
			continue;
		}
		const float DSq = FVector::DistSquared(Origin, Member->GetActorLocation());
		if (DSq <= BestSq) { BestSq = DSq; Best = Member; }
	}
	if (!Best)
	{
		return false;
	}
	Best->GetGuild()->Rank = EMMOGuildRank::Officer;
	UE_LOG(LogMMO, Log, TEXT("Guild '%s': %s promoted to Officer."), *GuildName, *Best->GetName());
	return true;
}

void UMMOGuildComponent::DisbandGuild()
{
	if (GetPlayer() && GetPlayer()->HasAuthority() && Rank == EMMOGuildRank::Leader)
	{
		LeaveGuild(); // leader-leave already disbands for all
	}
}

void UMMOGuildComponent::GetSnapshot(FGuid& OutId, FString& OutName, EMMOGuildRank& OutRank) const
{
	OutId = GuildId;
	OutName = GuildName;
	OutRank = Rank;
}

void UMMOGuildComponent::RestoreGuild(const FGuid& InId, const FString& InName, EMMOGuildRank InRank)
{
	if (GetPlayer() && GetPlayer()->HasAuthority())
	{
		SetGuild(InId, InName, InRank);
	}
}

void UMMOGuildComponent::Server_CreateGuild_Implementation(const FString& Name) { CreateGuild(Name); }
void UMMOGuildComponent::Server_InviteNearest_Implementation() { InviteNearest(); }
void UMMOGuildComponent::Server_AcceptInvite_Implementation() { AcceptInvite(); }
void UMMOGuildComponent::Server_DeclineInvite_Implementation() { DeclineInvite(); }
void UMMOGuildComponent::Server_LeaveGuild_Implementation() { LeaveGuild(); }
void UMMOGuildComponent::Server_PromoteNearest_Implementation() { PromoteNearest(); }
void UMMOGuildComponent::Server_DisbandGuild_Implementation() { DisbandGuild(); }
