// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Mass/MMOPlayerLocomotionProcessor.h"
#include "Mass/MMOMovementFragments.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Settings/MMOModuleSettings.h"
#include "MMOLog.h"

#include "MassCommonFragments.h"
#include "MassActorSubsystem.h"
#include "MassExecutionContext.h"
#include "Mass/UnitMassTag.h"

#include "NavigationSystem.h"
#include "NavigationData.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace
{
	/** ENetMode is a plain enum, not a UENUM — UEnum::GetValueAsString cannot take it. */
	const TCHAR* NetModeToString(ENetMode Mode)
	{
		switch (Mode)
		{
		case NM_Standalone:      return TEXT("Standalone");
		case NM_DedicatedServer: return TEXT("DedicatedServer");
		case NM_ListenServer:    return TEXT("ListenServer");
		case NM_Client:          return TEXT("Client");
		default:                 return TEXT("Unknown");
		}
	}
}

namespace MMOWalls
{
	/** How far the search for solid things reaches. */
	constexpr float SearchRadius = 700.f;

	/**
	 * Against the simple shapes, as the navmesh and everybody else has it. The default of the engine is the visible
	 * triangles: a house is a thin hollow shell then, with gaps to slip into.
	 */
	const FCollisionQueryParams& Simple()
	{
		static const FCollisionQueryParams Params(SCENE_QUERY_STAT(MMOWalls), false);
		return Params;
	}

	bool Blocks(const UPrimitiveComponent* Component)
	{
		// The landscape is ground, never a wall; its height comes from the navmesh.
		static const UClass* Landscape = FindObject<UClass>(nullptr, TEXT("/Script/Landscape.LandscapeHeightfieldCollisionComponent"));
		return Component && Component->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block && !(Landscape && Component->IsA(Landscape));
	}

	/** Nothing solid anywhere near: no need to look again before the pawn has left that area. */
	bool IsClear(const UWorld& World, const FVector& At, float Reach, FMMOLocomotionFragment& Loco)
	{
		const double Moved = FVector::Dist(At, Loco.ClearCenter);
		if (Loco.ClearRadius > 0.f && Moved + Reach < Loco.ClearRadius) { return true; }
		if (Loco.ClearRadius == 0.f && Moved < 250.0) { return false; }
		TArray<FOverlapResult> Near;
		World.OverlapMultiByObjectType(Near, At, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(SearchRadius), Simple());
		Loco.ClearCenter = At;
		Loco.ClearRadius = Near.ContainsByPredicate([](const FOverlapResult& R) { return Blocks(R.GetComponent()); }) ? 0.f : SearchRadius;
		return Loco.ClearRadius > 0.f;
	}

