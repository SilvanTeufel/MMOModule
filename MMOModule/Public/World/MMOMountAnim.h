// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Animation/AnimInstance.h"
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MMOMountAnim.generated.h"

class UAnimSequence;

/** One gait. The animal and its rider are two sequences of the same length, one stride each. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOGait
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gait") TObjectPtr<UAnimSequence> Animal;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gait") TObjectPtr<UAnimSequence> Rider;
	/** Up to this speed, cm/s. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gait") float UpToSpeed = 250.f;
	/** The way of one stride, in cm. With it the hooves stay where they touch the ground, at any speed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Gait") float Stride = 180.f;
};

/** How a skeletal mount moves. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOMountAnimSet : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Slowest first. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") TArray<FMMOGait> Gaits;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") TObjectPtr<UAnimSequence> Stand;
	/** From time to time, while nobody rides. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") TObjectPtr<UAnimSequence> Graze;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") TObjectPtr<UAnimSequence> RiderStand;
	/** The seats move with this bone. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") FName SeatBone = TEXT("saddle");
	/** Bend into a curve, one after the other. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Mount") TArray<FName> CurveBones = { TEXT("spine_01"), TEXT("chest"), TEXT("neck_01"), TEXT("neck_02"), TEXT("neck_03") };
};

/** What a mount is doing. The animal and everybody on it read the same, so they stay in step. */
struct MMOMODULE_API FMMOGaitState
{
	/** Of every gait, then of standing and of grazing. Together 1. */
	TArray<float, TInlineAllocator<8>> Weights;
	/** 0..1 of a stride. */
	float Phase = 0.f;
	/** For standing and grazing, in seconds. */
	float StandTime = 0.f;
	/** Degrees per second, smoothed. */
	float TurnRate = 0.f;
	int32 Gait = INDEX_NONE;
	float GrazeIn = 6.f;
	bool bGrazes = false;

	void Update(const UMMOMountAnimSet& Set, float Speed, float NewTurnRate, bool bRidden, float DeltaSeconds);
};

UCLASS(Transient)
class MMOMODULE_API UMMOMountAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
};
