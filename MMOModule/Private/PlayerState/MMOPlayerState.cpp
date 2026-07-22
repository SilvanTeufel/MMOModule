// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "PlayerState/MMOPlayerState.h"
#include "Net/UnrealNetwork.h"

AMMOPlayerState::AMMOPlayerState()
{
	// Nameplates and party frames, not gameplay. 2 Hz is plenty and keeps 250 player states
	// from eating the connection budget.
	SetNetUpdateFrequency(2.f);
}

void AMMOPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AMMOPlayerState, AccountId);
	DOREPLIFETIME(AMMOPlayerState, CharacterId);
	DOREPLIFETIME(AMMOPlayerState, CharacterName);
	DOREPLIFETIME(AMMOPlayerState, CharacterLevel);
	DOREPLIFETIME(AMMOPlayerState, ClassTag);
	DOREPLIFETIME(AMMOPlayerState, PartyId);
}

void AMMOPlayerState::CopyProperties(APlayerState* PlayerState)
{
	Super::CopyProperties(PlayerState);

	// Carries identity across seamless travel within a process. Cross-process handoffs do NOT
	// come through here — those reload from the persistence provider after redeeming a ticket.
	if (AMMOPlayerState* Other = Cast<AMMOPlayerState>(PlayerState))
	{
		Other->AccountId = AccountId;
		Other->CharacterId = CharacterId;
		Other->CharacterName = CharacterName;
		Other->CharacterLevel = CharacterLevel;
		Other->ClassTag = ClassTag;
		Other->PartyId = PartyId;
	}
}
