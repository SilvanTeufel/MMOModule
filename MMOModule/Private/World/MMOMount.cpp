// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "World/MMOMount.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "NavigationSystem.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

AMMOMount::AMMOMount()
{
	PrimaryActorTick.bCanEverTick = true;
	// After UMMOPlayerLocomotionProcessor (PostPhysics) has moved the driver, else riders trail a frame behind.
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;

	bReplicates = true;
	SetNetUpdateFrequency(10.f);
	SetNetCullDistanceSquared(FMath::Square(15000.f));

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Body = CreateDefaultSubobject<USceneComponent>(TEXT("Body"));
	Body->SetupAttachment(Root);

	DisplayName = NSLOCTEXT("MMO", "DefaultMountName", "Reittier");
	Seats.AddDefaulted();
}

void AMMOMount::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMOMount, Riders);
	DOREPLIFETIME(AMMOMount, ParkLocation);
	DOREPLIFETIME(AMMOMount, ParkYaw);
}

void AMMOMount::BeginPlay()
{
	Super::BeginPlay();
	// A mount moves through crowds all the time. It must neither push anybody nor rebuild the navmesh.
	ForEachComponent<UPrimitiveComponent>(false, [](UPrimitiveComponent* Part)
	{
		Part->SetCanEverAffectNavigation(false);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	});
	if (GetNetMode() != NM_DedicatedServer)
	{
		const TPair<FName, EPart> PartTags[] = { { TEXT("SwingA"), EPart::SwingA }, { TEXT("SwingB"), EPart::SwingB },
			{ TEXT("Wheel"), EPart::Wheel }, { TEXT("FlapL"), EPart::FlapL }, { TEXT("FlapR"), EPart::FlapR } };
		ForEachComponent<USceneComponent>(false, [&](USceneComponent* Part)
		{
			for (const TPair<FName, EPart>& Tag : PartTags)
			{
				if (Part->ComponentHasTag(Tag.Key))
				{
					Parts.Add({ Part, Tag.Value, Part->GetRelativeRotation().Quaternion(), FMath::Max(10.f, float(Part->Bounds.BoxExtent.Z)) });
				}
			}
		});
	}
	Home = GetActorTransform();
	if (HasAuthority())
	{
		Riders.SetNum(FMath::Max(1, Seats.Num()));
		Park(Home.GetLocation(), GetActorRotation().Yaw);
	}
}

void AMMOMount::EndPlay(const EEndPlayReason::Type Reason)
{
	for (const TWeakObjectPtr<AMMOPlayerCharacter>& Rider : Shown)
	{
		if (Rider.IsValid() && Rider->GetMount() == this) { Rider->SetMountLocal(nullptr, INDEX_NONE); }
	}
	Shown.Reset();
	Super::EndPlay(Reason);
}

int32 AMMOMount::FindFreeSeat() const
{
	for (int32 i = 0; i < Seats.Num(); ++i)
	{
		if (!GetRider(i)) { return i; }
	}
	return INDEX_NONE;
}

void AMMOMount::GetSeatTransform(int32 Seat, FVector& OutLocation, float& OutYaw) const
{
	const FMMOMountSeat Place = Seats.IsValidIndex(Seat) ? Seats[Seat] : FMMOMountSeat();
	OutLocation = Body->GetComponentTransform().TransformPosition(Place.Location);
	OutYaw = GetActorRotation().Yaw + Place.Yaw;
}

FVector AMMOMount::GetStepOffPoint(int32 Seat) const
{
	const float Side = Seats.IsValidIndex(Seat) && Seats[Seat].Location.Y > 1.f ? 1.f : -1.f;
	return GetActorLocation() + GetActorRotation().RotateVector(FVector(0.f, Side * 170.f, 0.f));
}

bool AMMOMount::AddRider(AMMOPlayerCharacter* Player)
{
	const int32 Seat = Player ? FindSeatFor(*Player) : INDEX_NONE;
	if (!HasAuthority() || !Player || Player->IsMMODead() || Player->GetMount() || Seat == INDEX_NONE)
	{
		return false;
	}
	Riders[Seat] = Player;
	SyncRiders(); // the driver comes along once they sit, see AMMOPlayerCharacter::UpdateClimb
	ForceNetUpdate();
	UE_LOG(LogMMO, Log, TEXT("%s mounted %s (seat %d)."), *Player->GetName(), *GetName(), Seat);
	return true;
}

