// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MMOVRPoseState.generated.h"

/**
 * A VR player's head and hands, compressed for the wire.
 *
 * Replicated to everyone, not just the owner: VR is an equal-footing mode, so flat players have
 * to see a VR player's actual arms rather than a canned animation.
 *
 * Packing follows FUnitReplicationItem's example — RTSUnitTemplate quantises yaw to 16 bits and
 * stuffs enums into bitfields rather than shipping floats. Same discipline here: ~26 bytes,
 * sent unreliable at ~15 Hz, and only while the sender is actually in VR. With 250 players in a
 * zone, of whom perhaps 20 are in VR and 8 are relevant, that is a few KB/s per connection.
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOVRPoseState
{
	GENERATED_BODY()

	UPROPERTY() FVector_NetQuantize10 HeadLocation = FVector::ZeroVector;
	UPROPERTY() FVector_NetQuantize10 LeftHandLocation = FVector::ZeroVector;
	UPROPERTY() FVector_NetQuantize10 RightHandLocation = FVector::ZeroVector;

	/** Pitch/Yaw/Roll, 10 bits each (~0.35 deg). Use Pack/UnpackRotator. */
	UPROPERTY() uint32 PackedHeadRot = 0;
	UPROPERTY() uint32 PackedLeftHandRot = 0;
	UPROPERTY() uint32 PackedRightHandRot = 0;

	/** 4 fingers x 2 hands x 2 bits. Curls are coarse; nobody reads fingers at 10 m. */
	UPROPERTY() uint16 FingerCurls = 0;

	static uint32 PackRotator(const FRotator& R)
	{
		const uint32 P = static_cast<uint32>(FRotator::ClampAxis(R.Pitch) * 1024.f / 360.f) & 0x3FF;
		const uint32 Y = static_cast<uint32>(FRotator::ClampAxis(R.Yaw)   * 1024.f / 360.f) & 0x3FF;
		const uint32 Rl = static_cast<uint32>(FRotator::ClampAxis(R.Roll) * 1024.f / 360.f) & 0x3FF;
		return P | (Y << 10) | (Rl << 20);
	}

	static FRotator UnpackRotator(uint32 Packed)
	{
		return FRotator(
			static_cast<float>( Packed         & 0x3FF) * 360.f / 1024.f,
			static_cast<float>((Packed >> 10)  & 0x3FF) * 360.f / 1024.f,
			static_cast<float>((Packed >> 20)  & 0x3FF) * 360.f / 1024.f);
	}

	bool operator==(const FMMOVRPoseState& O) const
	{
		return HeadLocation == O.HeadLocation
			&& LeftHandLocation == O.LeftHandLocation
			&& RightHandLocation == O.RightHandLocation
			&& PackedHeadRot == O.PackedHeadRot
			&& PackedLeftHandRot == O.PackedLeftHandRot
			&& PackedRightHandRot == O.PackedRightHandRot
			&& FingerCurls == O.FingerCurls;
	}
};
