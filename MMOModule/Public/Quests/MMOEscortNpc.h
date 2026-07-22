// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MMOEscortNpc.generated.h"

class UStaticMeshComponent;
class AMMOPlayerCharacter;
class UMMOQuestComponent;

/**
 * A lightweight escort target. Spawned by the quest component when an Escort quest is accepted; it trails
 * the player (simple server-side steering, replicated position) and reports arrival when it reaches the
 * quest's destination. Deliberately NOT a Mass/RTS unit — an escort needs only "follow + arrive + can die",
 * and a self-contained actor keeps it entirely inside MMOModule with no RTS coupling.
 */
UCLASS()
class MMOMODULE_API AMMOEscortNpc : public AActor
{
	GENERATED_BODY()

public:
	AMMOEscortNpc();

	virtual void Tick(float DeltaSeconds) override;

	/** Server: start trailing Leader toward Destination for the given quest. */
	void BeginEscort(AMMOPlayerCharacter* InLeader, UMMOQuestComponent* InOwner, FName InQuestId, const FVector& InDestination);

	/** Damage the escort; reaching 0 health fails the quest (server). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Escort")
	void ApplyEscortDamage(float Amount);

	UFUNCTION(BlueprintPure, Category = "MMO|Escort") FName GetQuestId() const { return QuestId; }
	UFUNCTION(BlueprintPure, Category = "MMO|Escort") FVector GetDestination() const { return Destination; }
	UFUNCTION(BlueprintPure, Category = "MMO|Escort") bool HasArrived() const { return bArrived; }

	// --- Tunables ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Escort") float FollowDistance = 350.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Escort") float MoveSpeed = 320.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Escort") float ArriveRadius = 500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Escort") float MaxHealth = 100.f;

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Escort", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> Body;

	TWeakObjectPtr<AMMOPlayerCharacter> Leader;
	TWeakObjectPtr<UMMOQuestComponent> Owner;
	FName QuestId;
	FVector Destination = FVector::ZeroVector;
	float Health = 100.f;
	bool bArrived = false;
	bool bActive = false;
};
