// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Items/MMOItemTypes.h"
#include "MMOSupplyComponent.generated.h"

class AMMOPlayerCharacter;
struct FMMOSlotInfo;

/** Some pieces of one kind of food, drink or elixir. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOSupply
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Supply") FName ItemId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Supply") int32 Count = 0;
};

/**
 * Everything a player uses up. It fills the third bar: healing and mana potions first (the WeaponModule counts those),
 * then food, drinks and elixirs, which are rows of the item table with a FMMOConsumable. They stack and take no room in
 * the bag. Eating and drinking takes time: the character sits down, and whoever moves, acts or is hurt stops. A teleport
 * scroll is cast; it keeps the first place behind the potions, also when none is left.
 */
UCLASS(ClassGroup = (MMO))
class MMOMODULE_API UMMOSupplyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOSupplyComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** On the third bar. The potions come first. */
	enum : int32 { FirstSlot = 16, NumPotions = 2, MaxKinds = 6, MaxCount = 99 };

	/** Part of the full health or mana that one potion gives back. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies", meta = (ClampMin = "0", ClampMax = "1")) float PotionAmount = 0.4f;
	/** Until the next potion or elixir of any kind. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies", meta = (ClampMin = "0", Units = "s")) float PotionCooldown = 20.f;
	/** Heard by everybody near. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies") TObjectPtr<class USoundBase> PotionSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies") TObjectPtr<USoundBase> EatSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies") TObjectPtr<USoundBase> DrinkSound;

	/** Upper body: raises a flask to the mouth. None = only the glow. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies") TObjectPtr<class UAnimMontage> DrinkMontage;
	/** In the left hand meanwhile. Coloured by custom primitive data 0-2. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies") TObjectPtr<class UStaticMesh> FlaskMesh;
	/** On the bone hand_l. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies") FTransform FlaskOffset;
	/** The flask of a potion that is being drunk, or null. */
	class UStaticMeshComponent* GetFlask() const { return Flask; }

	/** Shown while a teleport scroll is read, at the place left behind and at the one arrived at. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Supplies") TObjectPtr<class UMMOAbilityVisual> TeleportVisual;

	int32 GetSlotCount() const { return NumPotions + Supplies.Num(); }
	/** Slot counts from FirstSlot, as in AMMOPlayerCharacter::ActivateAbilitySlot. */
	bool GetSlotInfo(int32 Slot, FMMOSlotInfo& Out) const;
	float GetCooldownRemaining(int32 Slot) const;
	/** What it does, line by line. */
	TArray<FText> DescribeSlot(int32 Slot) const;
	static TArray<FText> Describe(const FMMOConsumable& What);

	/** Server. */
	void UseSlot(int32 Slot);
	/** Server: false if there is no room for another kind. */
	bool Add(FName ItemId, int32 Count = 1);
	bool Take(FName ItemId, int32 Count);
	bool HasRoomFor(FName ItemId) const;
	int32 GetCount(FName ItemId) const;
	/** Slot of a kind on the bars, INDEX_NONE without it. */
	int32 FindSlot(FName ItemId) const;
	const TArray<FMMOSupply>& GetSupplies() const { return Supplies; }
	/** Server: from a saved game. */
	void Restore(const TArray<FMMOSupply>& In);

	/** Sitting with a meal. Known to everybody. */
	bool IsEating() const { return !Meal.IsNone(); }
	FName GetMeal() const { return Meal; }
	float GetMealProgress() const;
	float GetMealSecondsLeft() const { return IsEating() ? FMath::Max(0.f, MealEnd - Now()) : 0.f; }
	/** Server: the scroll has been read to its end. */
	void FinishCast();
	/** Server. */
	void StopMeal();

private:
	UPROPERTY(Replicated) TArray<FMMOSupply> Supplies;
	/** Server time. */
	UPROPERTY(Replicated) float PotionReady = 0.f;
	UPROPERTY(ReplicatedUsing = OnRep_Meal) FName Meal;
	UPROPERTY(Replicated) float MealStart = 0.f;
	UPROPERTY(Replicated) float MealEnd = 0.f;
	UFUNCTION() void OnRep_Meal();

	/** 0 = healing, 1 = mana, 2 = elixir. */
	UFUNCTION(NetMulticast, Unreliable) void Multicast_Drink(uint8 Which);
	UFUNCTION(NetMulticast, Unreliable) void Multicast_Read(float Seconds);
	UFUNCTION(NetMulticast, Unreliable) void Multicast_Teleport(FVector_NetQuantize From, FVector_NetQuantize To);

	/** Read at the moment, on the server. */
	FName Reading;
	bool IsScroll(FName ItemId) const;
	void ReadScroll(int32 Slot, const FMMOItemDef& Item);

	/** In the hand while eating. */
	UPROPERTY(Transient) TObjectPtr<class UStaticMeshComponent> Held;
	UPROPERTY(Transient) TObjectPtr<class UAudioComponent> MealSound;
	FVector MealPlace = FVector::ZeroVector;
	float LastHealth = 0.f, NextBite = 0.f;

	UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> Flask;
	FTimerHandle FlaskTimer;
	void DropFlask();

	AMMOPlayerCharacter* GetPlayer() const;
	float Now() const;
	void DrinkPotion(bool bHeal);
	void Restore(float Health, float Mana);
};
