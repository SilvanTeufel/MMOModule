// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Visual/MMOCrowdSubsystem.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Controller/MMOPlayerController.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Settings/MMOModuleSettings.h"
#include "Visual/MMOCrowdBodyComponent.h"
#include "Characters/MMOAppearance.h"
#include "Visual/MMOCrowdLook.h"

namespace
{
	int32 GMMOCrowdMode = 1;
	FAutoConsoleVariableRef CVarMMOCrowdMode(TEXT("MMO.Crowd.Mode"), GMMOCrowdMode,
		TEXT("0 = everybody is a skeletal mesh (for mobs set it at start), 1 = mobs and distant players are instances, 2 = all but the own one are instances, ")
		TEXT("3 = no skeletal meshes at all, server included (experiment; set at start, e.g. -dpcvars=MMO.Crowd.Mode=3)."));
}

bool MMOCrowd::IsWithoutSkeletons()
{
	return GMMOCrowdMode == 3;
}

bool MMOCrowd::AreMobsBaked()
{
	return GMMOCrowdMode != 0;
}

bool UMMOCrowdSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && !IsRunningDedicatedServer() && Super::ShouldCreateSubsystem(Outer);
}

TStatId UMMOCrowdSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UMMOCrowdSubsystem, STATGROUP_Tickables);
}

void UMMOCrowdSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
	Super::OnWorldBeginPlay(InWorld);
	SpawnHandle = InWorld.AddOnActorSpawnedHandler(FOnActorSpawned::FDelegate::CreateUObject(this, &UMMOCrowdSubsystem::LiftFog));
}

void UMMOCrowdSubsystem::Deinitialize()
{
	if (GetWorld()) { GetWorld()->RemoveOnActorSpawnedHandler(SpawnHandle); }
	Super::Deinitialize();
}

void UMMOCrowdSubsystem::LiftFog(AActor* Actor)
{
	if (AUnitBase* Unit = bZone ? Cast<AUnitBase>(Actor) : nullptr) { Unit->EnableFog = false; }
}

void UMMOCrowdSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	const UWorld* World = GetWorld();
	const APlayerController* PC = World->GetNetMode() != NM_DedicatedServer ? World->GetFirstPlayerController() : nullptr;
	if (!PC)
	{
		return;
	}
	if (!bZone && PC->IsA<AMMOPlayerController>()) // an RTS map in the same project keeps its fog
	{
		bZone = true;
		for (TActorIterator<AUnitBase> It(World); It; ++It) { LiftFog(*It); }
	}
	FVector View;
	FRotator Unused;
	PC->GetPlayerViewPoint(View, Unused);

	struct FCandidate { AMMOPlayerCharacter* Player; double Rank; };
	TArray<FCandidate, TInlineAllocator<256>> Others;
	for (TActorIterator<AMMOPlayerCharacter> It(World); It; ++It)
	{
		if ((*It == PC->GetPawn() && !MMOCrowd::IsWithoutSkeletons()) || !It->GetCrowdLook()) { It->SetCrowdBody(false); continue; }
		// Who is already skeletal ranks closer, so nobody flickers at the border.
		Others.Add({ *It, FVector::DistSquared(It->GetActorLocation(), View) * (It->IsCrowdBody() ? 1.0 : 0.72) });
	}
	Others.Sort([](const FCandidate& A, const FCandidate& B) { return A.Rank < B.Rank; });

	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();
	const double RadiusSq = FMath::Square(double(Settings->SkeletalRadius));
	for (TPair<const UMMOCrowdLook*, FBatch>& Batch : Batches)
	{
		Batch.Value.Transforms.Reset();
		Batch.Value.Data.Reset();
	}
	NumInstanced = 0;
	for (int32 i = 0; i < Others.Num(); ++i)
	{
		AMMOPlayerCharacter* Player = Others[i].Player;
		const bool bSkeletal = GMMOCrowdMode == 0
			|| (GMMOCrowdMode == 1 && i < Settings->MaxSkeletalPlayers && Others[i].Rank < RadiusSq);
		Player->SetCrowdBody(!bSkeletal);
		if (bSkeletal || Player->IsHidden()) { continue; }

		const UMMOCrowdLook* Look = Player->GetCrowdLook();
		FBatch& Batch = Batches.FindOrAdd(Look);
		Batch.Transforms.Add(Player->GetMesh()->GetComponentTransform());

		const float Pace = Player->GetVelocity().Size2D();
		const FIntPoint Range = Player->GetMount() ? Look->Sit : Pace < 10.f ? Look->Idle : Pace > Look->RunAbove ? Look->Run : Look->Walk;
		const float Offset = (Player->GetUniqueID() % 97) * 0.13f; // else the crowd marches in step
		Batch.Data.Append({ Offset, 1.f, float(Range.X), float(Range.Y) });
		float Gear[UMMOInventoryComponent::NumLookFloats] = {};
		if (Player->GetInventory()) { Player->GetInventory()->GetLookData(Gear); }
		Batch.Data.Append(Gear, UE_ARRAY_COUNT(Gear));
		float Person[UMMOAppearanceSet::NumFloats] = {};
		if (const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get(); Set && Player->GetAppearance().IsSet()) { Set->Pack(Player->GetAppearance(), Player->GetRace(), Player->GetInventory() && Player->GetInventory()->HidesHair(), Person); }
		Batch.Data.Append(Person, UE_ARRAY_COUNT(Person));
		static_assert(4 + UE_ARRAY_COUNT(Gear) + UE_ARRAY_COUNT(Person) == NumCustomData);
		++NumInstanced;
	}
	AddMobs(DeltaTime);
	Flush();
}

