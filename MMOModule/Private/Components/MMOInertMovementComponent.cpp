// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Components/MMOInertMovementComponent.h"
#include "MMOLog.h"

UMMOInertMovementComponent::UMMOInertMovementComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;

	// Kills ServerMove / ClientAdjustPosition and the whole saved-move machinery.
	SetIsReplicated(false);

	MovementMode = MOVE_None;
	DefaultLandMovementMode = MOVE_None;

	bRunPhysicsWithNoController = false;
	SetComponentTickEnabled(false);
}

void UMMOInertMovementComponent::SetMovementMode(EMovementMode NewMovementMode, uint8 NewCustomMode)
{
	if (NewMovementMode == MOVE_None)
	{
		Super::SetMovementMode(NewMovementMode, NewCustomMode);
		return;
	}

	// Deliberately swallowed. Do not "fix" this by forwarding to Super — see the class comment.
	ensureAlwaysMsgf(false,
		TEXT("%s: SetMovementMode(%d) ignored. Locomotion for MMO pawns is a Mass processor, not the CMC. ")
		TEXT("Drive the entity's FMMOPlayerInputFragment instead."),
		*GetNameSafe(GetOwner()), static_cast<int32>(NewMovementMode));

	UE_LOG(LogMMO, Warning, TEXT("%s: refused CMC SetMovementMode(%d)."),
		*GetNameSafe(GetOwner()), static_cast<int32>(NewMovementMode));
}
