// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/NetSerialization.h"
#include "Professions/MMOProfessionTypes.h"
#include "MMOProfessionComponent.generated.h"

class AMMOPlayerCharacter;
class AMMOResourceNode;

/**
 * The profession of a character, its materials and whatever it is working on. Materials are rows of the item table with
 * bMaterial; they stack here and take no room in the bag. All decisions are made on the server; others only learn what
 * somebody is doing, so that they see the axe swing.
 */
UCLASS(ClassGroup = (MMO))
class MMOMODULE_API UMMOProfessionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOProfessionComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	enum : int32 { MaxSkill = 100, MaxStack = 999, MaxAtOnce = 20 };
	/** One blow of axe or pickaxe, the length of the animation. */
	static constexpr float StrikeSeconds = 1.2f;
	/** Where in the animation the tool hits. */
	static constexpr float StrikeAt = 0.62f;

	/** FMMORecipe. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Professions") TObjectPtr<UDataTable> RecipeTable;
	/** Stands in front of whoever makes something. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Professions") TMap<EMMOWork, TObjectPtr<UStaticMesh>> Benches;
	/** Held in the right hand meanwhile. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Professions") TMap<EMMOWork, FMMOItemPart> Tools;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Professions") TMap<EMMOWork, TObjectPtr<class USoundBase>> StrikeSounds;
	/** When something is made or picked. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Professions") TObjectPtr<USoundBase> DoneSound;

	// ---- What there is
	EMMOProfession GetProfession() const { return Profession; }
	int32 GetSkill() const { return Skill; }
	const TArray<FMMOSupply>& GetMaterials() const { return Materials; }
	int32 GetMaterialCount(FName ItemId) const;
	/** Ids of the recipes of the own profession, easiest first. */
	TArray<FName> GetRecipes(EMMOProfession Of) const;
	const FMMORecipe* FindRecipe(FName Id) const;
	/** How often the materials suffice. */
	int32 CanMake(const FMMORecipe& Recipe) const;

	// ---- Server
	void AddMaterial(FName ItemId, int32 Count);
	bool TakeMaterial(FName ItemId, int32 Count);
	void Restore(EMMOProfession InProfession, int32 InSkill, const TArray<FMMOSupply>& InMaterials);
	/** Refuses with a notice. */
	bool StartGather(AMMOResourceNode* Node);
	bool StartCraft(FName Recipe, int32 Times);
	void StopWork();
	bool Learn(EMMOProfession New);
	/** What mobs of this level leave behind. */
	void RollMaterials(int32 MobLevel);
	void GainSkill(int32 Difficulty);

	UFUNCTION(Server, Reliable) void Server_Learn(EMMOProfession New);
	/** Gives the profession up. The skill is lost. */
	UFUNCTION(Server, Reliable) void Server_Forget();
	UFUNCTION(Server, Reliable) void Server_Craft(FName Recipe, int32 Times);
	UFUNCTION(Server, Reliable) void Server_Stop();
	/** A tree that is part of the scenery. */
	UFUNCTION(Server, Reliable) void Server_Fell(FVector_NetQuantize Where);
	UFUNCTION(Server, Reliable) void Server_SellMaterial(FName ItemId, int32 Count);

	// ---- What is going on
	bool IsWorking() const { return Work.Kind != EMMOWork::None; }
	const FMMOWorkState& GetWork() const { return Work; }
	float GetProgress() const;
	float GetSecondsLeft() const;
	FText GetWorkName() const;
	int32 GetTimesLeft() const { return TimesLeft; }
	/** The tree of the scenery one could fell from here, for the owner. Looked up a few times a second. */
	bool FindTree(FVector& Out);

	/** For the owner's log of loot: the newest entry last. */
	struct FGain { FName ItemId; int32 Count; double Time; };
	const TArray<FGain>& GetGains() const { return Gains; }
	UFUNCTION(Client, Reliable) void Client_Gained(FName ItemId, int32 Count);

private:
	UPROPERTY(Replicated) EMMOProfession Profession = EMMOProfession::None;
	UPROPERTY(Replicated) uint8 Skill = 0;
	UPROPERTY(Replicated) TArray<FMMOSupply> Materials;
	UPROPERTY(Replicated) uint8 TimesLeft = 0;
	UPROPERTY(ReplicatedUsing = OnRep_Work) FMMOWorkState Work;
	UFUNCTION() void OnRep_Work();

	UPROPERTY(Transient) TObjectPtr<class UStaticMeshComponent> Held;
	UPROPERTY(Transient) TObjectPtr<class UStaticMeshComponent> Bench;
	EMMOWork Shown = EMMOWork::None;
	float ShownEnd = 0.f;
	int32 StrikesShown = 0;
	FVector Place = FVector::ZeroVector;
	float LastHealth = 0.f;
	TArray<FGain> Gains;
	double TreeChecked = -10.0;
	bool bTree = false;
	FVector Tree = FVector::ZeroVector;

	AMMOPlayerCharacter* GetPlayer() const;
	float Now() const;
	bool IsFree(FText& Why) const;
	void Begin(EMMOWork Kind, AMMOResourceNode* Node, FName Recipe, float Seconds);
	void Finish();
	bool HasRoom(const FMMORecipe& Recipe, FText& Why) const;
};
