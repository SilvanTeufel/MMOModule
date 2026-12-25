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
};

/**
 * For spells with FMMOSpell::Orbs. The first use calls the missiles up and costs mana; they circle the caster until the
 * next use fires them, one shortly after the other: at the selected enemy, or without one straight ahead at whoever is
 * in the way. The server decides everything; the circle is worked out from the synchronised clock on every machine.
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

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orbs", meta = (Units = "cm")) float CircleRadius = 105.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orbs") float DegreesPerSecond = 150.f;
	/** Between two missiles when they are fired. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Orbs", meta = (Units = "s", ClampMin = "0.03")) float Interval = 0.11f;

	/** How many circle the player for this spell. */
	int32 Num(int32 Class, int32 Spell) const { return Orbs.Class == Class && Orbs.Spell == Spell ? Orbs.Count : 0; }
	UFUNCTION(BlueprintPure, Category = "Orbs") int32 GetCount() const { return Orbs.Count; }
	bool IsFiring() const { return FireTimer.IsValid(); }

	/** Server. */
	void Conjure(int32 Class, int32 Index, const FMMOSpell& Spell);
	void Fire(AActor* Target);
	void Clear();

	/** For tests: how many are drawn here. */
	int32 GetNumShown() const;

private:
	UPROPERTY(ReplicatedUsing = OnRep_Orbs) FMMOOrbs Orbs;
	UFUNCTION() void OnRep_Orbs(const FMMOOrbs& Before);
	void Change(const FMMOOrbs& New);
	void Shoot();

	UFUNCTION(NetMulticast, Unreliable) void Multicast_Conjure(uint8 Class, uint8 Spell);
	UFUNCTION(NetMulticast, Unreliable) void Multicast_Shot(uint8 Class, uint8 Spell, uint8 Index, bool bFirst, AActor* Target, FVector_NetQuantize To);

	FVector Place(int32 Index) const;
	/** The colour of the subclass, or none (alpha 0). */
	FLinearColor Tint(int32 Class) const;
	const FMMOSpell* BaseSpell(int32 Class, int32 Spell) const;
	void Build();
	void Drop();
	AMMOPlayerCharacter* GetPlayer() const;

	FTimerHandle FireTimer;
	TWeakObjectPtr<AActor> FireAt;
	bool bFirstShot = false;

	struct FPart { int32 Index = 0; FVector Scale = FVector::OneVector; FRotator Spin = FRotator::ZeroRotator; };
	TArray<FPart> Parts;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
	UPROPERTY(Transient) TObjectPtr<UPointLightComponent> Light;
	double BuiltAt = 0.0;
	/** Missiles from this one on have been seen leaving, whatever the replicated number still says. */
	int32 Gone = MAX_int32;
};
