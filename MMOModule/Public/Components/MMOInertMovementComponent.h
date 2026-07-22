// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "MMOInertMovementComponent.generated.h"

/**
 * A CharacterMovementComponent that refuses to move anything.
 *
 * AUnitBase inherits ACharacter ten levels down, so a CMC comes along whether we want it or
 * not. We do not: locomotion is a fixed-step Mass processor with its own client prediction and
 * server reconciliation (MMOModule_Architecture.md 5.4). Two prediction systems fighting over
 * one position is exactly the jitter documented under "Client prediction relinquish jitter".
 *
 * RTSUnitTemplate already ships AUnitBase's CDO with MovementMode = MOVE_None, so this class is
 * not fixing a default — it is nailing it down. DefaultLandMovementMode is MOVE_Walking on the
 * base, which means one SetMovementMode() call from GAS, a Blueprint, or ACharacter::Landed
 * would wake the CMC back up.
 */
UCLASS()
class MMOMODULE_API UMMOInertMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	UMMOInertMovementComponent();

	/**
	 * No-op. Ensures in editor builds so a caller trying to drive this pawn through the CMC is
	 * loud rather than a silent desync three milestones later.
	 */
	virtual void SetMovementMode(EMovementMode NewMovementMode, uint8 NewCustomMode = 0) override;
};
