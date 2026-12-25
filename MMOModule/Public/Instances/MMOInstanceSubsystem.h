// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Instances/MMOInstance.h"
#include "Subsystems/WorldSubsystem.h"
#include "MMOInstanceSubsystem.generated.h"

class AMMOArenaInstance;

/**
 * Server. Hands out the instances of the map and brings opponents together.
 *
 * Matching is by rating: two sides fit if their averages are close, and "close" grows with the time they wait. It
 * works among the players of this process. Opponents from several servers need a backend; Epic Online Services can
 * hold the ratings (stats) and the groups (lobbies), but has no matching by skill either.
 */
UCLASS()
class MMOMODULE_API UMMOInstanceSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UMMOInstanceSubsystem* Get(const UObject* Context);
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	void Register(AMMOInstance& Instance) { Instances.AddUnique(&Instance); }
	void Unregister(AMMOInstance& Instance) { Instances.Remove(&Instance); }
	const TArray<TWeakObjectPtr<AMMOInstance>>& GetInstances() const { return Instances; }

	/** Into the copy of the player's party, or a new one. */
	bool EnterDungeon(AMMOPlayerCharacter& Player, FName Kind, FText& OutWhy);

	/** A party leader brings the party along, if it is not larger than a team. */
	bool JoinQueue(AMMOPlayerCharacter& Player, int32 TeamSize, FText& OutWhy);
	void LeaveQueue(AMMOPlayerCharacter& Player);
	bool StartPractice(AMMOPlayerCharacter& Player, FText& OutWhy);

	/** After a rated fight. */
	static void Rate(const TArray<TWeakObjectPtr<AMMOPlayerCharacter>>& A, const TArray<TWeakObjectPtr<AMMOPlayerCharacter>>& B, int32 TeamSize, int32 Winner);

	/** One group in the queue. Public for tests, like the pure matching below. */
	struct FEntry
	{
		TArray<TWeakObjectPtr<AMMOPlayerCharacter>> Players;
		int32 Num = 1;
		int32 TeamSize = 1;
		float Rating = 1500.f;
		float Waited = 0.f;
	};
	/** Finds two full teams, the one who has waited longest first. Indices into Queue. */
	static bool FindMatch(const TArray<FEntry>& Queue, int32 TeamSize, TArray<int32>& OutA, TArray<int32>& OutB);

private:
	AMMOInstance* FindFree(FName Kind) const;
	AMMOArenaInstance* FindFreeArena() const;
	bool CanQueue(const AMMOPlayerCharacter& Player, FText& OutWhy) const;

	TArray<TWeakObjectPtr<AMMOInstance>> Instances;
	TArray<FEntry> Queue;
	float SinceMatch = 0.f;
};
