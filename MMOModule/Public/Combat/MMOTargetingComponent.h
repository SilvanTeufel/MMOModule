// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "MMOTargetingComponent.generated.h"

class AMMOPlayerCharacter;
class APlayerController;

/**
 * WoW-style tab targeting, client-side. Lives on the player controller.
 *
 * Cycling picks the nearest hostile in front of the camera, then each subsequent Tab (within a short
 * window) advances to the next-nearest, wrapping around — so repeated taps walk the enemy list. The
 * chosen actor is pushed to the server via AMMOPlayerCharacter::Server_SetTarget so server-side
 * abilities and the auto-attack act on the same target the player sees.
 *
 * Selection is purely local (a client decision); the replicated authority is the character's
 * CurrentTarget. Nothing here runs on a dedicated server.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOTargetingComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOTargetingComponent();

	/** Advance to the next hostile (nearest-first, wrapping). Called from the controller on Tab. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Targeting")
	void CycleTarget();

	/** Take exactly this one; null drops the target. */
	void SelectTarget(AActor* Target);

	/** Drop the current target. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Targeting")
	void ClearTarget();

	/** Max distance a hostile can be to become targetable. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Targeting")
	float MaxTargetRange = 5000.f;

	/**
	 * Only consider hostiles whose direction from the camera has at least this dot with the camera
	 * forward (≈ within a frontal cone). 1 = dead ahead, -1 = anywhere. ~0.1 ≈ front ~150° cone.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Targeting")
	float FrontalDot = 0.1f;

	/** Taps spaced closer than this keep walking the list; a later tap restarts from nearest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Targeting")
	float CycleResetSeconds = 3.0f;

private:
	APlayerController* GetPC() const;
	AMMOPlayerCharacter* GetOwnerCharacter() const;

	/** Gather + sort (nearest first) the currently valid hostiles. */
	void BuildCandidateList(TArray<AActor*>& OutCandidates) const;

	/** The actor last selected, so a fresh tap can advance past it even after the list rebuilds. */
	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> LastSelected;

	float LastCycleTime = -1000.f;
};