void UMMOCrowdSubsystem::AddBody(UMMOCrowdBodyComponent* Body)
{
	if (MMOCrowd::AreMobsBaked() && Body->Look) { Bodies.AddUnique(Body); }
}

void UMMOCrowdSubsystem::RemoveBody(UMMOCrowdBodyComponent* Body)
{
	Bodies.RemoveSwap(Body);
}

void UMMOCrowdSubsystem::AddMobs(float DeltaTime)
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (const TWeakObjectPtr<UMMOCrowdBodyComponent>& Weak : Bodies)
	{
		UMMOCrowdBodyComponent* Body = Weak.Get();
		const AUnitBase* Unit = Body ? Body->GetUnit() : nullptr;
		if (!Unit || !Unit->GetMesh()) { continue; }
		const FVector4f Frames = Body->Animate(DeltaTime, Now);
		// The host hides the fallen at once, but the body is to be seen falling.
		if (Unit->IsHidden() && !Body->IsDead()) { continue; }

		FBatch& Batch = Batches.FindOrAdd(Body->Look);
		Batch.Transforms.Add(Unit->GetMesh()->GetComponentTransform());
		Batch.Data.Append({ Frames.X, Frames.Y, Frames.Z, Frames.W });
		Batch.Data.AddZeroed(NumCustomData - 4);
		++NumInstanced;
	}
}

void UMMOCrowdSubsystem::Flush()
{
	for (TPair<const UMMOCrowdLook*, FBatch>& Pair : Batches)
	{
		FBatch& Batch = Pair.Value;
		UMMOCrowdLook* Look = const_cast<UMMOCrowdLook*>(Pair.Key);
		if (!Look->Mesh) { continue; }

		TObjectPtr<UInstancedStaticMeshComponent>& Mesh = Meshes.FindOrAdd(Look);
		if (!Mesh)
		{
			if (!Holder)
			{
				FActorSpawnParameters Params;
				Params.ObjectFlags |= RF_Transient;
				Holder = GetWorld()->SpawnActor<AActor>(Params);
				USceneComponent* Root = NewObject<USceneComponent>(Holder);
				Holder->SetRootComponent(Root);
				Root->RegisterComponent();
			}
			Mesh = NewObject<UInstancedStaticMeshComponent>(Holder);
			Mesh->SetStaticMesh(Look->Mesh);
			Mesh->SetNumCustomDataFloats(NumCustomData);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->SetReceivesDecals(false);
			Mesh->SetCastShadow(Look->bCastShadow);
			Mesh->SetupAttachment(Holder->GetRootComponent());
			Mesh->RegisterComponent();
		}

		const int32 Num = Batch.Transforms.Num();
		while (Mesh->GetInstanceCount() > Num) { Mesh->RemoveInstance(Mesh->GetInstanceCount() - 1); }
		while (Mesh->GetInstanceCount() < Num) { Mesh->AddInstance(Batch.Transforms[Mesh->GetInstanceCount()], true); }
		Batch.Sent.SetNum(FMath::Min(Batch.Sent.Num(), Batch.Data.Num()));
		if (Num == 0) { continue; }

		Mesh->BatchUpdateInstancesTransforms(0, Batch.Transforms, true, true, true);
		for (int32 i = 0; i < Num; ++i)
		{
			const TConstArrayView<float> Data(&Batch.Data[i * NumCustomData], NumCustomData);
			const bool bKnown = Batch.Sent.Num() >= (i + 1) * NumCustomData;
			if (!bKnown || FMemory::Memcmp(&Batch.Sent[i * NumCustomData], Data.GetData(), NumCustomData * sizeof(float)) != 0)
			{
				Mesh->SetCustomData(i, Data, true);
			}
		}
		Batch.Sent = Batch.Data;
	}
}