	/** Moves along Delta (horizontal), slides along walls and never ends up deeper inside one. */
	FVector Move(const UWorld& World, const FVector& From, const FVector& Delta, const FMMOLocomotionParamsFragment& Params, FMMOLocomotionFragment& Loco)
	{
		if (IsClear(World, From, Params.HalfHeight + Params.Radius + Delta.Size2D(), Loco)) { return From + Delta; }

		// Raised by a step, so that kerbs and stairs do not count.
		const float StepHeight = UMMOModuleSettings::Get()->StepHeight;
		const FVector Raise(0.0, 0.0, 0.5 * StepHeight);
		const FCollisionShape Body = FCollisionShape::MakeCapsule(Params.Radius, FMath::Max(Params.Radius, Params.HalfHeight - 0.5f * StepHeight));
		FVector At = From, Rest = Delta, LastWall = FVector::ZeroVector;
		for (int32 i = 0; i < 3; ++i)
		{
			TArray<FHitResult> Hits;
			// A tiny sweep still reports what we are standing in.
			const FVector Reach = Rest.IsNearlyZero(0.01) ? FVector(0.0, 0.0, 0.1) : Rest;
			World.SweepMultiByObjectType(Hits, At + Raise, At + Raise + Reach, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), Body, Simple());
			FVector Out = FVector::ZeroVector, Wall = FVector::ZeroVector;
			float Time = 1.f;
			for (const FHitResult& Hit : Hits)
			{
				if (!Blocks(Hit.GetComponent()) || FMath::Abs(Hit.Normal.Z) > 0.7) { continue; }
				const FVector Away = Hit.Normal.GetSafeNormal2D();
				if (Hit.bStartPenetrating)
				{
					Out += Away * FMath::Min(Hit.PenetrationDepth + 0.2f, 12.f);
					Rest -= Away * FMath::Min(0.0, FVector::DotProduct(Rest, Away));
				}
				else if (Hit.Time < Time && FVector::DotProduct(Rest, Away) < -1e-4)
				{
					Time = Hit.Time;
					Wall = Away;
				}
			}
			At += Out;
			if (Wall.IsZero()) { return At + Rest; }
			const double Length = Rest.Size2D();
			At += Rest * FMath::Clamp(Time - 0.2 / FMath::Max(0.2, Length), 0.0, 1.0);
			Rest *= 1.0 - Time;
			Rest -= Wall * FVector::DotProduct(Rest, Wall);
			if (FVector::DotProduct(Rest, LastWall) < 0.0) { return At; } // a corner
			LastWall = Wall;
		}
		return At;
	}

	/**
	 * What the pawn stands on besides the ground: the top of a crate, a barrel, a wall. Looks from one step above the feet
	 * down to Reach below them. Narrower than the body, so that nobody hangs on an edge.
	 */
	bool FindTop(const UWorld& World, const FVector& At, float Reach, const FMMOLocomotionParamsFragment& Params, float& OutZ)
	{
		constexpr float Foot = 20.f;
		const float Step = UMMOModuleSettings::Get()->StepHeight;
		const FVector Feet = At - FVector(0.0, 0.0, Params.HalfHeight);
		TArray<FHitResult> Hits;
		World.SweepMultiByObjectType(Hits, Feet + FVector(0.0, 0.0, Step + Foot), Feet - FVector(0.0, 0.0, Reach - Foot), FQuat::Identity,
			FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(Foot), Simple());
		bool bFound = false;
		for (const FHitResult& Hit : Hits)
		{
			if (Hit.bStartPenetrating || Hit.ImpactNormal.Z < 0.7 || !Blocks(Hit.GetComponent())) { continue; }
			OutZ = bFound ? FMath::Max(OutZ, float(Hit.ImpactPoint.Z)) : float(Hit.ImpactPoint.Z);
			bFound = true;
		}
		return bFound;
	}
}

FVector UMMOPlayerLocomotionProcessor::Slide(const UWorld& World, const FVector& From, const FVector& Delta, float Radius, float HalfHeight, bool bToGround)
{
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(&World);
	const FVector Reach(60.0, 60.0, 250.0);
	FNavLocation Ground;
	if (!Nav || !Nav->ProjectPointToNavigation(From, Ground, Reach)) { return From; }
	FMMOLocomotionParamsFragment Params;
	Params.Radius = FMath::Max(10.f, Radius);
	Params.HalfHeight = FMath::Max(Params.Radius, HalfHeight);
	FMMOLocomotionFragment Loco;
	const double Above = bToGround ? HalfHeight : From.Z - Ground.Location.Z;
	const int32 Steps = FMath::Clamp(FMath::CeilToInt(Delta.Size2D() / 30.0), 1, 100);
	const FVector Step = FVector(Delta.X, Delta.Y, 0.0) / Steps;
	FVector At = From;
	double Floor = Ground.Location.Z;
	for (int32 i = 0; i < Steps; ++i)
	{
		FVector Next = MMOWalls::Move(World, At, Step, Params, Loco);
		// Neither off a cliff nor up one.
		if (!Nav->ProjectPointToNavigation(Next, Ground, Reach) || FMath::Abs(Ground.Location.Z - Floor) > 60.0) { break; }
		Floor = Ground.Location.Z;
		Next.Z = Floor + Above;
		At = Next;
	}
	return At;
}

namespace MMOLocomotionCVars
{
	static int32 Debug = 0;
	static FAutoConsoleVariableRef CVarDebug(
		TEXT("MMO.Loco.Debug"),
		Debug,
		TEXT("1 = log per-step player locomotion (position, grounded, steps consumed)."),
		ECVF_Cheat);

	// Bisection switches for the seq-incrementing-pawn drift (2026-07-17).
	static int32 Enable = 1;
	static FAutoConsoleVariableRef CVarEnable(
		TEXT("MMO.Loco.Enable"),
		Enable,
		TEXT("0 = processor does nothing. If a pawn still drifts, the source is external."),
		ECVF_Cheat);

