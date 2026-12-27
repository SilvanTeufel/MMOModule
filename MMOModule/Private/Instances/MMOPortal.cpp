// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Instances/MMOPortal.h"
#include "Components/AudioComponent.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "Visual/MMOSoundSet.h"

AMMOPortal::AMMOPortal()
{
	PrimaryActorTick.bCanEverTick = false;
	// Part of the map on every machine. Its name goes over the network, nothing else has to.
	bReplicates = false;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Frame = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Frame"));
	Frame->SetupAttachment(Root);
	Surface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Surface"));
	Surface->SetupAttachment(Root);
	Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Surface->SetCanEverAffectNavigation(false);
	Surface->SetCastShadow(false);
	Hum = CreateDefaultSubobject<UAudioComponent>(TEXT("Hum"));
	Hum->SetupAttachment(Root);
	Hum->SetRelativeLocation(FVector(0.0, 0.0, 200.0));
	Hum->bAutoActivate = false;
	Hum->bAllowSpatialization = true;
	Hum->bOverrideAttenuation = true;
	Hum->AttenuationOverrides.AttenuationShapeExtents = FVector(200.0);
	Hum->AttenuationOverrides.FalloffDistance = 1400.f;
	Hum->SetVolumeMultiplier(0.5f);
}

void AMMOPortal::BeginPlay()
{
	Super::BeginPlay();
	SetNetAddressable(); // for the interact request of a client
	if (HumSound && GetNetMode() != NM_DedicatedServer) { Hum->SetSound(UMMOSoundSet::Pick(HumSound)); Hum->Play(); }
}

AMMOPortal* AMMOPortal::FindNear(const AActor& Who, EMMOPortalKind Kind, float Slack)
{
	for (TActorIterator<AMMOPortal> It(Who.GetWorld()); It; ++It)
	{
		if (It->Kind == Kind && FVector::Dist2D(It->GetActorLocation(), Who.GetActorLocation()) <= It->InteractRadius + Slack) { return *It; }
	}
	return nullptr;
}
