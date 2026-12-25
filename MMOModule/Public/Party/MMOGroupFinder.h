// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOGroupFinder.generated.h"

class AMMOPlayerCharacter;
class UMMOClassData;

/** What somebody can do for a group. Comes from the class, and so from the weapon in the hands. */
UENUM(BlueprintType)
enum class EMMOGroupRole : uint8 { Damage, Tank, Healer };

/** One notice on the board. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOGroupEntry
{
	GENERATED_BODY()

	/** Player id of the leader. */
	UPROPERTY(BlueprintReadOnly, Category = "Group") int32 Id = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Group") FString Leader;
	/** What for: the Target of a dungeon portal, or one of UMMOGroupFinderComponent's own. */
	UPROPERTY(BlueprintReadOnly, Category = "Group") FName Goal;
	UPROPERTY(BlueprintReadOnly, Category = "Group") int32 Level = 1;
	/** Class index of every member, the leader first; 255 = none. */
	UPROPERTY(BlueprintReadOnly, Category = "Group") TArray<uint8> Classes;
};

/**
 * Looking for a group. Whoever leads one, or is alone, puts a notice on the board of an inn (an AMMOPortal of the kind
 * GroupBoard) and may then go on playing; others read it there and join with one click. The search does both: it joins
 * the group that needs somebody like this player most, or puts up a notice if there is none.
 */
UCLASS(ClassGroup = (MMO))
class MMOMODULE_API UMMOGroupFinderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOGroupFinderComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Goals besides the dungeons of the level. */
	static const FName Quests;
	static const FName Arena;
	static const FName Anything;
	/** Everything one can look for in this level, with the name to show. The same on every machine. */
	static TArray<TPair<FName, FText>> GetGoals(const UWorld* World);
	static EMMOGroupRole GetRole(const UMMOClassData* Class);

	/** All of these need a board nearby, except Withdraw. */
	UFUNCTION(Server, Reliable) void Server_Offer(FName Goal);
	UFUNCTION(Server, Reliable) void Server_Withdraw();
	UFUNCTION(Server, Reliable) void Server_Join(int32 Id);
	UFUNCTION(Server, Reliable) void Server_Search(FName Goal);
	/** The interface asks for the board while it is open. */
	UFUNCTION(Server, Unreliable) void Server_Read();

	/** The board as last read. */
	const TArray<FMMOGroupEntry>& GetEntries() const { return Entries; }
	/** What this player has a notice up for, or none. */
	FName GetOffer() const { return Offer; }

	/** Server. */
	bool PutUp(FName Goal, FText& OutWhy);
	bool Join(int32 Id, FText& OutWhy);
	bool Search(FName Goal, FText& OutWhy);
	TArray<FMMOGroupEntry> Collect() const;

private:
	UPROPERTY(Replicated) FName Offer;
	TArray<FMMOGroupEntry> Entries;

	UFUNCTION(Client, Reliable) void Client_Board(const TArray<FMMOGroupEntry>& Board);
	/** The notice still stands: a leader or somebody alone, with room left, and not in a dungeon or arena. */
	bool IsOpen() const;
	void Say(const FText& Why) const;
	AMMOPlayerCharacter* GetPlayer() const;
};
