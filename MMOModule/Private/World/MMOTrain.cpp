// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "World/MMOTrain.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "MMOLog.h"
#include "Sound/SoundBase.h"
#include "World/MMORailway.h"
#include "Visual/MMOSoundSet.h"

AMMOTrain::AMMOTrain()
{
	// One per map, seen from far away, and nothing to send unless somebody gets on or off.
	bAlwaysRelevant = true;
	DisplayName = NSLOCTEXT("MMO", "TrainName", "Railway");
	Seats.Reset();
	InteractRadius = 350.f;
	ExtraCameraDistance = 500.f;
	BobHeight = 0.f;
	ReturnHomeSeconds = 0.f;
}

void AMMOTrain::MakeSeats()
{
	Seats.Reset();
	SeatCar.Reset();
	for (int32 c = 0; c < Cars.Num(); ++c)
	{
		for (const FMMOMountSeat& Seat : Cars[c].Seats) { Seats.Add(Seat); SeatCar.Add(c); }
	}
}

void AMMOTrain::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	MakeSeats();
}

void AMMOTrain::BeginPlay()
{
	MakeSeats(); // the base makes room for that many riders
	Super::BeginPlay();
	if (!Railway) { for (TActorIterator<AMMORailway> It(GetWorld()); It; ++It) { Railway = *It; break; } }
	BuildTimetable();
	CarTransforms.Init(GetActorTransform(), Cars.Num());
	if (GetNetMode() == NM_DedicatedServer) { return; }

	auto Make = [this](UStaticMesh* Mesh)
	{
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(this);
		Part->SetStaticMesh(Mesh);
		Part->SetUsingAbsoluteLocation(true);
		Part->SetUsingAbsoluteRotation(true);
		Part->SetUsingAbsoluteScale(true);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetupAttachment(Root);
		Part->RegisterComponent();
		return Part;
	};
	for (const FMMOTrainCar& Car : Cars)
	{
		CarParts.Add(Make(Car.Mesh));
		for (int32 i = 0; i < Car.Axles.Num(); ++i) { AxleParts.Add(Make(AxleMesh)); }
	}
	if (SmokeMaterial)
	{
		UStaticMesh* Ball = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
		for (int32 i = 0; i < 18; ++i)
		{
			UStaticMeshComponent* Part = Make(Ball);
			Part->SetMaterial(0, SmokeMaterial);
			Part->SetCastShadow(false);
			Part->SetVisibility(false);
			Puffs.Add({ Part });
		}
	}
	if (RollingSound)
	{
		Rolling = NewObject<UAudioComponent>(this);
		Rolling->SetupAttachment(Root);
		Rolling->SetSound(UMMOSoundSet::Pick(RollingSound));
		Rolling->bAutoActivate = false;
		Rolling->RegisterComponent();
	}
}

void AMMOTrain::BuildTimetable()
{
	Legs.Reset();
	Round = 0.0;
	const TArray<TPair<double, int32>> Stops = Railway ? Railway->FindStops() : TArray<TPair<double, int32>>();
	if (Stops.IsEmpty())
	{
		UE_LOG(LogMMO, Warning, TEXT("%s has no railway with stations and stays where it is."), *GetName());
		return;
	}
	const double Length = Railway->GetLength();
	for (int32 i = 0; i < Stops.Num(); ++i)
	{
		const bool bLast = i + 1 == Stops.Num();
		const double Way = (bLast ? Stops[0].Key + Length : Stops[i + 1].Key) - Stops[i].Key;
		// Speeds up, runs, slows down. A short way does not reach full speed.
		const double Top = FMath::Min(double(TravelSpeed), FMath::Sqrt(Way * Acceleration));
		Legs.Add({ Stops[i].Key, Way, Way / Top + Top / Acceleration, Top, Stops[i].Value, Stops[bLast ? 0 : i + 1].Value });
		Round += HaltSeconds + Legs.Last().Seconds;
	}
	UE_LOG(LogMMO, Log, TEXT("%s: %d halts, %.0f m, %.0f s per round."), *GetName(), Legs.Num(), Length / 100.0, Round);
}

