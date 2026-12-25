// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "World/MMORailway.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SplineComponent.h"

AMMORailway::AMMORailway()
{
	Route = CreateDefaultSubobject<USplineComponent>(TEXT("Route"));
	SetRootComponent(Route);
	Route->SetMobility(EComponentMobility::Static);
	Route->SetClosedLoop(true);
	Track = CreateDefaultSubobject<UInstancedStaticMeshComponent>(TEXT("Track"));
	Track->SetupAttachment(Route);
	Track->SetMobility(EComponentMobility::Static);
	Track->SetCollisionProfileName(TEXT("NoCollision"));
	Track->SetCanEverAffectNavigation(false);
}

void AMMORailway::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	LayTrack();
}

void AMMORailway::SetRoute(const TArray<FVector>& Points)
{
	Route->SetSplinePoints(Points, ESplineCoordinateSpace::World, false);
	Route->SetClosedLoop(true, true);
	LayTrack();
}

FVector AMMORailway::GetPoint(double Distance) const
{
	const double Length = GetLength();
	return Route->GetLocationAtDistanceAlongSpline(float(Length > 1.0 ? Distance - Length * FMath::FloorToDouble(Distance / Length) : 0.0), ESplineCoordinateSpace::World);
}

double AMMORailway::GetLength() const
{
	return Route->GetSplineLength();
}

TArray<TPair<double, int32>> AMMORailway::FindStops() const
{
	TArray<TPair<double, int32>> Stops;
	const double Length = GetLength(), Step = 100.0;
	const int32 Num = int32(Length / Step);
	for (int32 s = 0; s < Stations.Num() && Num > 4; ++s)
	{
		const FVector At = GetActorTransform().TransformPosition(Stations[s].Location);
		// Every pass: a local minimum of the distance that is close enough to count.
		auto Away = [&](int32 i) { return FVector::Dist2D(GetPoint(i * Step), At); };
		double Before = Away(-1), Here = Away(0);
		for (int32 i = 0; i < Num; ++i)
		{
			const double Next = Away(i + 1);
			if (Here < 1000.0 && Here <= Before && Here < Next) { Stops.Add({ i * Step, s }); }
			Before = Here;
			Here = Next;
		}
	}
	Stops.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
	return Stops;
}

void AMMORailway::LayTrack()
{
	Track->ClearInstances();
	Track->SetStaticMesh(TrackMesh);
	const double Length = GetLength();
	if (!TrackMesh || Length < TrackLength) { return; }
	const int32 Num = FMath::RoundToInt(Length / TrackLength);
	const double Step = Length / Num, Near = Step * 0.6;
	TArray<FTransform> Pieces;
	TMultiMap<FIntPoint, FVector> Laid;
	for (int32 i = 0; i < Num; ++i)
	{
		const FVector From = GetPoint(i * Step), To = GetPoint((i + 1) * Step), Middle = (From + To) * 0.5;
		const FIntPoint Cell(FMath::FloorToInt(Middle.X / 1000.0), FMath::FloorToInt(Middle.Y / 1000.0));
		bool bThere = false;
		for (int32 x = -1; x <= 1 && !bThere; ++x)
		{
			for (int32 y = -1; y <= 1 && !bThere; ++y)
			{
				for (auto It = Laid.CreateConstKeyIterator(Cell + FIntPoint(x, y)); It; ++It) { bThere |= FVector::DistSquared(It.Value(), Middle) < Near * Near; }
			}
		}
		if (bThere) { continue; }
		Laid.Add(Cell, Middle);
		Pieces.Add(FTransform((To - From).Rotation(), From, FVector((To - From).Size() / TrackLength, 1.0, 1.0)));
	}
	Track->AddInstances(Pieces, false, true);
}
