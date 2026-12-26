// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GAS/GameplayAbilityBase.h"
#include "MMOGameplayAbility.generated.h"

class AMMOPlayerCharacter;
class AUnitBase;

/**
 * Base for MMOModule player abilities (keys 1..N).
 *
 * Derives RTSUnitTemplate's UGameplayAbilityBase for the cost/cooldown/mana plumbing, but the
 * activation logic is C++ here rather than in a Blueprint graph. Everything an MMO ability needs —
 * the caster, its currently tab-targeted actor, and the standard damage/heal application — lives on
 * this base so the concrete abilities stay tiny.
 *
 * Damage/heal go through RTSUnitTemplate's EffectDamage meta-attribute (an instant GameplayEffect):
 * a NEGATIVE magnitude damages, a POSITIVE one heals (see AttributeSetBase::PostGameplayEffectExecute).
 * That is the one damage path the whole RTS/Mass pipeline already reacts to, so mobs die, health bars
 * update, and the Mass death state fires without any extra wiring.
 */
UCLASS(Abstract)
class MMOMODULE_API UMMOGameplayAbility : public UGameplayAbilityBase
{
	GENERATED_BODY()

public:
	UMMOGameplayAbility();

	/** Cooldown gate handled locally (GAS cooldown GEs are heavier than this needs to be). Seconds. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	float CooldownSeconds = 1.0f;

	/** Cast time in seconds. 0 = instant. A cast shows a cast bar and its effect fires when it completes. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	float CastTime = 0.f;

	/** Whether activating this ability triggers (and is gated by) the global cooldown. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	bool bTriggersGCD = true;

	/** Montages for every kind of weapon, and all effects. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	TObjectPtr<class UMMOAbilityVisual> Visual;

	/** Shown on the action bar. Without one the interface draws Symbol. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	TObjectPtr<class UTexture2D> Icon;

	/** Index in the symbol sheet of the interface, see EMMOIcon. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	uint8 Symbol = 0;

	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	FLinearColor SymbolColor = FLinearColor::White;

	/** From the key press until the blow lands or the missile leaves the hand. Seconds. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	float HitDelay = 0.f;

	/** Speed of the missile in cm/s. The damage arrives with it. 0 = no missile. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	float FlightSpeed = 0.f;

	/** Whether the ability can be used right now, and if not, what to tell the player. Asked before anything is paid. */
	virtual bool CanUse(const AMMOPlayerCharacter& Caster, const AActor* Target, FText& OutWhy) const { return true; }

	/** Radius for effects that show the area. */
	virtual float GetEffectRadius() const { return 0.f; }

	/** Display name shown on the action bar / tooltips / cast bar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	FText DisplayName;

	/** Collect alive hostile AUnitBase within Radius of Center (server-side world scan). */
	static void GatherHostilesInRadius(const UObject* WorldContext, const AActor* Caster,
		const FVector& Center, float Radius, TArray<AActor*>& OutTargets);

	/** From Point to the edge of the body of Unit: who stands with one leg in the fire burns. */
	static double DistanceToBody(const FVector& Point, const AActor& Unit, double HalfHeight = 0.0);

	/**
	 * The first living enemy in this direction within Range, with a clear way to it. Generous like the hand of a good
	 * archer: a little beside is still a hit, and who looks down at the ground still hits who stands ahead. OutEnd is
	 * where a missile ends: at the enemy, at the first wall or the ground, or in the air at the end of its range.
	 */
	static AActor* FindInDirection(const AMMOPlayerCharacter& Caster, const FVector& Direction, float Range, FVector& OutEnd);

	/** The selected enemy if it is within Range. Otherwise whoever is that way, and without one where the camera looks. */
	static AActor* ResolveTarget(const AMMOPlayerCharacter& Caster, AActor* Selected, float Range, FVector& OutEnd);

	/** True if the body of Target reaches into MaxRange of Caster (0 range = unlimited). */
	static bool IsInRange(const AActor* Caster, const AActor* Target, float MaxRange);

	/** True if Target is an enemy of Caster (different, non-allied team) and has Health > 0. */
	static bool IsHostile(const AActor* Caster, const AActor* Target);

	/**
	 * Apply SignedAmount to Target via the EffectDamage path: negative = damage, positive = heal.
	 * Server-authoritative; no-op off authority or without a target ASC. Instigator is for credit.
	 */
	static void ApplyEffectDamage(AActor* Target, float SignedAmount, AActor* Instigator);

	/** Server: ApplyEffectDamage once the blow or missile has arrived, if the target is still hostile by then. */
	static void ApplyDamageAfter(AActor* Target, float Damage, AActor* Instigator, float Seconds);

protected:
	/** Server: tell everybody around what to show, and return after how many seconds it hits. */
	float Launch(AMMOPlayerCharacter& Caster, AActor* Target, const FVector& Location) const;

	/** The casting player, or nullptr if the avatar is not an MMO player. */
	AMMOPlayerCharacter* GetMMOCaster(const FGameplayAbilityActorInfo* ActorInfo) const;

	/** The caster's current tab target (may be null). */
	AActor* GetTargetActor(const FGameplayAbilityActorInfo* ActorInfo) const;
};
