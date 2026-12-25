// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOLeashComponent.generated.h"

/**
 * Server: keeps a mob near its home. The host's units chase without limit, so every fight would end with the
 * whole zone standing at the player start. Beyond Radius the mob gives up, runs home without looking for
 * targets and heals on the way. AMMOMobSpawner::SpawnMob adds this component.
 */
UCLASS()
class MMOMODULE_API UMMOLeashComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	FVector Home = FVector::ZeroVector;
	float Radius = 2000.f;

	bool IsReturning() const { return bReturning; }

	virtual void BeginPlay() override;

private:
	void Check();

	bool bReturning = false;
	FTimerHandle Timer;
};
