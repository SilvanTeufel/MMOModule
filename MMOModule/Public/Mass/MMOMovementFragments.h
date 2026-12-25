// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MassEntityTypes.h"
#include "Core/MMOTypes.h"
#include "MMOMovementFragments.generated.h"

/**
 * Marks an entity whose locomotion this plugin owns.
 *
 * Entities carrying this are also given RTSUnitTemplate's FMassStateStopMovementTag, which its
 * own movement processors treat as an exclusion (UnitApplyMassMovementProcessor.cpp:69 and :112
 * both require it Absent, and ActorTransformSyncProcessor excludes it too). That tag is the
 * sanctioned "the RTS pipeline does not drive this entity" switch — we reuse it rather than
 * fighting for the transform.
 */
USTRUCT()
struct MMOMODULE_API FMMOPlayerControlledTag : public FMassTag
{
	GENERATED_BODY()
};

/**
 * One fixed-step slice of player intent.
 *
 * The client sends this, never a position. Everything here must be replay-stable: the
 * reconciler re-runs old steps out of the ring buffer, so any value that cannot be reproduced
 * from this struct alone is a source of permanent drift.
 */
USTRUCT()
struct MMOMODULE_API FMMOPlayerInputFragment : public FMassFragment
{
	GENERATED_BODY()

	/** Raw stick/WASD, -1..1. Server normalises before use — an oversized vector is a speed hack. */
	FVector2f InputVector = FVector2f::ZeroVector;

	/** Camera yaw the input is relative to. */
	float ViewYaw = 0.f;

	/** Monotonic. The server acks the last one it consumed; the client replays everything after. */
	uint16 InputSeq = 0;

	/** Bitfield of EMMOInputButton. */
	uint8 Buttons = 0;

	/**
	 * Physical HMD movement since the last step (VR only). This already happened in the real
	 * world, so the client applies it immediately and always wins — see architecture 6.7. The
	 * server clamps it against FMMOVRHeadsetProfile::MaxPhysicalSpeed.
	 */
	FVector3f RoomscaleDelta = FVector3f::ZeroVector;

	bool HasButton(EMMOInputButton B) const { return (Buttons & static_cast<uint8>(B)) != 0; }
};

/**
 * Locomotion state carried between fixed steps.
 *
 * Vertical motion is ballistic against the navmesh ground height — no capsule sweep, no line
 * trace. That is a deliberate scope choice (see architecture 5.5): navmesh projection is
 * deterministic and costs one query per step, where a sweep costs traces per entity per step
 * and has to stay bit-identical across client and server to avoid permanent drift.
 *
 * The consequence, stated plainly: walls come from the navmesh boundary, not real geometry, and
 * there is no jumping onto anything the navmesh does not cover.
 */
USTRUCT()
struct MMOMODULE_API FMMOLocomotionFragment : public FMassFragment
{
	GENERATED_BODY()

	float VelocityZ = 0.f;
	bool bGrounded = true;

	/** Ground height from the last successful navmesh projection. Fallback when a step misses. */
	float LastGroundZ = 0.f;

	/** LastGroundZ came from the navmesh at least once. */
	bool bGroundKnown = false;

	EMMOLocomotionMode Mode = EMMOLocomotionMode::Walking;

	/** Leftover time carried into the next frame's fixed-step loop. */
	float StepAccumulator = 0.f;

	/** Grows every consumed step. The reconciliation ack in M2b is keyed off this. */
	uint32 StepCounter = 0;

	/** Cosmetic body facing (degrees). Follows movement direction; not part of reconciliation. */
	float CurrentYaw = 0.f;

	/** Where the last two fixed steps ended. The body is shown between them, so it glides at any frame rate. */
	FVector StepFrom = FVector::ZeroVector;
	FVector StepTo = FVector::ZeroVector;
	/** What is left of a correction by the server; fades instead of jumping. */
	FVector Lag = FVector::ZeroVector;
	/** Last position given to the actor. */
	FVector Shown = FVector::ZeroVector;

	/** Around this point there is nothing solid within ClearRadius. Saves the wall check in the open. */
	FVector ClearCenter = FVector::ZeroVector;
	float ClearRadius = -1.f;

	/** Smooth desired horizontal velocity, for the animation blend (not the spiky frame delta). */
	FVector2f DesiredHorizontalVel = FVector2f::ZeroVector;
};

/**
 * Per-entity tuning. Const shared would be nicer, but the archetype hook (OnMassArchetypeBuilding)
 * hands us a fragment list, not shared values, so this rides along per entity.
 */
USTRUCT()
struct MMOMODULE_API FMMOLocomotionParamsFragment : public FMassFragment
{
	GENERATED_BODY()

	float WalkSpeed = 400.f;
	float SprintSpeed = 700.f;
	float CrouchSpeed = 200.f;

	/** Straight to target speed, no ramp. Fewer state bytes to reproduce during replay. */
	float JumpZVelocity = 450.f;
	float GravityZ = -980.f;

	/** Capsule half-height, so the entity sits on the navmesh rather than in it. */
	float HalfHeight = 88.f;

	/** Width of the body for walls. */
	float Radius = 34.f;

	/** How far off-mesh a projection may reach before the step is refused. */
	FVector NavProjectionExtent = FVector(80.f, 80.f, 250.f);

	/** On a flying mount: jump climbs, crouch sinks, neither hovers. */
	bool bCanFly = false;
	float ClimbSpeed = 0.f;
	float MaxAltitude = 0.f;
};
