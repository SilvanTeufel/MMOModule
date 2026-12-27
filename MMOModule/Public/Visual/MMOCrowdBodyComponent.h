// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOCrowdBodyComponent.generated.h"

class AUnitBase;
class UMMOCrowdLook;

/**
 * Put this on a mob's Blueprint and it has no skeletal mesh in the game: UMMOCrowdSubsystem draws it as an instance
 * with baked animations. The Blueprint keeps its skeletal mesh, for the editor and for MMO.Crowd.Mode 0.
 */
UCLASS(ClassGroup = "MMO", meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOCrowdBodyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Crowd")
	TObjectPtr<UMMOCrowdLook> Look;

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Time offset, play rate, first and last frame for this moment. */
	FVector4f Animate(float DeltaTime, double Now);
	bool IsDead() const;

	AUnitBase* GetUnit() const;

private:
	FVector LastLocation = FVector::ZeroVector;
	/** Smoothed ground speed. The host moves units by transform, so the actor's own velocity stays zero. */
	float Pace = 0.f;
	double AttackStart = -1.0;
	/** The step in the walk or run, in seconds of the animation, and which of them. */
	double Phase = -1.0;
	int32 Gait = 0;
	double DeathStart = -1.0;
	/** Lying down while asleep. */
	double SleepStart = -1.0;
};
