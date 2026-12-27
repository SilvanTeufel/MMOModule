// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOThreatComponent.generated.h"

class AMMOPlayerCharacter;
class AUnitBase;

/**
 * Server: whom a mob is angry at, and how much. The host's units only fight what they see, so whoever shot from far
 * away was ignored, and in a group everybody was attacked at random. Damage, healing and taunts are counted here, and
 * the mob is sent after the one at the top with the host's own order to focus a target. AMMOMobSpawner::SpawnMob adds
 * this component.
 */
UCLASS()
class MMOMODULE_API UMMOThreatComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	/** Others of the same team this near join in when the mob is attacked. 0 = everybody for himself. */
	float HelpRadius = 600.f;

	struct FEntry { TWeakObjectPtr<AMMOPlayerCharacter> Player; float Threat = 0.f; };

	static UMMOThreatComponent* Find(const AActor* Unit);

	/** Amount counts like damage. bCalls: mobs around it come to help. */
	void Add(AMMOPlayerCharacter* Player, float Amount, bool bCalls = true);
	/** To the top of the list, as a taunt does. */
	void Taunt(AMMOPlayerCharacter* Player);
	/** Healing makes everybody angry who is after the healed one: half of it, shared among them. */
	static void NoteHealing(AMMOPlayerCharacter* Healer, const AUnitBase* Healed, float Amount);
	/** Forgets everything: it runs home. */
	void Clear();
	/** Again after something else has taken its target away. */
	void Steer();

	/** The angriest first. */
	const TArray<FEntry>& GetList() const { return List; }
	AMMOPlayerCharacter* GetVictim() const { return Victim.Get(); }
	float GetThreat(const AMMOPlayerCharacter* Player) const;
	bool IsEmpty() const { return List.IsEmpty(); }

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	AUnitBase* GetUnit() const;
	void Check();
	void CallHelp(AMMOPlayerCharacter& Player);

	TArray<FEntry> List;
	TWeakObjectPtr<AMMOPlayerCharacter> Victim;
	double CalledAt = -100.0;
	FTimerHandle Timer;
};
