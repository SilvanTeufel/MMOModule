// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOGuildComponent.generated.h"

class AMMOPlayerCharacter;

/** Rank within a guild. */
UENUM(BlueprintType)
enum class EMMOGuildRank : uint8
{
	Member,
	Officer,
	Leader
};

/**
 * Guild membership for one character. A guild is a persistent, named, ranked group larger than a party:
 * characters sharing a GuildId belong to it. Unlike the party (transient FGuid), the guild id + name +
 * rank are persisted per character, so you rejoin your guild on login and the roster reforms from whoever
 * is online. Officers/leader can invite; the leader can promote and disband.
 *
 * (Dev model: no offline registry — the "guild" is the set of online members with the same GuildId plus
 * everyone else who will load the same persisted GuildId. Good enough for a single-process MMO layer.)
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOGuildComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOGuildComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Guild")
	float InviteRange = 3000.f;

	// --- Server API ---
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild") bool CreateGuild(const FString& Name);
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild") bool InviteNearest();
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild") bool AcceptInvite();
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild") void DeclineInvite();
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild") void LeaveGuild();
	/** Leader/Officer promotes the nearest guild member one rank (Member->Officer). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild") bool PromoteNearest();
	/** Leader disbands the guild for everyone online with this GuildId. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild") void DisbandGuild();

	UFUNCTION(Server, Reliable) void Server_CreateGuild(const FString& Name);
	UFUNCTION(Server, Reliable) void Server_InviteNearest();
	UFUNCTION(Server, Reliable) void Server_AcceptInvite();
	UFUNCTION(Server, Reliable) void Server_DeclineInvite();
	UFUNCTION(Server, Reliable) void Server_LeaveGuild();
	UFUNCTION(Server, Reliable) void Server_PromoteNearest();
	UFUNCTION(Server, Reliable) void Server_DisbandGuild();

	// --- Queries ---
	UFUNCTION(BlueprintPure, Category = "MMO|Guild") bool IsInGuild() const { return GuildId.IsValid(); }
	UFUNCTION(BlueprintPure, Category = "MMO|Guild") FString GetGuildName() const { return GuildName; }
	UFUNCTION(BlueprintPure, Category = "MMO|Guild") EMMOGuildRank GetRank() const { return Rank; }
	UFUNCTION(BlueprintPure, Category = "MMO|Guild") bool HasPendingInvite() const { return !PendingGuildName.IsEmpty(); }
	UFUNCTION(BlueprintPure, Category = "MMO|Guild") FString GetPendingGuildName() const { return PendingGuildName; }
	FGuid GetGuildId() const { return GuildId; }

	/** Online members of this guild (same GuildId), including self. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Guild")
	TArray<AMMOPlayerCharacter*> GetGuildMembers() const;

	// --- Persistence ---
	void GetSnapshot(FGuid& OutId, FString& OutName, EMMOGuildRank& OutRank) const;
	void RestoreGuild(const FGuid& InId, const FString& InName, EMMOGuildRank InRank);

private:
	UPROPERTY(Replicated) FGuid GuildId;
	UPROPERTY(Replicated) FString GuildName;     // to everyone (nameplates)
	UPROPERTY(Replicated) EMMOGuildRank Rank = EMMOGuildRank::Member;
	UPROPERTY(Replicated) FString PendingGuildName; // owner only

	TWeakObjectPtr<AMMOPlayerCharacter> PendingInviter;
	FGuid PendingGuildId;

	AMMOPlayerCharacter* GetPlayer() const;
	void SetGuild(const FGuid& InId, const FString& InName, EMMOGuildRank InRank);
	bool CanInvite() const { return IsInGuild() && (Rank == EMMOGuildRank::Officer || Rank == EMMOGuildRank::Leader); }
};
