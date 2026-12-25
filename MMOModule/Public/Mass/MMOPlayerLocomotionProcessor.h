// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassProcessor.h"
#include "MassEntityQuery.h"
#include "MMOPlayerLocomotionProcessor.generated.h"

/**
 * Fixed-step locomotion for player entities.
 *
 * This is the load-bearing piece of the architecture: player movement is Mass, not
 * CharacterMovement, and the same code runs on client and server so that reconciliation
 * (M2b) compares like with like.
 *
 * Fixed step is not a nicety. Reconciliation only works if both sides do the SAME arithmetic;
 * variable frame deltas guarantee divergence, so the accumulator here runs whole 16 ms steps
 * and carries the remainder. Everything a step needs must come from
 * FMMOPlayerInputFragment + FMMOLocomotionFragment, or replay cannot reproduce it.
 *
 * Ownership: entities carry FMassStateStopMovementTag, which excludes them from
 * UUnitApplyMassMovementProcessor and UActorTransformSyncProcessor. Nothing in RTSUnitTemplate
 * writes their transform, so this processor also has to push the actor itself — that is why it
 * runs in PostPhysics after ActorTransformSyncProcessor rather than in the Movement group.
 *
 * Collision model: navmesh projection only. No capsule sweep, no ground trace. See
 * FMMOLocomotionFragment for what that buys and what it costs.
 */
UCLASS()
class MMOMODULE_API UMMOPlayerLocomotionProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UMMOPlayerLocomotionProcessor();

	/**
	 * One whole fixed step for one entity. Must be pure w.r.t. its arguments — replay depends on
	 * it. Public because AMMOPlayerCharacter::ReconcileWithServer replays buffered inputs through
	 * the exact same code the processor runs; sharing the function is what makes the replay match.
	 */
	static void SimulateStep(
		const struct FMMOPlayerInputFragment& Input,
		struct FMMOLocomotionFragment& Loco,
		const struct FMMOLocomotionParamsFragment& Params,
		FVector& InOutLocation,
		float StepSeconds,
		const class UNavigationSystemV1* NavSys,
		const UObject* NavContext);

	/**
	 * Server: how far something gets that is pushed or dashes along the ground. Walls stop it, and so do cliffs.
	 * bToGround puts the result on the ground, else it keeps the height above it.
	 */
	static FVector Slide(const UWorld& World, const FVector& From, const FVector& Delta, float Radius, float HalfHeight, bool bToGround = false);

	/** A player who is moved by less than this glides there on the screen, everything else is a teleport. */
	static constexpr double GlideDistance = 1400.0;

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;

	/** Clamp so a hitch cannot spiral into a hundred catch-up steps in one frame. */
	static constexpr int32 MaxStepsPerFrame = 8;
};
