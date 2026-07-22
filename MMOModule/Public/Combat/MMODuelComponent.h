// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMODuelComponent.generated.h"

class AMMOPlayerCharacter;

DECLARE_MULTICAST_DELEGATE_OneParam(FMMOOnDuelWon, AMMOPlayerCharacter* /*Winner*/);

/**
 * 1v1 duels between players. A challenge works like a party invite (proximity + accept); on accept both
 * are healed and marked as each other's Opponent. Duel opponents count as hostile to each other in the
 * ability system (even though players share a team), so normal abilities/auto-attack apply. A server tick
 * ends the duel when a duelist drops below DuelEndThreshold of max health (or dies, or leashes out) — the
 * other wins, both are healed to full, and nobody actually dies to the RTS death pipeline.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMODuelComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMODuelComponent();

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Health fraction at which a duelist is considered defeated (never reaches real death). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Duel") float DuelEndThreshold = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Duel") float ChallengeRange = 2500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Duel") float LeashRange = 5000.f;

	// --- Server API ---
	UFUNCTION(BlueprintCallable, Category = "MMO|Duel") bool ChallengeNearest();
	UFUNCTION(BlueprintCallable, Category = "MMO|Duel") bool AcceptChallenge();
	UFUNCTION(BlueprintCallable, Category = "MMO|Duel") void DeclineChallenge();
	UFUNCTION(BlueprintCallable, Category = "MMO|Duel") void ForfeitDuel();

	UFUNCTION(Server, Reliable) void Server_ChallengeNearest();
	UFUNCTION(Server, Reliable) void Server_AcceptChallenge();
	UFUNCTION(Server, Reliable) void Server_DeclineChallenge();
	UFUNCTION(Server, Reliable) void Server_ForfeitDuel();

	// --- Queries ---
	UFUNCTION(BlueprintPure, Category = "MMO|Duel") bool IsDueling() const { return Opponent != nullptr; }
	UFUNCTION(BlueprintPure, Category = "MMO|Duel") AMMOPlayerCharacter* GetOpponent() const { return Opponent; }
	UFUNCTION(BlueprintPure, Category = "MMO|Duel") bool HasPendingChallenge() const { return !PendingChallengerName.IsEmpty(); }
	UFUNCTION(BlueprintPure, Category = "MMO|Duel") FString GetPendingChallengerName() const { return PendingChallengerName; }
	/** Last result banner for the HUD (e.g. "Du hast X besiegt!"), cleared after DuelResultShowTime. */
	UFUNCTION(BlueprintPure, Category = "MMO|Duel") FString GetLastResult() const { return LastResult; }

	/** Fires on the server when this character wins a duel (achievements listen). */
	FMMOOnDuelWon OnDuelWon;

private:
	/** The current duel opponent (replicated so both HUDs show the banner), null = not dueling. */
	UPROPERTY(Replicated) TObjectPtr<AMMOPlayerCharacter> Opponent;

	UPROPERTY(Replicated) FString PendingChallengerName;
	UPROPERTY(Replicated) FString LastResult;

	/** Server-only pending challenger. */
	TWeakObjectPtr<AMMOPlayerCharacter> PendingChallenger;

	float ResultClearTimer = 0.f;

	AMMOPlayerCharacter* GetPlayer() const;
	void StartDuelWith(AMMOPlayerCharacter* Other);
	/** End the duel; Winner may be null for a draw/cancel. Heals both, clears state, sets banners. */
	void EndDuel(AMMOPlayerCharacter* Winner);
	static float HealthFraction(const AMMOPlayerCharacter* P);
};
