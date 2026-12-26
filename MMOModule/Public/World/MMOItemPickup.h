// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MMOItemPickup.generated.h"

class AMMOPlayerCharacter;
class UStaticMeshComponent;

/** An item lying in the world. The interact key puts it into the bag; the server decides who was first. */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOItemPickup : public AActor
{
	GENERATED_BODY()

public:
	AMMOItemPickup();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Row in the player's item table. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Pickup")
	FName ItemId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Replicated, Category = "Pickup", meta = (ClampMin = "1"))
	int32 Count = 1;

	/** Server: nobody else may take it for so long. */
	void Reserve(AMMOPlayerCharacter* For, float Seconds);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pickup", meta = (ClampMin = "50"))
	float InteractRadius = 250.f;

	/** Seconds until it lies there again. 0 = only once. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Pickup", meta = (ClampMin = "0"))
	float RespawnSeconds = 30.f;

	UFUNCTION(BlueprintPure, Category = "Pickup")
	bool IsAvailable() const { return !bTaken; }

	/** Server. False if it is gone, too far away, or the bag is full. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Pickup")
	bool Collect(AMMOPlayerCharacter* Player);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pickup")
	TObjectPtr<USceneComponent> Root;

	/** Turns and floats. Custom primitive data 0-2 carries the colour of the item's rarity. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Pickup")
	TObjectPtr<UStaticMeshComponent> Display;
	/** Middle of the shown mesh, relative to its origin. */
	FVector Middle = FVector::ZeroVector;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Taken)
	bool bTaken = false;

	UFUNCTION()
	void OnRep_Taken();

	void Restore();

	TWeakObjectPtr<AMMOPlayerCharacter> ReservedFor;
	double ReservedUntil = 0.0;
	bool bColoured = false;
	FTimerHandle RespawnTimer;
};