void AMMOMount::RemoveRider(AMMOPlayerCharacter* Player)
{
	const int32 Seat = Riders.IndexOfByKey(Player);
	if (!HasAuthority() || !Player || Seat == INDEX_NONE)
	{
		return;
	}
	Riders[Seat] = nullptr;
	SyncRiders();

	// Step off to the side the seat is on.
	FVector Feet = GetStepOffPoint(Seat);
	if (!HasDriver()) { Feet = FindGround(Feet); }
	Player->TeleportServer(Feet + FVector(0.f, 0.f, Player->GetSimpleCollisionHalfHeight()));
	if (Seat == 0 && HasDriver())
	{
		Park(FindGround(GetActorLocation()), GetActorRotation().Yaw);
	}
	ForceNetUpdate();
	UE_LOG(LogMMO, Log, TEXT("%s left %s."), *Player->GetName(), *GetName());
}

void AMMOMount::Park(const FVector& Location, float Yaw)
{
	ParkLocation = Location;
	ParkYaw = Yaw;
	EmptySince = GetWorld()->GetTimeSeconds();
}

FVector AMMOMount::FindGround(const FVector& Location) const
{
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FNavLocation Ground;
	if (Nav && Nav->ProjectPointToNavigation(Location, Ground, FVector(300.f, 300.f, FMath::Max(500.f, MaxAltitude + 500.f))))
	{
		return FVector(Location.X, Location.Y, Ground.Location.Z);
	}
	return FVector(Location.X, Location.Y, FMath::Min(Location.Z, Home.GetLocation().Z));
}

void AMMOMount::SyncRiders()
{
	bool bChanged = false;
	Shown.SetNum(FMath::Max(Shown.Num(), Riders.Num()));
	// Everybody off first, so that somebody who only changed seats does not lose the new one.
	for (int32 i = 0; i < Shown.Num(); ++i)
	{
		AMMOPlayerCharacter* Old = Shown[i].Get();
		if (Old != GetRider(i))
		{
			if (Old && Old->GetMount() == this) { Old->SetMountLocal(nullptr, INDEX_NONE); }
			Shown[i] = nullptr;
			bChanged = true;
		}
	}
	int32 Num = 0;
	for (int32 i = 0; i < Riders.Num(); ++i)
	{
		AMMOPlayerCharacter* Rider = GetRider(i);
		if (!Rider) { continue; }
		++Num;
		if (Shown[i] != Rider)
		{
			Rider->SetMountLocal(this, i);
			Shown[i] = Rider;
		}
	}
	if (bChanged && GetNetMode() != NM_DedicatedServer) { OnRidersChanged(Num); }
}

void AMMOMount::RemoveLostRiders()
{
	if (HasAuthority())
	{
		for (int32 i = 0; i < Riders.Num(); ++i)
		{
			// Logged out, or died in the saddle.
			if (Riders[i] && (!IsValid(Riders[i]) || Riders[i]->IsMMODead()))
			{
				Riders[i] = nullptr;
				if (i == 0 && HasDriver()) { Park(FindGround(GetActorLocation()), GetActorRotation().Yaw); }
				ForceNetUpdate();
			}
		}
	}
}

void AMMOMount::SeatRiders()
{
	for (int32 i = 0; i < Riders.Num(); ++i)
	{
		if (AMMOPlayerCharacter* Rider = GetRider(i)) { Rider->UpdateSeat(); }
	}
}

