// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Professions/MMOProfessionTypes.h"
#include "MMOResourceNode.generated.h"

class AMMOPlayerCharacter;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UStaticMeshComponent;

/** A tree of the scenery that can be felled: whole, and in two parts that meet at CutHeight. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOTreeKind
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tree") TSoftObjectPtr<UStaticMesh> Whole;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tree") TSoftObjectPtr<UStaticMesh> Stump;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tree") TSoftObjectPtr<UStaticMesh> Top;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tree", meta = (Units = "cm")) float CutHeight = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tree") FName ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Tree", meta = (ClampMin = "0", ClampMax = "100")) int32 Skill = 0;
};

/**
 * Something to gather: a tree, a vein of ore or a herb. A felled tree breaks at the cut, tips over away from whoever felled
 * it and leaves wood to pick up; ore and herbs go straight into the bag. Everything grows back.
 *
 * Trees of the scenery are instances of one mesh by the thousand. The first blow puts one of these actors in the place of
 * the instance, and when the tree has grown again the instance returns and the actor goes.
 */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOResourceNode : public AActor
{
	GENERATED_BODY()

public:
	AMMOResourceNode();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") EMMOWork Kind = EMMOWork::Herb;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") FText DisplayName;
	/** Row of the item table. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") FName ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (ClampMin = "1")) int32 MinCount = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (ClampMin = "1")) int32 MaxCount = 3;
	/** Now and then there is this as well. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") FName RareItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (ClampMin = "0", ClampMax = "1")) float RareChance = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (ClampMin = "0", ClampMax = "100")) int32 Skill = 0;
	/** Blows for trees and ore. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (ClampMin = "1", ClampMax = "20")) int32 Strikes = 4;
	/** For herbs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (ClampMin = "0.5", Units = "s")) float PickSeconds = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (ClampMin = "1", Units = "s")) float RespawnSeconds = 90.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (Units = "cm")) float InteractRadius = 230.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") TObjectPtr<UStaticMesh> WholeMesh;
	/** What stays: the stump, the bare rock. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") TObjectPtr<UStaticMesh> RestMesh;
	/** What falls, trees only. Its origin is the origin of the whole tree. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") TObjectPtr<UStaticMesh> TopMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource", meta = (Units = "cm")) float CutHeight = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") TSubclassOf<class AMMOItemPickup> PickupClass;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") TObjectPtr<class USoundBase> FallSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Resource") TObjectPtr<class USoundBase> CrashSound;
	/** Which trees of the scenery can be felled. Only read from the class in the project settings. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Resource") TArray<FMMOTreeKind> TreeKinds;

	bool IsGone() const { return bGone; }
	/** One at a time. */
	AMMOPlayerCharacter* GetWorker() const { return Worker.Get(); }
	void SetWorker(AMMOPlayerCharacter* Who);
	float GetWorkSeconds() const;
	/** Server: the work is done. */
	void Harvest(AMMOPlayerCharacter& By);
	/** Everywhere but on a dedicated server: a blow hits. */
	void ShowStrike(const FVector& From);

	/** The tree of the scenery next to a place. */
	static bool FindTree(const UWorld& World, const FVector& Near, float Reach, FTransform& Out, int32& OutKind);
	/** Server: takes the place of that tree. */
	static AMMOResourceNode* MakeTree(UWorld& World, const FTransform& Where, int32 Kind);

	/** For tests: how far the tree has tipped over, in degrees. */
	float GetFallAngle() const { return Angle; }

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Resource") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Resource") TObjectPtr<UStaticMeshComponent> Whole;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Resource") TObjectPtr<UStaticMeshComponent> Rest;
	/** Turns around the edge of the cut. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Resource") TObjectPtr<USceneComponent> Hinge;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Resource") TObjectPtr<UStaticMeshComponent> Top;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Gone) bool bGone = false;
	/** Direction of the fall in degrees. */
	UPROPERTY(Replicated) float FallYaw = 0.f;
	/** Server time. */
	UPROPERTY(Replicated) float GoneAt = 0.f;
	/** One of TreeKinds: stands in for a tree of the scenery. */
	UPROPERTY(ReplicatedUsing = OnRep_Tree) int8 TreeKind = INDEX_NONE;
	UFUNCTION() void OnRep_Gone();
	UFUNCTION() void OnRep_Tree();

	TWeakObjectPtr<AMMOPlayerCharacter> Worker;
	TWeakObjectPtr<UInstancedStaticMeshComponent> Scenery;
	int32 Instance = INDEX_NONE;
	FTransform InstanceAt;
	float Angle = 0.f, Speed = 0.f, Shake = 0.f, Grown = 1.f;
	bool bFalling = false, bCrashed = false;
	FVector ShakeAxis = FVector::ForwardVector;
	FTimerHandle RegrowTimer, LootTimer;

	void Regrow();
	void DropWood();
	void Refresh();
	void TakeInstance();
	void ReturnInstance();
	static const TArray<FMMOTreeKind>& Kinds();
};
