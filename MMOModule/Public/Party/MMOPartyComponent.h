// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOPartyComponent.generated.h"

class AMMOPlayerCharacter;

/** How looted items are handed out in a party. */
UENUM(BlueprintType)
enum class EMMOLootMode : uint8
{
	FreeForAll,   // the killer keeps every drop
	RoundRobin    // drops rotate through the party members in range
};

/**
 * Party membership for one player. A party is the set of characters sharing a PartyId (a FGuid minted
 * when the first invite is accepted); the id replicates to everyone so any client can group party frames.
 * The leader is whoever created the party. Server-authoritative invite/accept/leave; a pending invite
 * replicates to the invitee's owner for the HUD prompt.
 *
 * Ties into progression: kills shared XP with nearby party members (see UMMOProgressionComponent).
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOPartyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOPartyComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** How close another player must be to receive an invite. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Party")
	float InviteRange = 3000.f;

	// --- Server API ---
	/** Invite the nearest eligible player in range. Returns false if none / already partied differently. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Party")
	bool InviteNearest();

	/** Accept the pending invite: join (or form) the inviter's party. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Party")
	bool AcceptInvite();

	static constexpr int32 MaxMembers = 5;
	/** Server: into the party of this player, who leads a new one if there was none. False if it is full. */
	bool Join(AMMOPlayerCharacter& Leader);

	UFUNCTION(BlueprintCallable, Category = "MMO|Party")
	void DeclineInvite();

	/** Leave the party (if leader, the party disbands for everyone). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Party")
	void LeaveParty();

	// --- Client -> server request RPCs ---
	UFUNCTION(Server, Reliable) void Server_InviteNearest();
	UFUNCTION(Server, Reliable) void Server_AcceptInvite();
	UFUNCTION(Server, Reliable) void Server_DeclineInvite();
	UFUNCTION(Server, Reliable) void Server_LeaveParty();

	// --- Queries ---
	UFUNCTION(BlueprintPure, Category = "MMO|Party") bool IsInParty() const { return PartyId.IsValid(); }
	UFUNCTION(BlueprintPure, Category = "MMO|Party") bool IsLeader() const { return bIsLeader; }
	UFUNCTION(BlueprintPure, Category = "MMO|Party") bool HasPendingInvite() const { return !PendingInviterName.IsEmpty(); }
	UFUNCTION(BlueprintPure, Category = "MMO|Party") FString GetPendingInviterName() const { return PendingInviterName; }
	FGuid GetPartyId() const { return PartyId; }

	/** All characters in this party (including self), server or client (grouped by PartyId). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Party")
	TArray<AMMOPlayerCharacter*> GetPartyMembers() const;

	UFUNCTION(BlueprintPure, Category = "MMO|Party") EMMOLootMode GetLootMode() const { return LootMode; }

	/** Leader: set the party loot mode (applies to every member). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Party")
	void SetLootMode(EMMOLootMode Mode);

	UFUNCTION(Server, Reliable) void Server_SetLootMode(EMMOLootMode Mode);

	/**
	 * Server: pick who receives a drop from a kill at Origin. FreeForAll or solo -> self; RoundRobin ->
	 * the next party member within Range, rotating each call. Never null when the caller is valid.
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Party")
	AMMOPlayerCharacter* NextLootRecipient(const FVector& Origin, float Range);

private:
	/** Shared party id (valid = in a party). Replicated to everyone for party frames. */
	UPROPERTY(Replicated) FGuid PartyId;

	UPROPERTY(Replicated) bool bIsLeader = false;

	/** Loot distribution mode (replicated so the HUD shows it; leader-set via Server_SetLootMode). */
	UPROPERTY(Replicated) EMMOLootMode LootMode = EMMOLootMode::RoundRobin;

	/** Server-only round-robin cursor for THIS character's kills. */
	int32 LootRotation = 0;

	/** Name of whoever invited us, replicated to our owner for the prompt (empty = no invite). */
	UPROPERTY(Replicated) FString PendingInviterName;

	/** Server-only: the actual inviter, resolved on accept. */
	TWeakObjectPtr<AMMOPlayerCharacter> PendingInviter;

	AMMOPlayerCharacter* GetPlayer() const;

	/** Set/clear this player's party membership (server). */
	void SetParty(const FGuid& InId, bool bLeader);
};
