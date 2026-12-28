// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Classes/MMOClassTypes.h"
#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOClassComponent.generated.h"

class AMMOPlayerCharacter;

/**
 * The classes of a player: which one they are, the talent points of every class, and the spells as these talents have
 * changed them.
 *
 * The class is chosen when the character is created and stays, see ChooseClass: weapons of other classes cannot be
 * equipped then. Only where nothing is saved, as in tests, the weapon in the hands decides; see SettleClass.
 *
 * The subclass can be changed at any time outside of a fight, see ChooseBranch. Every subclass keeps its own
 * distribution of the points, so changing it never costs anything.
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
	/** By UMMOClassData::Id, or INDEX_NONE. */
	int32 FindClass(FName Id) const;
	/** Chosen at creation. None: the weapon decides. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") FName GetChosenClass() const { return ChosenClass; }
	/** Server. Unknown ids count as None. */
	void ChooseClass(FName Id);
	/** Server: characters from before there was a choice keep the class they have at this moment. */
	void SettleClass();
	/** Whether this character may hold such a weapon. */
	bool AllowsWeapon(EMMOWeaponStyle Style) const;
	UMMOClassData* GetClassData(int32 Class) const;
	int32 NumClasses() const { return ClassSet ? ClassSet->Classes.Num() : 0; }

	/** With talents applied; null if there is none. */
	const FMMOSpell* GetSpell(int32 Class, int32 Spell) const;

	/** From a slot of the two bars to the number of a spell, for the subclass of the moment. */
	int32 IndexOfSlot(int32 Class, int32 Slot) const;
	/** Class and spell behind a slot of the bars. The abilities of the race are those of a class numbered NumClasses(). */
	bool FindSlot(int32 Slot, int32& OutClass, int32& OutSpell) const;

	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetRank(int32 Class, int32 Talent) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetSpent(int32 Class, int32 Branch = -1) const;
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetFreePoints(int32 Class) const;
	/** Whether this talent leads far enough to open one that requires it. */
	bool LeadsTo(int32 Class, int32 Talent, const FMMOClassTalent& Next) const;
	/** Whether a way through the tree has reached this talent. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") bool IsOpen(int32 Class, int32 Talent) const;
	/** Points left, rank left, and the talent is open. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") bool CanInvest(int32 Class, int32 Talent) const;
	/** The chosen subclass; without a choice the branch with the most points, or -1 while there are none. */
	UFUNCTION(BlueprintPure, Category = "MMO|Classes") int32 GetMainBranch(int32 Class) const;
	/** Server: whether any class has a subclass that others can see. */
	bool HasBranches() const { return MainBranches.ContainsByPredicate([](uint8 Branch) { return Branch != 0; }); }

	/** Server. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Classes") bool Invest(int32 Class, int32 Talent);
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Classes") void ResetClass(int32 Class);
	/** Server. The points of the subclass before are remembered, those of the new one come back. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "MMO|Classes") bool ChooseBranch(int32 Class, int32 Branch);
	/** Whether the owner picked this subclass, or it only follows from the points. */
	bool IsBranchChosen(int32 Class) const { return ChosenBranches.IsValidIndex(Class) && ChosenBranches[Class] != 0; }
	UFUNCTION(Server, Reliable) void Server_ChooseBranch(int32 Class, int32 Branch);
	UFUNCTION(Server, Reliable) void Server_Invest(int32 Class, int32 Talent);
	UFUNCTION(Server, Reliable) void Server_ResetClass(int32 Class);

	/** For savegames: "Mage.Embers" -> rank, "Mage.#" -> chosen subclass + 1, "Mage#1.Embers" -> rank while that subclass is not active. Unknown ones are dropped when loading, and nobody gets more than the points allow. */
	void Save(TMap<FName, int32>& Out) const;
	void Restore(const TMap<FName, int32>& In);

	static constexpr int32 MaxTalents = 48;

private:
	/** MaxTalents per class. */
	UPROPERTY(ReplicatedUsing = OnRep_Ranks) TArray<uint8> Ranks;
	UPROPERTY(Replicated) FName ChosenClass;
	/** Branch + 1 per class, 0 = not chosen. */
	UPROPERTY(ReplicatedUsing = OnRep_Ranks) TArray<uint8> ChosenBranches;
	/** Server: the ranks of subclasses that are not active, by class * MaxBranches + branch. */
	TMap<int32, TArray<uint8>> Resting;
	/** What others may know of it: branch + 1 per class. */
	UPROPERTY(Replicated) TArray<uint8> MainBranches;
	UFUNCTION() void OnRep_Ranks();
	TConstArrayView<uint8> RanksOf(int32 Class) const;
	void SetRanks(int32 Class, TConstArrayView<uint8> To);
	AMMOPlayerCharacter* GetPlayer() const;

	mutable TMap<int32, FMMOSpell> Resolved;
};
