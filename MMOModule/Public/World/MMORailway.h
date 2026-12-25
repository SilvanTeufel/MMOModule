// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MMORailway.generated.h"

class UInstancedStaticMeshComponent;
class USplineComponent;
class UStaticMesh;

/** A place where trains halt. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMORailStation
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station") FText DisplayName;
	/** Next to the track. A train halts with its middle here, every time its route comes past. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Station", meta = (MakeEditWidget)) FVector Location = FVector::ZeroVector;
};

/**
 * The route of a train: a closed spline that may use the same piece of track more than once. That is how a train runs
 * round the map and every now and then through its middle. Rails are laid along it in the editor, once per place.
 */
UCLASS(Blueprintable)
class MMOMODULE_API AMMORailway : public AActor
{
	GENERATED_BODY()

public:
	AMMORailway();
	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Railway") TObjectPtr<USplineComponent> Route;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Railway") TArray<FMMORailStation> Stations;
	/** One piece of track, along X, beginning at the origin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Railway") TObjectPtr<UStaticMesh> TrackMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Railway", meta = (ClampMin = "50")) float TrackLength = 200.f;

	/** Replaces the route. For tools and generated maps. World coordinates. */
	UFUNCTION(BlueprintCallable, Category = "Railway") void SetRoute(const TArray<FVector>& Points);

	/** Where along the route the stations are, in order: distance and index into Stations. */
	TArray<TPair<double, int32>> FindStops() const;
	FVector GetPoint(double Distance) const;
	double GetLength() const;

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Railway") TObjectPtr<UInstancedStaticMeshComponent> Track;

private:
	void LayTrack();
};
