// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MMONetTypes.generated.h"

/** Where somebody looks, relative to the body. Three degrees are close enough for a head. */
USTRUCT()
struct FMMOLook
{
	GENERATED_BODY()

	UPROPERTY() int8 Yaw = 0;
	UPROPERTY() int8 Pitch = 0;

	static FMMOLook Pack(const FRotator& R)
	{
		FMMOLook L;
		L.Yaw = int8(FMath::Clamp(FMath::RoundToInt32(FRotator::NormalizeAxis(R.Yaw) / 3.0), -60, 60));
		L.Pitch = int8(FMath::Clamp(FMath::RoundToInt32(FRotator::NormalizeAxis(R.Pitch) / 3.0), -30, 30));
		return L;
	}
	FRotator Unpack() const { return FRotator(Pitch * 3.0, Yaw * 3.0, 0.0); }
	bool operator==(const FMMOLook& O) const { return Yaw == O.Yaw && Pitch == O.Pitch; }
};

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
