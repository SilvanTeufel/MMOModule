// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Engine/NetSerialization.h"
#include "World/MMOMountAnim.h"
#include "MMOMount.generated.h"

class AMMOPlayerCharacter;
class UStaticMeshComponent;

/** One place on a mount, relative to the mount's ground point. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOMountSeat
{
	GENERATED_BODY()

	/** Where the rider's feet would be if they stood instead of sat. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Seat")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Seat")
	float Yaw = 0.f;
};

/**
 * Something players ride: an animal, a vehicle with passengers, or a flying mount.
 *
 * The first seat drives. The driver's pawn stays the simulated body, with client prediction and
 * reconciliation as on foot; it only gets the mount's speeds, and may climb if the mount flies. The mount
 * itself follows that pawn on every machine and costs no movement traffic. Passengers are carried: their
 * input is ignored and their position is the seat.
 *
 * Attacking while mounted dismounts first.
 */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOMount : public AActor
{
	GENERATED_BODY()

public:
	AMMOMount();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount")
	FText DisplayName;

	/** Seat 0 is the driver. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount")
	TArray<FMMOMountSeat> Seats;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement", meta = (ClampMin = "0"))
	float Speed = 900.f;

	/** While the sprint key is held. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement", meta = (ClampMin = "0"))
	float SprintSpeed = 1300.f;

	/** How fast the body turns towards the direction of travel, degrees per second. Looks only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement", meta = (ClampMin = "10"))
	float TurnSpeed = 360.f;

	/** Jump key climbs, crouch key sinks. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement")
	bool bCanFly = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement", meta = (EditCondition = "bCanFly", ClampMin = "0"))
	float ClimbSpeed = 600.f;

	/** Above the ground, in cm. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement", meta = (EditCondition = "bCanFly", ClampMin = "0"))
	float MaxAltitude = 2500.f;

	/** From how far away a player can get on. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount", meta = (ClampMin = "50"))
	float InteractRadius = 350.f;

	/** An empty mount goes back to where it was placed after this many seconds. 0 = stays where it was left. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount", meta = (ClampMin = "0"))
	float ReturnHomeSeconds = 60.f;

	/** Added to the camera distance of everybody on board. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount")
	float ExtraCameraDistance = 250.f;

	/** Width for walls while somebody rides. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Mount")
	float BodyRadius = 60.f;

	/** How long climbing up takes, once beside the mount. The ride begins after it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Mount")
	float MountUpSeconds = 0.7f;

	/** False if it moves by itself and seat 0 is a seat like any other. */
	virtual bool HasDriver() const { return true; }

	/** Where this player would sit now, or INDEX_NONE. */
	virtual int32 FindSeatFor(const AMMOPlayerCharacter& Player) const { return FindFreeSeat(); }

	/** On the ground, for getting on. */
	virtual double GetDistanceTo(const FVector& Location) const { return FVector::Dist2D(GetActorLocation(), Location); }

	/** The first free seat (driver first), or INDEX_NONE. */
	UFUNCTION(BlueprintPure, Category = "Mount")
	int32 FindFreeSeat() const;

	UFUNCTION(BlueprintPure, Category = "Mount")
	AMMOPlayerCharacter* GetRider(int32 Seat) const { return Riders.IsValidIndex(Seat) ? Riders[Seat] : nullptr; }

	/** Server. Fails if every seat is taken, the player is dead, or already mounted. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount")
	bool AddRider(AMMOPlayerCharacter* Player);

	/** Server. Puts the player next to the mount. In the air they fall. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Mount")
	void RemoveRider(AMMOPlayerCharacter* Player);

	/** World position and yaw of a seat (at the feet). */
	virtual void GetSeatTransform(int32 Seat, FVector& OutLocation, float& OutYaw) const;

	/** The whole pose of a seat. It leans and rises with the animal; elsewhere it is the same as GetSeatTransform. */
	virtual FTransform GetSeatPose(int32 Seat) const;

	/** Only a mount with a skeleton has these. */
	const UMMOMountAnimSet* GetGaits() const { return HasCreature() ? Gaits : nullptr; }
	const FMMOGaitState& GetGaitState() const { return GaitState; }
	bool HasCreature() const;
	class USkeletalMeshComponent* GetCreature() const { return Creature; }

	/** On the ground beside a seat, where its rider gets on and off. */
	virtual FVector GetStepOffPoint(int32 Seat) const;
	/** A saddle in the middle, like on a horse. A bench of a carriage has its own side. */
	bool CanBoardFromBothSides(int32 Seat) const { return HasDriver() && Seats.IsValidIndex(Seat) && FMath::Abs(Seats[Seat].Location.Y) <= 1.0; }

protected:
	/** Called on every machine except a dedicated server, for hoof beats, engine sounds and the like. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Mount")
	void OnRidersChanged(int32 NumRiders);

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mount")
	TObjectPtr<USceneComponent> Root;

	/**
	 * Parts attached here bob with the movement. Component tags move single parts, for a mount without a
	 * skeleton: SwingA and SwingB (legs, in opposite step), Wheel (rolls with the way driven), FlapL and FlapR (wings).
	 */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mount")
	TObjectPtr<USceneComponent> Body;

	/** An animal with a skeleton, instead of single parts. Needs Gaits as well. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Mount")
	TObjectPtr<class USkeletalMeshComponent> Creature;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount")
	TObjectPtr<UMMOMountAnimSet> Gaits;

	/** Half the way between the front and the hind legs. The body follows the slope between them. 0 = stays level. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement")
	float SlopeReach = 0.f;

	/** The most it leans into a curve, in degrees. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement")
	float MaxLean = 0.f;

	/** Height of the gait or hover, in cm. Looks only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mount|Movement")
	float BobHeight = 6.f;

	/** The parts of a tick that every kind of mount needs. */
	void RemoveLostRiders();
	void SyncRiders();
	void SeatRiders();

private:
	UPROPERTY(Replicated)
	TArray<TObjectPtr<AMMOPlayerCharacter>> Riders;

	/** Where the mount stands while nobody drives. Also the fallback when a client does not know the driver. */
	UPROPERTY(Replicated)
	FVector_NetQuantize ParkLocation;

	UPROPERTY(Replicated)
	float ParkYaw = 0.f;

	/** Who this machine currently shows on the seats. Follows Riders, also when a pawn arrives late. */
	TArray<TWeakObjectPtr<AMMOPlayerCharacter>> Shown;

	FTransform Home;
	double EmptySince = 0.0;
	double LastPark = 0.0;
	/** The remaining way from where the mount stood to its driver, worked off softly. */
	double SettleUntil = 0.0;
	FVector Settle = FVector::ZeroVector;
	bool bSettled = false;
	/** Nearest the driver has come while the mount waits. Whoever gets farther away again is already riding off. */
	double WaitGap = 0.0;
	float BobPhase = 0.f;
	FMMOGaitState GaitState;
	float Slope = 0.f;
	float Lean = 0.f;
	double SlopeAt = 0.0;
	float WantedSlope = 0.f;
	void MoveCreature(float DeltaSeconds, float Pace, float YawBefore);

	enum class EPart : uint8 { SwingA, SwingB, Wheel, FlapL, FlapR };
	struct FPart
	{
		TWeakObjectPtr<USceneComponent> Component;
		EPart Kind;
		FQuat Rest;
		float Radius;
		float Angle = 0.f;
	};
	TArray<FPart> Parts;

	void MoveParts(float DeltaSeconds, float Pace);

	void Park(const FVector& Location, float Yaw);
	FVector FindGround(const FVector& Location) const;
};
