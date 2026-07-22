// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MMONetTypes.generated.h"

/**
 * One input step, client -> server.
 *
 * The client sends intent, never a position (see architecture 5.4). Compact and unreliable:
 * a lost step just means the server holds the previous input for that tick, and reconciliation
 * corrects the small divergence. Everything here must be replay-stable.
 */
USTRUCT()
struct MMOMODULE_API FMMOInputCmd
{
	GENERATED_BODY()

	// Two explicit floats, NOT FVector2f. The core math vector types do not reflect their
	// components as UPROPERTY, so a generic RPC struct cannot serialize them — the value arrived
	// as (0,0) on the server while the client moved (traced 2026-07-17: lastIn=(0,0)). Plain
	// scalar UPROPERTYs serialize reliably.
	UPROPERTY() float InputX = 0.f;
	UPROPERTY() float InputY = 0.f;
	UPROPERTY() float ViewYaw = 0.f;
	UPROPERTY() uint16 Seq = 0;
	UPROPERTY() uint8 Buttons = 0;

	FVector2f GetInputVector() const { return FVector2f(InputX, InputY); }
	void SetInputVector(const FVector2f& V) { InputX = V.X; InputY = V.Y; }

	/**
	 * How many fixed steps this command represents.
	 *
	 * This is what makes prediction match across machines. Frames run a variable number of fixed
	 * steps, so a per-frame seq alone is ambiguous — client and server would simulate a different
	 * step count for the same seq and drift. The client is authoritative over the step count: the
	 * server replays EXACTLY this many steps for this input, never its own accumulator. So "the
	 * position after command N" is identical on both sides (proven-deterministic step × identical
	 * count).
	 */
	UPROPERTY() uint8 StepCount = 0;
};

/**
 * Server authoritative move state, replicated to everyone.
 *
 * The owning client reconciles its prediction against this; other clients interpolate toward it.
 * LastProcessedSeq is the ack — the last input the server actually consumed — which is what the
 * owner's replay keys off.
 */
USTRUCT()
struct MMOMODULE_API FMMOMoveState
{
	GENERATED_BODY()

	UPROPERTY() FVector_NetQuantize100 Location = FVector::ZeroVector;
	UPROPERTY() float VelocityZ = 0.f;
	UPROPERTY() uint16 LastProcessedSeq = 0;
	UPROPERTY() uint8 bGrounded = 1;
};