void AMMOMount::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	RemoveLostRiders();
	SyncRiders();

	const FVector Before = GetActorLocation();
	const double Now = GetWorld()->GetTimeSeconds();
	const AMMOPlayerCharacter* Driver = GetRider(0);
	FVector Ground = FVector::ZeroVector;
	if (Driver)
	{
		Ground = Driver->GetActorLocation() - FVector(0.f, 0.f, Driver->GetSimpleCollisionHalfHeight());
		if (Driver->IsClimbing()) { SettleUntil = Now + 1.0; }
		if (Now < SettleUntil) { Ground -= Driver->GetShownLag(); } // their picture glides here while they already sit
	}
	// The mount stands still until its driver has climbed up and, on a client, has arrived here as well.
	const bool bWaits = Driver && (Driver->IsClimbing() || (Now < SettleUntil && FVector::Dist2D(Ground, Before) > 100.0));
	if (bWaits)
	{
		Settle = FVector::ZeroVector;
		bSettled = false;
	}
	else if (Driver)
	{
		if (!bSettled) { Settle = (Before - Ground).GetClampedToMaxSize(300.0); bSettled = true; }
		Settle *= FMath::Exp(-8.f * DeltaSeconds);
		const float Yaw = FMath::FixedTurn(GetActorRotation().Yaw, Driver->GetActorRotation().Yaw, TurnSpeed * DeltaSeconds);
		SetActorLocationAndRotation(Ground + (GetNetMode() == NM_DedicatedServer ? FVector::ZeroVector : Settle), FRotator(0.f, Yaw, 0.f));
		if (HasAuthority() && Now - LastPark > 0.5)
		{
			LastPark = Now;
			Park(Ground, Yaw);
		}
	}
	else
	{
		const bool bEmpty = !Riders.ContainsByPredicate([](const AMMOPlayerCharacter* R) { return R != nullptr; });
		if (HasAuthority() && bEmpty && ReturnHomeSeconds > 0.f && Now - EmptySince > ReturnHomeSeconds
			&& !FVector(ParkLocation).Equals(Home.GetLocation(), 50.f))
		{
			Park(Home.GetLocation(), Home.Rotator().Yaw);
			SetActorLocationAndRotation(Home.GetLocation(), Home.Rotator());
			ForceNetUpdate();
		}
		// Sinks to the ground when the pilot jumped off in the air. A far jump is the way home, not a ride.
		const FVector Target(ParkLocation);
		const FVector Next = FVector::DistSquared2D(Before, Target) > FMath::Square(1000.f)
			? Target : FMath::VInterpTo(Before, Target, DeltaSeconds, 4.f);
		SetActorLocationAndRotation(Next, FRotator(0.f, FMath::FixedTurn(GetActorRotation().Yaw, ParkYaw, TurnSpeed * DeltaSeconds), 0.f));
	}

	if (GetNetMode() != NM_DedicatedServer)
	{
		const float Pace = FVector::Dist2D(Before, GetActorLocation()) / FMath::Max(DeltaSeconds, 1e-4f);
		const float Amount = bCanFly ? 1.f : FMath::Clamp(Pace / FMath::Max(1.f, Speed), 0.f, 1.f);
		BobPhase = FMath::Fmod(BobPhase + DeltaSeconds * (bCanFly ? 2.f : 12.f), UE_TWO_PI);
		Body->SetRelativeLocation(FVector(0.f, 0.f, FMath::Sin(BobPhase) * BobHeight * Amount));
		MoveParts(DeltaSeconds, Pace);
	}
	SeatRiders();
}

void AMMOMount::MoveParts(float DeltaSeconds, float Pace)
{
	const float Stride = FMath::Clamp(Pace / 600.f, 0.f, 1.f);
	for (FPart& Part : Parts)
	{
		USceneComponent* Component = Part.Component.Get();
		if (!Component) { continue; }
		FRotator Turn = FRotator::ZeroRotator;
		switch (Part.Kind)
		{
		case EPart::SwingA: Turn.Pitch = 32.f * Stride * FMath::Sin(BobPhase); break;
		case EPart::SwingB: Turn.Pitch = -32.f * Stride * FMath::Sin(BobPhase); break;
		case EPart::Wheel:
			Part.Angle = FMath::Fmod(Part.Angle + FMath::RadiansToDegrees(Pace * DeltaSeconds / Part.Radius), 360.f);
			Turn.Pitch = -Part.Angle;
			break;
		case EPart::FlapL: Turn.Roll = 22.f * FMath::Sin(BobPhase * 2.f); break;
		case EPart::FlapR: Turn.Roll = -22.f * FMath::Sin(BobPhase * 2.f); break;
		}
		Component->SetRelativeRotation(Turn.Quaternion() * Part.Rest);
	}
}
