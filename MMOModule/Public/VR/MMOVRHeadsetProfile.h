// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MMOVRHeadsetProfile.generated.h"

/**
 * Per-headset calibration.
 *
 * This struct exists because the OpenVRFramework prototype hardcoded every one of these values
 * as a literal in C++ (UpdateRotation's -90 yaw, the -90/-15 origin Z offsets, the 88 capsule
 * base, the 35 uu/s roomscale speed, and the FlipRotator/ExtraEuler hand magic numbers). That is
 * exactly why it lines up on one headset and not the next. Nothing here belongs in code.
 *
 * The struct deliberately lives in MMOModule, not MMOModuleVR: the dedicated server never links
 * OpenXR, but the editor must always be able to open the DataTable.
 *
 * Defaults reproduce the OpenVRFramework values so the first row is a known-good starting point
 * rather than a guess. New headset = new row, no rebuild.
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOVRHeadsetProfile : public FTableRowBase
{
	GENERATED_BODY()

	// ---- Matching -------------------------------------------------------------------------
	// Resolved against UHeadMountedDisplayFunctionLibrary::GetHMDDeviceName() and the HMD's
	// version/system string. Case-insensitive substring match; empty matches anything.
	// Keep a row named "Default" as the fallback.

	/** e.g. "OpenXR", "OculusHMD", "SteamVR". Empty = match any. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Match")
	FString DeviceNameMatch;

	/** e.g. "Quest 3", "Index", "Vive Pro". Empty = match any. More specific rows win. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Match")
	FString SystemNameMatch;

	// ---- Body / head ----------------------------------------------------------------------

	/** Mesh yaw correction. Was the inline -90.f in AVRUnitBase::UpdateRotation. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	float MeshYawOffset = -90.f;

	/** VROrigin Z correction. Was the inline -90.f in AVRUnitBase::SetRotationAndPosition. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	float HeadZOffset = -90.f;

	/** Was the inline 88.f. Note the player nav agent is ~34/88, NOT the RTS 150/500. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	float CapsuleBaseHalfHeight = 88.f;

	/** Exponent for the crouch capsule shrink. Was AVRUnitBase::ScaleCapsuleIfCrouched. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body")
	float CrouchCapsuleScale = 0.7f;

	// ---- Hands ----------------------------------------------------------------------------

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	FVector LeftHandLocationOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	FVector RightHandLocationOffset = FVector::ZeroVector;

	/** Was the inline ExtraEuler(-40, -220, -240) for the left hand. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	FRotator LeftHandRotationOffset = FRotator(-40.f, -220.f, -240.f);

	/** Was the inline ExtraEuler(40, 10, 40) for the right hand. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	FRotator RightHandRotationOffset = FRotator(40.f, 10.f, 40.f);

	/** Was the inline FlipRotator(-220, 260, -260). */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	FRotator RightHandFlip = FRotator(-220.f, 260.f, -260.f);

	/** OpenVRFramework used "LeftGrip"/"RightGrip", not "Left"/"Right". */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	FName LeftMotionSource = TEXT("LeftGrip");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	FName RightMotionSource = TEXT("RightGrip");

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Hands")
	float HandRotationInterpSpeed = 12.f;

	// ---- Roomscale ------------------------------------------------------------------------

	/** How far the HMD may drift on XY before the body follows. Was the inline 10.f. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Roomscale")
	float RoomscaleDriftThreshold = 10.f;

	/** uu/s the body chases the HMD. Was the inline 35.f. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Roomscale")
	float RoomscaleFollowSpeed = 35.f;

	/**
	 * Server-side sanity clamp on physical movement, in cm/s. A real person does not exceed a
	 * couple of m/s on foot; anything faster is a forged HMD delta, which is the most obvious
	 * VR movement exploit. See MMOModule_Architecture.md 6.7.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Roomscale")
	float MaxPhysicalSpeed = 200.f;
};
