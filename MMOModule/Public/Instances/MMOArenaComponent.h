// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOArenaComponent.generated.h"

class AMMOPlayerCharacter;

/** Record of a player in one size of fight. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOArenaRecord
{
	GENERATED_BODY()

	/** Elo. Two hundred points more win about three out of four fights. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena") int32 Rating = 1500;
	UPROPERTY(BlueprintReadOnly, Category = "Arena") int32 Wins = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Arena") int32 Losses = 0;
};

/** A player's ratings and place in the arena queue. Only the owner's client knows them. */
UCLASS()
class MMOMODULE_API UMMOArenaComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxTeamSize = 3;

	UMMOArenaComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Size 1 to 3; 0 = practice against a computer opponent. Must stand at an arena portal. */
	UFUNCTION(Server, Reliable) void Server_Join(int32 TeamSize);
	UFUNCTION(Server, Reliable) void Server_Leave();

	const FMMOArenaRecord& GetRecord(int32 TeamSize) const;
	/** 0 while not queued. */
	int32 GetQueuedSize() const { return QueuedSize; }
	float GetQueuedSeconds() const;
	int32 GetLastChange() const { return LastChange; }

	/** For persistence. */
	const TArray<FMMOArenaRecord>& GetRecords() const { return Records; }
	void SetRecords(const TArray<FMMOArenaRecord>& In);

private:
	friend class UMMOInstanceSubsystem;
	UPROPERTY(Replicated) TArray<FMMOArenaRecord> Records;
	UPROPERTY(Replicated) uint8 QueuedSize = 0;
	/** Server time. */
	UPROPERTY(Replicated) double QueuedSince = 0.0;
	UPROPERTY(Replicated) int32 LastChange = 0;
};