	static int32 WriteActor = 1;
	static FAutoConsoleVariableRef CVarWriteActor(
		TEXT("MMO.Loco.WriteActor"),
		WriteActor,
		TEXT("0 = simulate but do NOT SetActorLocation. Isolates our write from external motion."),
		ECVF_Cheat);

	// Headless movement proof: inject synthetic input so a moving pawn can be verified without
	// key presses (the MCP harness cannot hold a key down).
	static float TestForward = 0.f;
	static FAutoConsoleVariableRef CVarTestForward(
		TEXT("MMO.Loco.TestForward"),
		TestForward,
		TEXT("Non-zero overrides every player entity's forward input to this value (-1..1)."),
		ECVF_Cheat);

	static int32 TestJump = 0;
	static FAutoConsoleVariableRef CVarTestJump(
		TEXT("MMO.Loco.TestJump"),
		TestJump,
		TEXT("1 = force the jump button for player entities (auto-resets to 0 after one read)."),
		ECVF_Cheat);
}

UMMOPlayerLocomotionProcessor::UMMOPlayerLocomotionProcessor()
	: EntityQuery(*this)
{
	// PostPhysics, after ActorTransformSyncProcessor: our entities are excluded from that
	// processor (FMassStateStopMovementTag), so nobody else writes their transform or pushes it
	// to the actor. We own both, which means we must run after the RTS sync rather than fight it
	// in the Movement group.
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::All);
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	ExecutionOrder.ExecuteAfter.Add(TEXT("ActorTransformSyncProcessor"));

	// Navigation queries and SetActorTransform are not thread-safe.
	bRequiresGameThreadExecution = true;
}

void UMMOPlayerLocomotionProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddTagRequirement<FMMOPlayerControlledTag>(EMassFragmentPresence::All);

	EntityQuery.AddRequirement<FMMOPlayerInputFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FMMOLocomotionFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMMOLocomotionParamsFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	// ReadWrite, not ReadOnly: we call SetActorLocation, and a const view hands back a
	// const AActor*.
	EntityQuery.AddRequirement<FMassActorFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassAgentCharacteristicsFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);

	// Dead players stop moving; the RTS death pipeline owns that tag already.
	EntityQuery.AddTagRequirement<FMassStateDeadTag>(EMassFragmentPresence::None);

	EntityQuery.RegisterWithProcessor(*this);
}

