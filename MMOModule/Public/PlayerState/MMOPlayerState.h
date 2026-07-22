// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "GameplayTagContainer.h"
#include "MMOPlayerState.generated.h"

/**
 * Per-player state replicated to everyone.
 *
 * RTSUnitTemplate has no PlayerState at all — it keeps per-player data on the controller
 * (SelectableTeamId, AlliedTeamsMask), which only ever reaches its owner. That is fine for an
 * RTS. An MMO needs nameplates, party frames and chat attribution for players you do not own,
 * so this class exists.
 *
 * Replicated at a low frequency on purpose: a nameplate does not need 30 Hz.
 */
UCLASS()
class MMOMODULE_API AMMOPlayerState : public APlayerState
{
	GENERATED_BODY()

public:
	AMMOPlayerState();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void CopyProperties(APlayerState* PlayerState) override;

	/** Server-authoritative. Set from the redeemed handoff ticket, never from client input. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO")
	FString AccountId;

	/** The persistent identity, stable across zones. Not AUnitBase::UnitIndex — see FMMOCharacterKey. */
	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO")
	FGuid CharacterId;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO")
	FString CharacterName;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO")
	int32 CharacterLevel = 1;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO")
	FGameplayTag ClassTag;

	UPROPERTY(Replicated, BlueprintReadOnly, Category = "MMO")
	FName PartyId;
};