double AMMOTrain::Find(double Time, int32& OutLeg, bool& bOutHalting, float& OutLeft) const
{
	Time = FMath::Fmod(FMath::Max(0.0, Time), Round);
	for (OutLeg = 0; OutLeg < Legs.Num(); ++OutLeg)
	{
		const FLeg& L = Legs[OutLeg];
		bOutHalting = Time < HaltSeconds;
		if (bOutHalting) { OutLeft = float(HaltSeconds - Time); return L.Start; }
		Time -= HaltSeconds;
		if (Time < L.Seconds)
		{
			OutLeft = float(L.Seconds - Time);
			const double Ramp = L.Top / Acceleration;
			if (Time < Ramp) { return L.Start + 0.5 * Acceleration * Time * Time; }
			if (Time > L.Seconds - Ramp) { return L.Start + L.Distance - 0.5 * Acceleration * FMath::Square(L.Seconds - Time); }
			return L.Start + 0.5 * L.Top * Ramp + L.Top * (Time - Ramp);
		}
		Time -= L.Seconds;
	}
	OutLeg = 0;
	bOutHalting = true;
	OutLeft = HaltSeconds;
	return Legs[0].Start;
}

double AMMOTrain::ReadClock(float DeltaSeconds)
{
	const AGameStateBase* State = GetWorld()->GetGameState();
	const double Server = State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	// A client's idea of the server's time is corrected in small jumps. They must not be seen.
	if (HasAuthority() || Clock < 0.0 || FMath::Abs(Server - Clock) > 1.0) { Clock = Server; }
	else { Clock += DeltaSeconds + (Server - Clock - DeltaSeconds) * FMath::Min(1.0, 0.5 * DeltaSeconds); }
	return Clock;
}

void AMMOTrain::Tick(float DeltaSeconds)
{
	AActor::Tick(DeltaSeconds);
	RemoveLostRiders();
	SyncRiders();
	if (Legs.IsEmpty()) { return; }

	const bool bHalted = bHalting;
	const double Time = ReadClock(DeltaSeconds) + StartSeconds;
	int32 OtherLeg;
	bool bOther;
	float OtherLeft;
	const double Before = Find(Time - 0.1, OtherLeg, bOther, OtherLeft);
	const double Middle = Find(Time, Leg, bHalting, SecondsLeft);
	Pace = float(FMath::Clamp((Middle - Before) * 10.0, 0.0, double(TravelSpeed)));

	// Two points on the track give the position, direction and slope of a car.
	double Whole = 0.0;
	for (const FMMOTrainCar& Car : Cars) { Whole += Car.Length; }
	double Front = Middle + Whole * 0.5;
	for (int32 c = 0; c < Cars.Num(); ++c)
	{
		const double Center = Front - Cars[c].Length * 0.5, Half = Cars[c].Length * 0.32;
		const FVector A = Railway->GetPoint(Center + Half), B = Railway->GetPoint(Center - Half);
		CarTransforms[c] = FTransform((A - B).Rotation(), (A + B) * 0.5);
		Front -= Cars[c].Length;
	}
	SetActorLocationAndRotation(CarTransforms[Cars.Num() / 2].GetLocation(), CarTransforms[Cars.Num() / 2].GetRotation());

	if (GetNetMode() != NM_DedicatedServer)
	{
		WheelAngle = FMath::Fmod(WheelAngle + FMath::RadiansToDegrees(Pace * DeltaSeconds / FMath::Max(5.f, WheelRadius)), 360.f);
		int32 Axle = 0;
		for (int32 c = 0; c < Cars.Num(); ++c)
		{
			const FTransform& At = CarTransforms[c];
			CarParts[c]->SetWorldLocationAndRotation(At.GetLocation(), At.GetRotation());
			for (const float X : Cars[c].Axles)
			{
				AxleParts[Axle++]->SetWorldLocationAndRotation(At.TransformPosition(FVector(X, 0.f, WheelRadius)), At.GetRotation() * FQuat(FRotator(-WheelAngle, 0.f, 0.f)));
			}
		}
		MoveSmoke(DeltaSeconds);
		if (Rolling)
		{
			const float Part = Pace / TravelSpeed;
			if (Pace > 20.f && !Rolling->IsPlaying()) { Rolling->Play(); }
			else if (Pace <= 20.f && Rolling->IsPlaying()) { Rolling->Stop(); }
			Rolling->SetVolumeMultiplier(FMath::Clamp(0.25f + Part, 0.f, 1.f));
			Rolling->SetPitchMultiplier(0.5f + 0.6f * Part);
		}
		if (bHalted && !bHalting && WhistleSound && Rolling)
		{
			UGameplayStatics::PlaySoundAtLocation(this, UMMOSoundSet::Pick(WhistleSound), CarTransforms[0].TransformPosition(Chimney), 1.f, 1.f, 0.f, Rolling->AttenuationSettings);
		}
	}
	SeatRiders();
}