void UMMOPlayerLocomotionProcessor::SimulateStep(
	const FMMOPlayerInputFragment& Input,
	FMMOLocomotionFragment& Loco,
	const FMMOLocomotionParamsFragment& Params,
	FVector& InOutLocation,
	float StepSeconds,
	const UNavigationSystemV1* NavSys,
	const UObject* NavContext)
{
	// ---- Horizontal: direct, no acceleration ------------------------------------------
	// Snappy by choice. Every byte of carried state is a byte replay has to reproduce
	// exactly, so inertia stays out until reconciliation is proven (M2b).
	FVector2f In = Input.InputVector;
	const float InLen = In.Length();
	if (InLen > 1.f)
	{
		// A client sending a longer-than-unit vector would otherwise walk faster than everyone
		// else. Cheapest speed hack there is; clamp before it reaches the maths.
		In /= InLen;
	}

	float Speed = Params.WalkSpeed;
	if (Input.HasButton(EMMOInputButton::Sprint))      Speed = Params.SprintSpeed;
	else if (Input.HasButton(EMMOInputButton::Crouch) && !Params.bCanFly) Speed = Params.CrouchSpeed;
	if (In.Y < 0.f) { Speed = FMath::Min(Speed, Params.WalkSpeed) * 0.65f; } // walking backwards, never a sprint

	// Input is camera-relative: X = right, Y = forward.
	const FRotator YawOnly(0.f, Input.ViewYaw, 0.f);
	const FVector Forward = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::X);
	const FVector Right   = FRotationMatrix(YawOnly).GetUnitAxis(EAxis::Y);

	const FVector HorizontalVel = (Forward * In.Y + Right * In.X) * Speed;

	// Smooth desired velocity for the animation blend — the actual per-frame displacement/dt spikes
	// on multi-step frames (measured ~644 uu/s at WalkSpeed 400, making the character run not walk).
	Loco.DesiredHorizontalVel = FVector2f(HorizontalVel.X, HorizontalVel.Y);

	// Physical VR movement already happened to a real body — apply it, never predict it away.
	const FVector Delta = HorizontalVel * StepSeconds + FVector(Input.RoomscaleDelta);
	const UWorld* World = NavContext ? NavContext->GetWorld() : nullptr;
	FVector NewLocation = World && UMMOModuleSettings::Get()->bWallsBlock
		? MMOWalls::Move(*World, InOutLocation, Delta, Params, Loco) : InOutLocation + Delta;

	// ---- Ground height from the navmesh -----------------------------------------------
	// XY comes from the input and the walls alone — never gated on the navmesh. The
	// navmesh is used ONLY to sample ground height (Z), with LastGroundZ as fallback.
	//
	// Why XY must not depend on the projection succeeding: client and server have SEPARATE navmesh
	// instances (distinct in PIE, separately built in production). If one projects a point the
	// other refuses (async build state, float differences near a boundary), the two sides advance
	// XY differently for the SAME command and drift — measured 2026-07-17 as a steady ~50 uu lead
	// of client over server. Pure integration is bit-identical regardless of navmesh state, which
	// is the property reconciliation depends on.
	//
	// So the navmesh boundary is no wall. Walls are the static shapes both sides share (MMOWalls).
	// Take the HEIGHT only from the projection: ProjectPointToNavigation snaps to a polygon point
	// that is generally NOT the query point and is not idempotent, so writing its X/Y back walks
	// the entity across the mesh on its own (the +90 uu zero-input drift fixed earlier).
	float GroundZ = Loco.LastGroundZ;
	if (NavSys)
	{
		FNavLocation Projected;
		// From the air the ground is far below the usual reach.
		const FVector Extent = Params.NavProjectionExtent + FVector(0.f, 0.f, Params.bCanFly ? Params.MaxAltitude : 0.f);
		if (NavSys->ProjectPointToNavigation(NewLocation, Projected, Extent))
		{
			GroundZ = Projected.Location.Z;
			Loco.LastGroundZ = GroundZ;
			Loco.bGroundKnown = true;
		}
	}

	if (!Loco.bGroundKnown)
	{
		// Right after joining the navmesh may not be there yet; do not stand in the floor until it is.
		FHitResult Hit;
		if (World && World->LineTraceSingleByObjectType(Hit, NewLocation + FVector(0.f, 0.f, 200.f), NewLocation - FVector(0.f, 0.f, 2000.f),
			FCollisionObjectQueryParams(ECC_WorldStatic)))
		{
			GroundZ = Hit.Location.Z;
			Loco.LastGroundZ = GroundZ;
		}
	}

	// ---- Vertical: ballistic against the navmesh height --------------------------------

	if (Params.bCanFly)
	{
		// Roofs carry a flying mount. The navmesh does not know them.
		float FloorZ = GroundZ + Params.HalfHeight;
		TArray<FHitResult> Below;
		if (World && !Loco.bGrounded && Loco.ClearRadius <= 0.f)
		{
			World->LineTraceMultiByObjectType(Below, NewLocation, NewLocation - FVector(0.0, 0.0, Params.MaxAltitude), FCollisionObjectQueryParams(ECC_WorldStatic), MMOWalls::Simple());
			for (const FHitResult& Hit : Below)
			{
				if (MMOWalls::Blocks(Hit.GetComponent()) && !Hit.bStartPenetrating) { FloorZ = FMath::Max(FloorZ, float(Hit.Location.Z) + Params.HalfHeight); }
			}
		}
		// No momentum, so nothing has to be carried from step to step but the height itself.
		const float Lift = (Input.HasButton(EMMOInputButton::Jump) ? 1.f : 0.f) - (Input.HasButton(EMMOInputButton::Crouch) ? 1.f : 0.f);
		const float Height = Loco.bGrounded && Lift <= 0.f ? FloorZ : NewLocation.Z + Lift * Params.ClimbSpeed * StepSeconds;
		NewLocation.Z = FMath::Clamp(Height, FloorZ, FMath::Max(FloorZ, GroundZ + Params.HalfHeight + Params.MaxAltitude));
		Loco.bGrounded = NewLocation.Z <= FloorZ + 1.f;
		Loco.VelocityZ = 0.f;
		Loco.Mode = Loco.bGrounded ? EMMOLocomotionMode::Walking : EMMOLocomotionMode::Falling;
		InOutLocation = NewLocation;
		++Loco.StepCounter;
		return;
	}

	float FloorZ = GroundZ + Params.HalfHeight;
	const float StepHeight = UMMOModuleSettings::Get()->StepHeight;
	// Crates, barrels, low walls: only where something solid is near, and only for whoever moves or stands above the ground.
	const bool bMoves = !NewLocation.Equals(InOutLocation, 0.001), bAbove = NewLocation.Z > FloorZ + 1.f;
	if (World && Loco.ClearRadius == 0.f && UMMOModuleSettings::Get()->bWallsBlock && (bMoves || bAbove) && Loco.VelocityZ <= 0.f)
	{
		const float Reach = Loco.bGrounded ? StepHeight : 2.f - (Loco.VelocityZ + Params.GravityZ * StepSeconds) * StepSeconds;
		float Top = 0.f;
		if (MMOWalls::FindTop(*World, NewLocation, Reach, Params, Top)) { FloorZ = FMath::Max(FloorZ, Top + Params.HalfHeight); }
	}
	if (Loco.bGrounded && Loco.bGroundKnown && NewLocation.Z - FloorZ > StepHeight)
	{
		Loco.bGrounded = false; // over the edge
		Loco.VelocityZ = 0.f;
		Loco.Mode = EMMOLocomotionMode::Falling;
	}
	if (Loco.bGrounded && Input.HasButton(EMMOInputButton::Jump) && Params.JumpZVelocity > 0.f)
	{
		Loco.VelocityZ = Params.JumpZVelocity;
		Loco.bGrounded = false;
		Loco.Mode = EMMOLocomotionMode::Falling;
	}

	if (!Loco.bGrounded)
	{
		Loco.VelocityZ += Params.GravityZ * StepSeconds;
		NewLocation.Z += Loco.VelocityZ * StepSeconds;

		if (NewLocation.Z <= FloorZ)
		{
			// Pulls itself up over the edge. The picture follows a little slower.
			if (FloorZ - NewLocation.Z > 8.f) { Loco.Lag.Z -= FMath::Min(FloorZ - NewLocation.Z, StepHeight); }
			NewLocation.Z = FloorZ;
			Loco.VelocityZ = 0.f;
			Loco.bGrounded = true;
			Loco.Mode = EMMOLocomotionMode::Walking;
		}
	}
	else
	{
		// Walking: follow the navmesh height. Snapped, not interpolated — an interpolation
		// would carry hidden state across steps and break replay. Only the picture smooths a kerb.
		if (const float Rise = FloorZ - NewLocation.Z; FMath::Abs(Rise) > 8.f && FMath::Abs(Rise) <= StepHeight) { Loco.Lag.Z -= Rise; }
		NewLocation.Z = FloorZ;
	}

	InOutLocation = NewLocation;
	++Loco.StepCounter;
}

