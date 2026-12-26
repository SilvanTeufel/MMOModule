// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOLeashComponent.generated.h"

class AUnitBase;
class AWaypoint;

/**
 * Server: keeps a mob near its home. The host's units chase without limit, so every fight would end with the
 * whole zone standing at the player start. Beyond Radius the mob gives up, runs home without looking for
 * targets and heals on the way. A mob on patrol has its home wherever it was when it saw somebody, and goes on with the
 * patrol afterwards. AMMOMobSpawner::SpawnMob adds this component.
 */
UCLASS()
class MMOMODULE_API UMMOLeashComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	FVector Home = FVector::ZeroVector;
	/** 0 = without end. */
	float Radius = 2000.f;
	TWeakObjectPtr<AWaypoint> Waypoint;

	bool IsReturning() const { return bReturning; }

	/** What the unit is really doing: its own state lags behind the tags of its Mass entity. */
	static bool HasTag(const AUnitBase& Unit, const UScriptStruct* Tag);

	virtual void BeginPlay() override;

private:
	void Check();

	/** Notes where the patrol is, and takes it up again after a fight. */
	void Patrol(AUnitBase& Unit);

	bool bReturning = false;
	/** How often in a row it was going to walk and stood where it was. */
	int32 Stuck = 0;
	FTimerHandle Timer;
};
