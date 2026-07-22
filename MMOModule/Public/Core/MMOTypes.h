// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MMOTypes.generated.h"

/**
 * How the local player views and drives their character.
 *
 * Client-side presentation only. The server stores it (see AMMOPlayerCharacter::ReplicatedViewMode)
 * purely so other clients animate this player correctly — it must never gate a gameplay decision.
 * A client that lies about its view mode gains nothing.
 */
UENUM(BlueprintType)
enum class EMMOViewMode : uint8
{
	ThirdPerson	UMETA(DisplayName = "Third Person"),
	FirstPerson	UMETA(DisplayName = "First Person"),
	VR			UMETA(DisplayName = "VR")
};

/**
 * Locomotion state of a player entity.
 *
 * Lives in the Mass fragment, not on the actor: there is no UCharacterMovementComponent in this
 * pipeline (RTSUnitTemplate already ships AUnitBase with MovementMode = MOVE_None), so this enum
 * is what the fixed-step movement processor branches on.
 */
UENUM(BlueprintType)
enum class EMMOLocomotionMode : uint8
{
	Walking		UMETA(DisplayName = "Walking"),
	Falling		UMETA(DisplayName = "Falling"),
	Swimming	UMETA(DisplayName = "Swimming"),
	Flying		UMETA(DisplayName = "Flying"),
	/** Server-authoritative freeze (stun, cutscene, zone handoff in flight). */
	Locked		UMETA(DisplayName = "Locked")
};

/** Button bits carried in FMMOPlayerInputFragment::Buttons. Must stay replay-stable. */
UENUM(BlueprintType, meta = (Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class EMMOInputButton : uint8
{
	None	= 0			UMETA(Hidden),
	Jump	= 1 << 0,
	Sprint	= 1 << 1,
	Crouch	= 1 << 2,
	Walk	= 1 << 3
};
ENUM_CLASS_FLAGS(EMMOInputButton);

/** Identifies a persisted character independently of any per-process network id. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOCharacterKey
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "MMO")
	FString AccountId;

	/**
	 * The persistent identity. Never confuse this with AUnitBase::UnitIndex — UnitIndex is a
	 * per-process network key handed out by the zone server's allocator, so the same character
	 * gets a different one in every zone.
	 */
	UPROPERTY(BlueprintReadWrite, Category = "MMO")
	FGuid CharacterId;

	bool IsValid() const { return !AccountId.IsEmpty() && CharacterId.IsValid(); }
};