namespace
{
	/**
	 * Cosmetic body yaw: along the view, into the direction of a side step, and backwards without turning round. It does
	 * not touch the position, so it stays out of the reconciliation. Host, owner and server compute it from the same input.
	 */
	void TurnBody(FMMOLocomotionFragment& Loco, const FMMOPlayerInputFragment& Facing, float DeltaSeconds)
	{
		FVector2f Step = Facing.InputVector;
		if (Step.Y < 0.f) { Step = -Step; }
		const float Side = Step.IsNearlyZero(0.01f) ? 0.f : FMath::RadiansToDegrees(FMath::Atan2(Step.X, Step.Y));
		Loco.CurrentYaw = FMath::FixedTurn(Loco.CurrentYaw, Facing.ViewYaw + Side, 720.f * DeltaSeconds);
	}
}

void UMMOPlayerLocomotionProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!MMOLocomotionCVars::Enable)
	{
		return;
	}

	const UNavigationSystemV1* NavSys = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
	const float StepSeconds = FMath::Max(0.001f, UMMOModuleSettings::Get()->FixedStepSeconds);
	const float FrameDelta = Context.GetDeltaTimeSeconds();

	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Ctx)
	{
		const int32 Num = Ctx.GetNumEntities();

		const TConstArrayView<FMMOPlayerInputFragment> Inputs = Ctx.GetFragmentView<FMMOPlayerInputFragment>();
		const TArrayView<FMMOLocomotionFragment> Locos = Ctx.GetMutableFragmentView<FMMOLocomotionFragment>();
		const TConstArrayView<FMMOLocomotionParamsFragment> ParamsList = Ctx.GetFragmentView<FMMOLocomotionParamsFragment>();
		const TArrayView<FTransformFragment> Transforms = Ctx.GetMutableFragmentView<FTransformFragment>();
		const TArrayView<FMassAgentCharacteristicsFragment> Characteristics = Ctx.GetMutableFragmentView<FMassAgentCharacteristicsFragment>();
		const TArrayView<FMassActorFragment> Actors = Ctx.GetMutableFragmentView<FMassActorFragment>();

		for (int32 i = 0; i < Num; ++i)
		{
			FMMOLocomotionFragment& Loco = Locos[i];
			const FMMOLocomotionParamsFragment& Params = ParamsList[i];

			// Synthetic input for headless verification. Copies the real fragment, then
			// overrides — so it never persists into the actual input state.
			FMMOPlayerInputFragment EffectiveInput = Inputs[i];
			if (MMOLocomotionCVars::TestForward != 0.f)
			{
				EffectiveInput.InputVector = FVector2f(0.f, MMOLocomotionCVars::TestForward);
			}
			if (MMOLocomotionCVars::TestJump != 0)
			{
				EffectiveInput.Buttons |= static_cast<uint8>(EMMOInputButton::Jump);
			}

			AMMOPlayerCharacter* Character = Cast<AMMOPlayerCharacter>(Actors[i].GetMutable());

			// Dead body: freeze in place through the respawn. Zero the input so neither the server
			// replay nor the host/client accumulator advances it, and (server) drain any queued
			// pre-death commands so they cannot fire on respawn. RespawnAtPlayerStart does the move.
			if (Character && Character->IsMMODead())
			{
				EffectiveInput.InputVector = FVector2f::ZeroVector;
				EffectiveInput.Buttons = 0;
				if (Character->HasAuthority() && !Character->IsLocallyControlled())
				{
					FMMOInputCmd Discard;
					int32 DrainGuard = 0;
					bool bAny = false;
					while (DrainGuard++ < 256 && Character->DequeueServerCommand(Discard)) { bAny = true; }
					// Unacknowledged, they would pile up on the client until it lost track of where it is.
					if (bAny) { Character->PublishServerMove(Character->GetActorLocation(), 0.f, true, Character->GetLastProcessedSeq()); }
					continue;
				}
			}

			// Passengers do not move, they are moved (AMMOMount). Their commands still count as consumed.
			if (Character && Character->IsPassenger())
			{
				if (Character->HasAuthority() && !Character->IsLocallyControlled())
				{
					FMMOInputCmd Discard;
					int32 DrainGuard = 0;
					bool bAny = false;
					while (DrainGuard++ < 256 && Character->DequeueServerCommand(Discard)) { bAny = true; }
					if (bAny) { Character->PublishServerMove(Character->GetActorLocation(), 0.f, true, Character->GetLastProcessedSeq()); }
				}
				if (Character->HasAuthority())
				{
					// Other clients must know the seat's position, else a passenger who gets off appears where he got on.
					Transforms[i].GetMutableTransform().SetLocation(Character->GetActorLocation());
					if (Characteristics.Num() > 0) { Characteristics[i].PositionedTransform = Transforms[i].GetTransform(); }
				}
				continue;
			}

			if (Character && Character->IsRooted())
			{
				EffectiveInput.InputVector = FVector2f::ZeroVector; // the body does not turn into a step that is not taken
				if (Character->IsIncapacitated()) { EffectiveInput.ViewYaw = Loco.CurrentYaw; }
			}

			// Three roles:
			//   - Owning client (predict): run the accumulator, generate a command per frame,
			//     record it for reconciliation. bPredicting && !bAuthority.
			//   - Server, remote-owned pawn (replay): consume the client's command queue, one
			//     command = its StepCount steps. No accumulator — the client owns the step count.
			//   - Server, locally-owned pawn (host): run the accumulator and publish; it IS
			//     authority, no reconciliation.
			// A remote player's pawn on a client is none of these — skipped, eased in actor Tick.
			const bool bAuthority = Character ? Character->HasAuthority() : (World->GetNetMode() != NM_Client);
			const bool bPredicting = Character ? Character->IsPredictingPawn() : false;
			if (!bAuthority && !bPredicting)
			{
				continue;
			}

			// For the owned client pawn, the source of truth is the character's stored prediction,
			// NOT the fragment. The RTS entity plumbing (ActorToFragmentSync, the ~15 s registry
			// reconcile) still stomps the fragment transform occasionally; reading from the
			// character makes prediction immune — an external fragment reset is simply overwritten
			// next frame instead of teleporting the player.
			const bool bClientOwned = bPredicting && !bAuthority;
			FVector Location = (bClientOwned && Character && Character->HasClientPrediction())
				? Character->GetClientPredictedLocation()
				: Transforms[i].GetMutableTransform().GetLocation();
			// On the host other plugins now and then copy the actor, which trails a step, back into the entity.
			if (!bClientOwned && Character && Character->IsLocallyControlled() && Location.Equals(Loco.Shown, 0.01)) { Location = Loco.StepTo; }
			const FVector PreLocation = Location;
			bool bMoved = false;
			FMMOPlayerInputFragment Facing = EffectiveInput;
			uint16 AckSeq = 0; // set per-branch below

			if (bAuthority && Character && !Character->IsLocallyControlled())
			{
				// SERVER replaying a remote client's commands. Deterministic 1:1 with the client.
				FMMOInputCmd Cmd;
				int32 Guard = 0;
				bool bAny = false;
				while (Character->DequeueServerCommand(Cmd) && Guard++ < 256)
				{
					bAny = true;
					FMMOPlayerInputFragment StepInput;
					StepInput.InputVector = Cmd.GetInputVector();
					StepInput.ViewYaw = Cmd.ViewYaw;
					StepInput.Buttons = Cmd.Buttons;

					const int32 K = Cmd.StepCount; // already limited by DequeueServerCommand, may be 0
					for (int32 s = 0; s < K; ++s)
					{
						SimulateStep(StepInput, Loco, Params, Location, StepSeconds, NavSys, World);
					}
					bMoved = true;
					Facing = StepInput;
				}
				AckSeq = Character->GetLastProcessedSeq();

				if (MMOLocomotionCVars::Debug)
				{
					if (!bAny)
					{
						UE_LOG(LogMMOPrediction, Warning,
							TEXT("SERVER stall %s: lastProc=%u queued=%d frontSeq=%d"),
							*Character->GetName(), AckSeq, Character->DebugQueueNum(), Character->DebugQueueFrontSeq());
					}
					else
					{
						// What is the server actually simulating? in=(0,0) here while the client
						// moves = the commands arrive without their input.
						UE_LOG(LogMMOPrediction, Warning,
							TEXT("SERVER proc %s: lastProc=%u lastIn=(%.2f,%.2f) steps=%u locX=%.0f queued=%d"),
							*Character->GetName(), AckSeq, Cmd.InputX, Cmd.InputY,
							Cmd.StepCount, Location.X, Character->DebugQueueNum());
					}
				}
			}
			else
			{
				// ACCUMULATOR path: owning client (predict) or host (authority+local).
				Loco.StepAccumulator += FrameDelta;
				if (!Location.Equals(Loco.StepTo, 0.01))
				{
					// Somebody else moved us. A small correction is worked off, everything else is a teleport.
					const FVector Jump = Loco.StepTo - Location;
					Loco.Lag = Jump.SizeSquared() < FMath::Square(GlideDistance) ? (Loco.Lag + Jump).GetClampedToMaxSize(GlideDistance) : FVector::ZeroVector;
					Loco.StepFrom = Loco.StepTo = Location;
				}

				int32 Steps = 0;
				while (Loco.StepAccumulator >= StepSeconds && Steps < MaxStepsPerFrame)
				{
					Loco.StepFrom = Location;
					SimulateStep(EffectiveInput, Loco, Params, Location, StepSeconds, NavSys, World);
					Loco.StepAccumulator -= StepSeconds;
					++Steps;
				}
				if (Steps == MaxStepsPerFrame)
				{
					Loco.StepAccumulator = 0.f; // drop hitch backlog rather than teleport
				}
				Loco.StepTo = Location;
				Loco.Lag *= FMath::Exp(-10.f * FrameDelta);
				Loco.Shown = FMath::Lerp(Loco.StepFrom, Loco.StepTo, FMath::Clamp(double(Loco.StepAccumulator) / StepSeconds, 0.0, 1.0)) + Loco.Lag;
				if (Steps == 0 && Character && MMOLocomotionCVars::WriteActor)
				{
					// Faster than the simulation: only the picture moves on.
					TurnBody(Loco, EffectiveInput, FrameDelta);
					Character->SetActorLocationAndRotation(Loco.Shown, FRotator(0.f, Loco.CurrentYaw, 0.f), false, nullptr, ETeleportType::None);
				}

				if (Steps > 0)
				{
					bMoved = true;
					AckSeq = EffectiveInput.InputSeq;

					// Owning client: this frame is one command (Steps == its StepCount). Record it
					// and queue it for the server, which will replay the exact same count.
					if (bPredicting && !bAuthority && Character)
					{
						FMMOInputCmd Cmd;
						Cmd.SetInputVector(EffectiveInput.InputVector);
						Cmd.ViewYaw = EffectiveInput.ViewYaw;
						Cmd.Buttons = EffectiveInput.Buttons;
						// DENSE seq: one per generated command, not the per-frame fragment InputSeq.
						// The server processes these strictly in order and stalls on gaps, so the
						// numbering must be gap-free.
						Cmd.Seq = Character->NextClientCommandSeq();
						Cmd.StepCount = static_cast<uint8>(FMath::Min(Steps, 255));
						Character->RecordPredictedCommand(Cmd, Location);
					}
				}
			}

			if (!bMoved)
			{
				continue;
			}

			// Client-owned: the character now holds the authoritative-for-prediction position.
			if (bClientOwned && Character)
			{
				Character->SetClientPredictedLocation(Location);
			}

			Transforms[i].GetMutableTransform().SetLocation(Location);

			TurnBody(Loco, Facing, FrameDelta);
			Transforms[i].GetMutableTransform().SetRotation(FQuat(FRotator(0.f, Loco.CurrentYaw, 0.f)));
			if (Characteristics.Num() > 0)
			{
				// This, not the transform, is what the host sends to other clients. Its own movers keep it up to
				// date, but they do not run for players.
				Characteristics[i].PositionedTransform = Transforms[i].GetTransform();
			}

			if (MMOLocomotionCVars::WriteActor)
			{
				if (AActor* Actor = Actors[i].GetMutable())
				{
					const bool bGlides = Character && (bClientOwned || Character->IsLocallyControlled());
					Actor->SetActorLocationAndRotation(bGlides ? Loco.Shown : Location, FRotator(0.f, Loco.CurrentYaw, 0.f), false, nullptr, ETeleportType::None);
				}
			}

			// Feed the frame velocity into the (inert) movement component purely so a standard
			// locomotion AnimBP (which reads GetVelocity()) plays walk/idle. MOVE_None means the
			// component never integrates it — this is an animation signal, not motion.
			if (Character)
			{
				if (UCharacterMovementComponent* CMC = Character->GetCharacterMovement())
				{
					// Smooth desired velocity (not the multi-step frame delta) so the anim blend
					// reads a steady speed. Zeroed when not moving because DesiredHorizontalVel
					// holds the last non-zero command otherwise.
					const FVector2f Desired = (PreLocation.Equals(Location, 0.1f) && Loco.bGrounded)
						? FVector2f::ZeroVector
						: Loco.DesiredHorizontalVel;
					CMC->Velocity = FVector(Desired.X, Desired.Y, Loco.VelocityZ);
				}
			}

			// Server publishes authoritative state + ack for the owning client to reconcile.
			if (bAuthority && Character)
			{
				Character->PublishServerMove(Location, Loco.VelocityZ, Loco.bGrounded, AckSeq);
			}

			if (MMOLocomotionCVars::Debug)
			{
				UE_LOG(LogMMOPrediction, Log,
					TEXT("[%s] step=%u loc=%s ack=%u grounded=%d velZ=%.1f"),
					NetModeToString(World->GetNetMode()),
					Loco.StepCounter, *Location.ToCompactString(),
					AckSeq, Loco.bGrounded ? 1 : 0, Loco.VelocityZ);
			}
		}
	});

	// One-shot: a jump is an event, not a held state. Reset after the frame consumed it.
	if (MMOLocomotionCVars::TestJump != 0)
	{
		MMOLocomotionCVars::TestJump = 0;
	}
}
