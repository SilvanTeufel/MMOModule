// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "World/MMORespawnPoint.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/ArrowComponent.h"
#include "EngineUtils.h"

AMMORespawnPoint::AMMORespawnPoint()
{
	PrimaryActorTick.bCanEverTick = false;
	UArrowComponent* Arrow = CreateDefaultSubobject<UArrowComponent>(TEXT("Arrow"));
	Arrow->ArrowColor = FColor(120, 230, 160);
	Arrow->SetHiddenInGame(true);
	SetRootComponent(Arrow);
}

const AMMORespawnPoint* AMMORespawnPoint::Choose(const AMMOPlayerCharacter& Who)
{
	const FVector At = Who.GetActorLocation();
	const AMMORespawnPoint* Nearest = nullptr;
	for (TActorIterator<AMMORespawnPoint> It(Who.GetWorld()); It; ++It)
	{
		if (It->bEnabled && (!Nearest || FVector::DistSquared(It->GetActorLocation(), At) < FVector::DistSquared(Nearest->GetActorLocation(), At))) { Nearest = *It; }
	}
	if (!Nearest) { return nullptr; }
	TArray<const AMMORespawnPoint*> Free, All;
	for (TActorIterator<AMMORespawnPoint> It(Who.GetWorld()); It; ++It)
	{
		if (!It->bEnabled || It->Place != Nearest->Place) { continue; }
		All.Add(*It);
		bool bTaken = false;
		for (TActorIterator<AMMOPlayerCharacter> Other(Who.GetWorld()); Other && !bTaken; ++Other) { bTaken = *Other != &Who && FVector::DistSquared(Other->GetActorLocation(), It->GetActorLocation()) < FMath::Square(160.0); }
		if (!bTaken) { Free.Add(*It); }
	}
	const TArray<const AMMORespawnPoint*>& From = Free.Num() ? Free : All;
	return From[FMath::RandHelper(From.Num())];
}

FTransform AMMORespawnPoint::GetStand() const
{
	return FTransform(FRotator(0.0, GetActorRotation().Yaw, 0.0), GetActorLocation() + FVector(0.0, 0.0, GetDefault<AMMOPlayerCharacter>()->GetSimpleCollisionHalfHeight() + 4.0));
}
