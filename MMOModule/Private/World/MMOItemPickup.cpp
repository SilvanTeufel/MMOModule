// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "World/MMOItemPickup.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "UObject/ConstructorHelpers.h"
#include "MMOLog.h"

AMMOItemPickup::AMMOItemPickup()
{
	PrimaryActorTick.bCanEverTick = true;
	bReplicates = true;
	SetNetUpdateFrequency(5.f);
	SetNetCullDistanceSquared(FMath::Square(6000.f));

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	Display = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Display"));
	Display->SetupAttachment(Root);
	Display->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Display->SetCanEverAffectNavigation(false);
	Display->SetRelativeLocation(FVector(0.f, 0.f, 60.f));
	Display->SetRelativeScale3D(FVector(0.35f));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (Cube.Succeeded()) { Display->SetStaticMesh(Cube.Object); }
}

void AMMOItemPickup::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMOItemPickup, ItemId);
	DOREPLIFETIME(AMMOItemPickup, Count);
	DOREPLIFETIME(AMMOItemPickup, bTaken);
}

void AMMOItemPickup::BeginPlay()
{
	Super::BeginPlay();
	SetActorTickEnabled(GetNetMode() != NM_DedicatedServer);
}

void AMMOItemPickup::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	const float Time = GetWorld()->GetTimeSeconds();
	const FRotator Turn(20.f, 60.f * Time, 0.f);
	Display->SetRelativeLocationAndRotation(FVector(0.f, 0.f, 60.f + 8.f * FMath::Sin(2.f * Time)) - Turn.RotateVector(Middle), Turn);

	if (!bColoured)
	{
		// The item table hangs on the player, who may arrive after this actor.
		const APlayerController* PC = GetWorld()->GetFirstPlayerController();
		const AMMOPlayerCharacter* Player = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
		if (Player && Player->GetInventory())
		{
			const FMMOItemDef Item = Player->GetInventory()->GetItemDef(ItemId);
			if (UStaticMesh* Model = Item.Parts.Num() ? Item.Parts[0].Mesh : nullptr)
			{
				// The thing itself, in a handy size and turning around its own middle.
				const FBoxSphereBounds Bounds = Model->GetBounds();
				const float Scale = 45.f / FMath::Max(1.f, float(Bounds.BoxExtent.GetMax()));
				Display->EmptyOverrideMaterials();
				Display->SetStaticMesh(Model);
				Display->SetRelativeScale3D(FVector(Scale));
				Middle = Bounds.Origin * Scale;
				const float Look[] = { Item.Look.Color.R, Item.Look.Color.G, Item.Look.Color.B, Item.Look.Metallic, Item.Look.Roughness, Item.Look.Glow, float(Item.Look.Pattern), 1.f };
				for (int32 i = 0; i < UE_ARRAY_COUNT(Look); ++i) { Display->SetCustomPrimitiveDataFloat(i, Look[i]); }
			}
			else
			{
				const FLinearColor Color = MMOGetRarityColor(Item.Rarity);
				Display->SetCustomPrimitiveDataVector3(0, FVector(Color.R, Color.G, Color.B));
			}
			bColoured = true;
		}
	}
}

void AMMOItemPickup::Reserve(AMMOPlayerCharacter* For, float Seconds)
{
	ReservedFor = For;
	ReservedUntil = GetWorld()->GetTimeSeconds() + Seconds;
}

bool AMMOItemPickup::Collect(AMMOPlayerCharacter* Player)
{
	if (Player && ReservedFor.IsValid() && ReservedFor != Player && GetWorld()->GetTimeSeconds() < ReservedUntil)
	{
		Player->Client_Notice(NSLOCTEXT("MMO", "NotYours", "That belongs to somebody else"));
		return false;
	}
	FText Why;
	if (!HasAuthority() || bTaken || !Player || !Player->GetInventory() || Player->IsMMODead()
		|| FVector::Dist2D(Player->GetActorLocation(), GetActorLocation()) > InteractRadius + 100.f
		|| !Player->GetInventory()->Give(ItemId, FMath::Max(1, Count), Why))
	{
		if (Player && !Why.IsEmpty()) { Player->Client_Notice(Why); }
		return false;
	}
	bTaken = true;
	OnRep_Taken();
	ForceNetUpdate();
	UE_LOG(LogMMO, Log, TEXT("%s picked up %s."), *Player->GetName(), *ItemId.ToString());
	if (RespawnSeconds <= 0.f) { SetLifeSpan(2.f); }
	else
	{
		GetWorldTimerManager().SetTimer(RespawnTimer, this, &AMMOItemPickup::Restore, RespawnSeconds, false);
	}
	return true;
}

void AMMOItemPickup::Restore()
{
	bTaken = false;
	OnRep_Taken();
	ForceNetUpdate();
}

void AMMOItemPickup::OnRep_Taken()
{
	Display->SetVisibility(!bTaken, true);
}
