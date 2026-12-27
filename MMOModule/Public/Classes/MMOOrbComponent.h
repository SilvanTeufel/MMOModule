// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOOrbComponent.generated.h"

class AMMOPlayerCharacter;
class UPointLightComponent;
class UStaticMeshComponent;
struct FMMOSpell;

/** Missiles that circle a player, waiting to be fired. */
USTRUCT()
struct FMMOOrbs
{
	GENERATED_BODY()

	UPROPERTY() uint8 Class = 0;
	UPROPERTY() uint8 Spell = 0;
	UPROPERTY() uint8 Count = 0;
	/** How many there were: the places on the circle. */
	UPROPERTY() uint8 Places = 1;

	int32 Key() const { return Class * 100 + Spell; }
};

/**
 * For spells with FMMOSpell::Orbs. The first use calls the missiles up and costs mana; they circle the caster, and every
 * further use fires one of them: at the selected enemy, or without one straight ahead at whoever is in the way. The
 * missiles of several spells can circle at the same time, each spell on a ring of its own. The server decides
 * everything; the circles are worked out from the synchronised clock on every machine.
 */
UCLASS(ClassGroup = (MMO))
class MMOMODULE_API UMMOOrbComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOOrbComponent();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orbs", meta = (Units = "cm")) float CircleRadius = 95.f;
	/** From one spell to the next. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orbs", meta = (Units = "cm")) float RingDistance = 34.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orbs") float DegreesPerSecond = 150.f;
	/** At least so long between two missiles. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orbs", meta = (Units = "s", ClampMin = "0.03")) float Interval = 0.35f;
	/** Spells that circle at once; one more takes the place of the oldest. */
	static constexpr int32 MaxRings = 3;

	/** How many circle the player for this spell. */
	int32 Num(int32 Class, int32 Spell) const { const FMMOOrbs* Ring = Find(Class * 100 + Spell); return Ring ? Ring->Count : 0; }
	/** Of all spells together. */
	UFUNCTION(BlueprintPure, Category = "Orbs") int32 GetCount() const;

	/** Server. */
	void Conjure(int32 Class, int32 Index, const FMMOSpell& Spell);
	/** One missile. False if there is none. */
	bool Fire(int32 Class, int32 Spell, AActor* Target);
	void Clear();

	/** For tests: how many are drawn here. */
	int32 GetNumShown() const;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Rings) TArray<FMMOOrbs> Rings;
	UFUNCTION() void OnRep_Rings();
	const FMMOOrbs* Find(int32 Key) const { return Rings.FindByPredicate([Key](const FMMOOrbs& One) { return One.Key() == Key; }); }
	void Changed();

	UFUNCTION(NetMulticast, Unreliable) void Multicast_Conjure(uint8 Class, uint8 Spell);
	UFUNCTION(NetMulticast, Unreliable) void Multicast_Shot(uint8 Class, uint8 Spell, uint8 Index, AActor* Target, FVector_NetQuantize To);

	/** Where a missile is now. */
	FTransform Place(const FMMOOrbs& Ring, int32 Index) const;
	/** The colour of the subclass if the spell wants it, or none (alpha 0). */
	FLinearColor Tint(int32 Class, const FMMOSpell& Spell) const;
	const FMMOSpell* BaseSpell(int32 Class, int32 Spell) const;
	void Build(const FMMOOrbs& Ring);
	void Drop(int32 Key);
	void DropAll();
	AMMOPlayerCharacter* GetPlayer() const;

	/** What is drawn here of a ring. */
	struct FShown
	{
		int32 Count = 0;
		double BuiltAt = 0.0;
		/** Missiles from this one on have been seen leaving, whatever the replicated number still says. */
		int32 Gone = MAX_int32;
	};
	TMap<int32, FShown> Shown;
	struct FPart { int32 Key = 0, Index = 0; FVector Scale = FVector::OneVector; FRotator Turn = FRotator::ZeroRotator, Spin = FRotator::ZeroRotator; };
	TArray<FPart> Parts;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
};
