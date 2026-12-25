// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Animation/MMOAnimInstance.h"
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

	/** What the caster's body does when the ability goes off. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	EMMOAction Action = EMMOAction::Shoot;

	/** Display name shown on the action bar / tooltips / cast bar. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, Category = "MMO|Ability")
	FText DisplayName;

	/** Collect alive hostile AUnitBase within Radius of Center (server-side world scan). */
	static void GatherHostilesInRadius(const UObject* WorldContext, const AActor* Caster,
		const FVector& Center, float Radius, TArray<AActor*>& OutTargets);

protected:
	/** The casting player, or nullptr if the avatar is not an MMO player. */
	AMMOPlayerCharacter* GetMMOCaster(const FGameplayAbilityActorInfo* ActorInfo) const;

	/** The caster's current tab target (may be null). */
	AActor* GetTargetActor(const FGameplayAbilityActorInfo* ActorInfo) const;

	/** True if Target is non-null, alive, and within MaxRange of Caster (0 range = unlimited). */
	static bool IsInRange(const AActor* Caster, const AActor* Target, float MaxRange);

	/** True if Target is an enemy of Caster (different, non-allied team) and has Health > 0. */
	static bool IsHostile(const AActor* Caster, const AActor* Target);

	/**
	 * Apply SignedAmount to Target via the EffectDamage path: negative = damage, positive = heal.
	 * Server-authoritative; no-op off authority or without a target ASC. Instigator is for credit.
	 */
	static void ApplyEffectDamage(AActor* Target, float SignedAmount, AActor* Instigator);

};
