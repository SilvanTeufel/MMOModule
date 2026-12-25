// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Classes/MMOClassTypes.h"
#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOClassComponent.generated.h"

class AMMOPlayerCharacter;

/**
 * The classes of a player: which one the weapon in the hands makes them, the talent points of every class, and the
 * spells as these talents have changed them.
 *
 * Every class has its own points, one per level and a few to begin with, so changing the weapon never costs anything.
 * The server spends and executes; the ranks go to the owner, who works out the same spells for the interface.
 */
UCLASS(ClassGroup = (MMO))
class MMOMODULE_API UMMOClassComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOClassComponent();

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Empty: the player has no classes, and the ability bar of the character applies. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MMO|Classes") TObjectPtr<UMMOClassSet> ClassSet;

	/** Points every class has at level 1. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MMO|Classes", meta = (ClampMin = "0")) int32 StartPoints = 3;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "MMO|Classes", meta = (ClampMin = "0")) int32 PointsPerLevel = 1;

	/** The class for what is in the hands, or null. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") UMMOClassData* GetCurrentClass() const { return GetClassData(GetCurrentIndex()); }
	int32 GetCurrentIndex() const;
	UMMOClassData* GetClassData(int32 Class) const;
	int32 NumClasses() const { return ClassSet ? ClassSet->Classes.Num() : 0; }

	/** With talents applied; null if there is none. */
	const FMMOSpell* GetSpell(int32 Class, int32 Spell) const;

	/** From a slot of the two bars to the number of a spell, for the subclass of the moment. */
	int32 IndexOfSlot(int32 Class, int32 Slot) const;

	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetRank(int32 Class, int32 Talent) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetSpent(int32 Class, int32 Branch = -1) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetFreePoints(int32 Class) const;
	/** Points left, rank left, and enough spent in the branch before. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") bool CanInvest(int32 Class, int32 Talent) const;
	/** The branch with the most points, or -1 while there are none. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetMainBranch(int32 Class) const;
	/** Server: whether any class has a subclass that others can see. */
	bool HasBranches() const { return MainBranches.ContainsByPredicate([](uint8 Branch) { return Branch != 0; }); }

	/** Server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Classes") bool Invest(int32 Class, int32 Talent);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Classes") void ResetClass(int32 Class);
	UFUNCTION(Server, Reliable) void Server_Invest(int32 Class, int32 Talent);
	UFUNCTION(Server, Reliable) void Server_ResetClass(int32 Class);

	/** For savegames: "Mage.Embers" -> rank. Unknown ones are dropped when loading, and nobody gets more than the points allow. */
	void Save(TMap<FName, int32>& Out) const;
	void Restore(const TMap<FName, int32>& In);

	static constexpr int32 MaxTalents = 24;

private:
	/** MaxTalents per class. */
	UPROPERTY(ReplicatedUsing = OnRep_Ranks) TArray<uint8> Ranks;
	/** What others may know of it: branch + 1 per class. */
	UPROPERTY(Replicated) TArray<uint8> MainBranches;
	UFUNCTION() void OnRep_Ranks();
	TConstArrayView<uint8> RanksOf(int32 Class) const;
	AMMOPlayerCharacter* GetPlayer() const;

	mutable TMap<int32, FMMOSpell> Resolved;
};
