// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Quests/MMOEscortNpc.h"
#include "Quests/MMOQuestComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/StaticMesh.h"
#include "MMOLog.h"

AMMOEscortNpc::AMMOEscortNpc()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetReplicateMovement(true); // clients see the server-steered position

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	SetRootComponent(Body);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> MeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (MeshFinder.Succeeded())
	{
		Body->SetStaticMesh(MeshFinder.Object);
		Body->SetRelativeScale3D(FVector(0.6f, 0.6f, 1.7f));
	}
}

void AMMOEscortNpc::BeginEscort(AMMOPlayerCharacter* InLeader, UMMOQuestComponent* InOwner, FName InQuestId, const FVector& InDestination)
{
	Leader = InLeader;
	Owner = InOwner;
	QuestId = InQuestId;
	Destination = InDestination;
	Health = MaxHealth;
	bArrived = false;
	bActive = true;
	UE_LOG(LogMMO, Log, TEXT("Escort '%s' started toward %s."), *QuestId.ToString(), *Destination.ToString());
}

void AMMOEscortNpc::ApplyEscortDamage(float Amount)
{
	if (!HasAuthority() || !bActive || Amount <= 0.f)
	{
		return;
	}
	Health -= Amount;
	if (Health <= 0.f)
	{
		bActive = false;
		UE_LOG(LogMMO, Log, TEXT("Escort '%s' died — quest failed."), *QuestId.ToString());
		if (UMMOQuestComponent* O = Owner.Get())
		{
			O->OnEscortFailed(QuestId);
		}
		Destroy();
	}
}

void AMMOEscortNpc::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!HasAuthority() || !bActive)
	{
		return;
	}
	const AMMOPlayerCharacter* L = Leader.Get();
	if (!L)
	{
		return; // leader gone (logout/death) — hold position
	}

	FVector Loc = GetActorLocation();
	const FVector LeaderLoc = L->GetActorLocation();

	// Trail the player: close the horizontal gap when beyond FollowDistance; match the leader's height.
	FVector ToLeader = LeaderLoc - Loc;
	ToLeader.Z = 0.f;
	const float Dist = ToLeader.Size();
	if (Dist > FollowDistance)
	{
		const FVector Step = ToLeader.GetSafeNormal() * FMath::Min(MoveSpeed * DeltaSeconds, Dist - FollowDistance);
		Loc += Step;
	}
	Loc.Z = LeaderLoc.Z;
	SetActorLocation(Loc, false);

	// Arrival: horizontal distance to the destination.
	FVector ToDest = Destination - Loc;
	ToDest.Z = 0.f;
	if (ToDest.Size() <= ArriveRadius)
	{
		bArrived = true;
		bActive = false;
		UE_LOG(LogMMO, Log, TEXT("Escort '%s' reached the destination."), *QuestId.ToString());
		if (UMMOQuestComponent* O = Owner.Get())
		{
			O->OnEscortArrived(QuestId);
		}
		Destroy();
	}
}
