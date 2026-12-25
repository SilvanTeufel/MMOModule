// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Party/MMOPartyComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

UMMOPartyComponent::UMMOPartyComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UMMOPartyComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOPartyComponent, PartyId);       // to everyone: party frames group by this
	DOREPLIFETIME(UMMOPartyComponent, bIsLeader);
	DOREPLIFETIME(UMMOPartyComponent, LootMode);
	DOREPLIFETIME_CONDITION(UMMOPartyComponent, PendingInviterName, COND_OwnerOnly);
}

void UMMOPartyComponent::SetLootMode(EMMOLootMode Mode)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || !bIsLeader)
	{
		return;
	}
	// Apply to every member so the whole party agrees.
	for (AMMOPlayerCharacter* Member : GetPartyMembers())
	{
		if (Member && Member->GetParty())
		{
			Member->GetParty()->LootMode = Mode;
		}
	}
	UE_LOG(LogMMO, Log, TEXT("Party: loot mode set to %s."), Mode == EMMOLootMode::RoundRobin ? TEXT("RoundRobin") : TEXT("FreeForAll"));
}

void UMMOPartyComponent::Server_SetLootMode_Implementation(EMMOLootMode Mode) { SetLootMode(Mode); }

AMMOPlayerCharacter* UMMOPartyComponent::NextLootRecipient(const FVector& Origin, float Range)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || LootMode == EMMOLootMode::FreeForAll || !IsInParty())
	{
		return Me;
	}
	TArray<AMMOPlayerCharacter*> InRange;
	const float RangeSq = Range * Range;
	for (AMMOPlayerCharacter* Member : GetPartyMembers())
	{
		if (Member && FVector::DistSquared(Origin, Member->GetActorLocation()) <= RangeSq)
		{
			InRange.Add(Member);
		}
	}
	if (InRange.Num() == 0)
	{
		return Me;
	}
	// Stable order so the rotation is deterministic across calls.
	InRange.Sort([](const AMMOPlayerCharacter& A, const AMMOPlayerCharacter& B) { return A.GetName() < B.GetName(); });
	AMMOPlayerCharacter* Recipient = InRange[LootRotation % InRange.Num()];
	++LootRotation;
	return Recipient;
}

AMMOPlayerCharacter* UMMOPartyComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

void UMMOPartyComponent::SetParty(const FGuid& InId, bool bLeader)
{
	PartyId = InId;
	bIsLeader = bLeader;
}

TArray<AMMOPlayerCharacter*> UMMOPartyComponent::GetPartyMembers() const
{
	TArray<AMMOPlayerCharacter*> Members;
	if (!PartyId.IsValid() || !GetWorld())
	{
		if (AMMOPlayerCharacter* Self = GetPlayer()) { Members.Add(Self); } // solo
		return Members;
	}
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		if (UMMOPartyComponent* PC = It->GetParty())
		{
			if (PC->PartyId == PartyId)
			{
				Members.Add(*It);
			}
		}
	}
	return Members;
}

bool UMMOPartyComponent::InviteNearest()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || !GetWorld())
	{
		return false;
	}
	const FVector Origin = Me->GetActorLocation();
	const float RangeSq = InviteRange * InviteRange;
	AMMOPlayerCharacter* Best = nullptr;
	float BestSq = RangeSq;
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		AMMOPlayerCharacter* Other = *It;
		if (Other == Me || !Other->GetParty() || !Cast<APlayerController>(Other->GetController()))
		{
			continue;
		}
		// Skip players already in my party.
		if (PartyId.IsValid() && Other->GetParty()->PartyId == PartyId)
		{
			continue;
		}
		const float DSq = FVector::DistSquared(Origin, Other->GetActorLocation());
		if (DSq <= BestSq)
		{
			BestSq = DSq;
			Best = Other;
		}
	}
	if (!Best)
	{
		UE_LOG(LogMMO, Log, TEXT("Party: no player in range to invite."));
		return false;
	}
	UMMOPartyComponent* TheirParty = Best->GetParty();
	TheirParty->PendingInviter = Me;
	const FString MyName = (Me->GetPlayerState() && !Me->GetPlayerState()->GetPlayerName().IsEmpty())
		? Me->GetPlayerState()->GetPlayerName() : Me->GetName();
	TheirParty->PendingInviterName = MyName;
	UE_LOG(LogMMO, Log, TEXT("Party: %s invited %s."), *MyName, *Best->GetName());
	return true;
}

bool UMMOPartyComponent::AcceptInvite()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || PendingInviterName.IsEmpty())
	{
		return false;
	}
	AMMOPlayerCharacter* Inviter = PendingInviter.Get();
	if (Inviter && Join(*Inviter)) { return true; }
	DeclineInvite();
	return false;
}

bool UMMOPartyComponent::Join(AMMOPlayerCharacter& Leader)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	UMMOPartyComponent* Theirs = Leader.GetParty();
	if (!Me || !Me->HasAuthority() || !Theirs || Theirs == this) { return false; }
	if (Theirs->GetPartyMembers().Num() >= MaxMembers)
	{
		Me->Client_Notice(NSLOCTEXT("MMO", "PartyFull", "Die Gruppe ist voll"));
		return false;
	}
	if (IsInParty()) { LeaveParty(); }
	if (!Theirs->PartyId.IsValid()) { Theirs->SetParty(FGuid::NewGuid(), /*bLeader*/true); }
	SetParty(Theirs->PartyId, /*bLeader*/false);
	LootMode = Theirs->LootMode;
	PendingInviterName.Reset();
	PendingInviter = nullptr;
	UE_LOG(LogMMO, Log, TEXT("Party: %s joined %s's party (%s)."), *Me->GetName(), *Leader.GetName(), *PartyId.ToString());
	return true;
}

void UMMOPartyComponent::DeclineInvite()
{
	if (GetPlayer() && GetPlayer()->HasAuthority())
	{
		PendingInviterName.Reset();
		PendingInviter = nullptr;
	}
}

void UMMOPartyComponent::LeaveParty()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || !PartyId.IsValid())
	{
		return;
	}
	const FGuid OldId = PartyId;
	const bool bWasLeader = bIsLeader;
	SetParty(FGuid(), false);

	// A leader leaving disbands the party for everyone still in it.
	if (bWasLeader && GetWorld())
	{
		for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
		{
			if (UMMOPartyComponent* PC = It->GetParty())
			{
				if (PC->PartyId == OldId)
				{
					PC->SetParty(FGuid(), false);
				}
			}
		}
	}
	UE_LOG(LogMMO, Log, TEXT("Party: %s left the party%s."), *Me->GetName(), bWasLeader ? TEXT(" (disbanded)") : TEXT(""));
}

void UMMOPartyComponent::Server_InviteNearest_Implementation() { InviteNearest(); }
void UMMOPartyComponent::Server_AcceptInvite_Implementation() { AcceptInvite(); }
void UMMOPartyComponent::Server_DeclineInvite_Implementation() { DeclineInvite(); }
void UMMOPartyComponent::Server_LeaveParty_Implementation() { LeaveParty(); }