void AMMOTrain::MoveSmoke(float DeltaSeconds)
{
	if (Puffs.IsEmpty()) { return; }
	const float Life = 3.2f;
	SmokeDebt += DeltaSeconds * (bHalting ? 1.5f : 5.5f);
	if (SmokeDebt >= 1.f)
	{
		SmokeDebt = FMath::Min(1.f, SmokeDebt - 1.f);
		FPuff& Puff = Puffs[NextPuff++ % Puffs.Num()];
		Puff.Age = 0.f;
		Puff.Drift = FVector(FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(170.f, 240.f));
		Puff.Part->SetWorldLocation(CarTransforms[0].TransformPosition(Chimney));
		Puff.Part->SetVisibility(true);
	}
	for (FPuff& Puff : Puffs)
	{
		if (Puff.Age > Life) { continue; }
		Puff.Age += DeltaSeconds;
		const float Part = Puff.Age / Life;
		if (Part >= 1.f) { Puff.Part->SetVisibility(false); continue; }
		Puff.Part->SetWorldLocation(Puff.Part->GetComponentLocation() + Puff.Drift * DeltaSeconds * (1.f - 0.6f * Part));
		Puff.Part->SetWorldScale3D(FVector(0.4 + 2.6 * FMath::Sqrt(Part)));
		Puff.Part->SetCustomPrimitiveDataFloat(0, 1.f - Part);
	}
}

FText AMMOTrain::GetStationName() const
{
	const int32 Station = Legs.IsValidIndex(Leg) ? (bHalting ? Legs[Leg].From : Legs[Leg].To) : INDEX_NONE;
	return Railway && Railway->Stations.IsValidIndex(Station) ? Railway->Stations[Station].DisplayName : FText();
}

int32 AMMOTrain::FindSeatFor(const AMMOPlayerCharacter& Player) const
{
	if (!bHalting) { return INDEX_NONE; }
	int32 Best = INDEX_NONE;
	double BestDistance = TNumericLimits<double>::Max();
	for (int32 i = 0; i < Seats.Num(); ++i)
	{
		FVector At;
		float Yaw;
		GetSeatTransform(i, At, Yaw);
		const double Distance = FVector::DistSquared(At, Player.GetActorLocation());
		if (!GetRider(i) && Distance < BestDistance) { Best = i; BestDistance = Distance; }
	}
	return Best;
}

double AMMOTrain::GetDistanceTo(const FVector& Location) const
{
	double Best = TNumericLimits<double>::Max();
	for (int32 c = 0; c < CarTransforms.Num(); ++c)
	{
		if (Cars[c].Seats.IsEmpty()) { continue; }
		const FVector Local = CarTransforms[c].InverseTransformPosition(Location);
		Best = FMath::Min(Best, FVector2D(FMath::Max(0.0, FMath::Abs(Local.X) - Cars[c].Length * 0.5), Local.Y).Size());
	}
	return Best;
}

void AMMOTrain::GetSeatTransform(int32 Seat, FVector& OutLocation, float& OutYaw) const
{
	const FTransform At = SeatCar.IsValidIndex(Seat) && CarTransforms.IsValidIndex(SeatCar[Seat]) ? CarTransforms[SeatCar[Seat]] : GetActorTransform();
	const FMMOMountSeat Place = Seats.IsValidIndex(Seat) ? Seats[Seat] : FMMOMountSeat();
	OutLocation = At.TransformPosition(Place.Location);
	OutYaw = At.Rotator().Yaw + Place.Yaw;
}

FVector AMMOTrain::GetStepOffPoint(int32 Seat) const
{
	if (!SeatCar.IsValidIndex(Seat) || !CarTransforms.IsValidIndex(SeatCar[Seat])) { return GetActorLocation(); }
	const FVector Place = Seats[Seat].Location;
	return CarTransforms[SeatCar[Seat]].TransformPosition(FVector(Place.X, Place.Y > 0.0 ? 260.0 : -260.0, 0.0));
}
