// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "World/MMOMount.h"
#include "MMOTrain.generated.h"

class AMMORailway;
class UAudioComponent;
class UMaterialInterface;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;

/** One vehicle of a train. Its mesh points along X, with the ground at the origin. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOTrainCar
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Car") TObjectPtr<UStaticMesh> Mesh;
	/** With the coupling. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Car", meta = (ClampMin = "100")) float Length = 900.f;
	/** Where the axles are, along X. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Car") TArray<float> Axles;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Car") TArray<FMMOMountSeat> Seats;
};

/**
 * A train that runs by the clock. Where it is follows from the server's time alone, so every machine works it out for
 * itself: no movement traffic, no prediction, and it looks smooth at any ping. Players get on and off like on a mount;
 * all seats are for passengers. Getting off is possible at any time, getting on only while it halts.
 */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOTrain : public AMMOMount
{
	GENERATED_BODY()

public:
	AMMOTrain();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	virtual bool HasDriver() const override { return false; }
	virtual int32 FindSeatFor(const AMMOPlayerCharacter& Player) const override;
	virtual double GetDistanceTo(const FVector& Location) const override;
	virtual void GetSeatTransform(int32 Seat, FVector& OutLocation, float& OutYaw) const override;
	virtual FVector GetStepOffPoint(int32 Seat) const override;

	/** The locomotive first. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train") TArray<FMMOTrainCar> Cars;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train") TObjectPtr<UStaticMesh> AxleMesh;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train") float WheelRadius = 45.f;
	/** The first one in the level if empty. */
	UPROPERTY(EditInstanceOnly, BlueprintReadWrite, Category = "Train") TObjectPtr<AMMORailway> Railway;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train", meta = (ClampMin = "100")) float TravelSpeed = 1800.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train", meta = (ClampMin = "20")) float Acceleration = 250.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train", meta = (ClampMin = "1")) float HaltSeconds = 15.f;
	/** Puts several trains on one route apart. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train") float StartSeconds = 0.f;

	/** Smoke from the chimney of the first car. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train|Effects") TObjectPtr<UMaterialInterface> SmokeMaterial;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train|Effects") FVector Chimney = FVector(300.f, 0.f, 420.f);
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train|Effects") TObjectPtr<USoundBase> RollingSound;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Train|Effects") TObjectPtr<USoundBase> WhistleSound;

	UFUNCTION(BlueprintPure, Category = "Train") bool IsHalting() const { return bHalting; }
	/** The station it stands in, or the next one. */
	UFUNCTION(BlueprintPure, Category = "Train") FText GetStationName() const;
	/** Until it departs or arrives. */
	UFUNCTION(BlueprintPure, Category = "Train") float GetSecondsLeft() const { return SecondsLeft; }
	UFUNCTION(BlueprintPure, Category = "Train") float GetPace() const { return Pace; }
	/** For tests. */
	double GetRoundSeconds() const { return Round; }
	int32 GetNumStops() const { return Legs.Num(); }

private:
	/** From one halt to the next. */
	struct FLeg { double Start, Distance, Seconds, Top; int32 From, To; };
	void BuildTimetable();
	/** Distance along the route at a time since the start of the round. */
	double Find(double Time, int32& OutLeg, bool& bOutHalting, float& OutLeft) const;
	void MoveSmoke(float DeltaSeconds);
	double ReadClock(float DeltaSeconds);

	TArray<FLeg> Legs;
	double Round = 0.0, Clock = -1.0;
	bool bHalting = false;
	int32 Leg = 0;
	float SecondsLeft = 0.f, Pace = 0.f, WheelAngle = 0.f, SmokeDebt = 0.f;

	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> CarParts;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> AxleParts;
	UPROPERTY(Transient) TObjectPtr<UAudioComponent> Rolling;
	struct FPuff { TObjectPtr<UStaticMeshComponent> Part; float Age = 100.f; FVector Drift; };
	TArray<FPuff> Puffs;
	int32 NextPuff = 0;
	/** Seat -> car. */
	TArray<int32> SeatCar;
	/** Ground position and rotation of every car. The dedicated server has no components for them. */
	TArray<FTransform> CarTransforms;

	void MakeSeats();
};
