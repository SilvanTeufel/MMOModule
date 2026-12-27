// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Professions/MMOResourceNode.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Kismet/GameplayStatics.h"
#include "MMOLog.h"
#include "Net/UnrealNetwork.h"
#include "Professions/MMOProfessionComponent.h"
#include "Settings/MMOModuleSettings.h"
#include "TimerManager.h"
#include "World/MMOItemPickup.h"
#include "Visual/MMOSoundSet.h"

namespace
{
	/** From the last blow until the crown is on the ground. */
	constexpr float FallSeconds = 1.9f;
	/** How long the felled tree stays there. */
	constexpr float LieSeconds = 5.f;
	/** Small enough to be nowhere, large enough not to be a broken matrix. */
	constexpr double Nothing = 0.001;

	double ServerTime(const UWorld* World)
	{
		const AGameStateBase* State = World ? World->GetGameState() : nullptr;
		return State ? State->GetServerWorldTimeSeconds() : World ? World->GetTimeSeconds() : 0.0;
	}
}

AMMOResourceNode::AMMOResourceNode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = true;
	SetNetUpdateFrequency(4.f);
	SetNetCullDistanceSquared(FMath::Square(9000.f));
	NetDormancy = DORM_Initial; // most of them never change

	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(Root);
	auto Mesh = [this](const TCHAR* Name, USceneComponent* Parent, bool bSolid)
	{
		UStaticMeshComponent* Made = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Made->SetupAttachment(Parent);
		Made->SetCanEverAffectNavigation(false); // the navmesh is stored in the map and does not know them
		Made->SetCollisionProfileName(bSolid ? TEXT("BlockAll") : TEXT("NoCollision"));
		return Made;
	};
	Whole = Mesh(TEXT("Whole"), Root, true);
	Rest = Mesh(TEXT("Rest"), Root, true);
	Hinge = CreateDefaultSubobject<USceneComponent>(TEXT("Hinge"));
	Hinge->SetupAttachment(Root);
	Top = Mesh(TEXT("Top"), Hinge, false);
}

void AMMOResourceNode::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMOResourceNode, bGone);
	DOREPLIFETIME(AMMOResourceNode, FallYaw);
	DOREPLIFETIME(AMMOResourceNode, GoneAt);
	DOREPLIFETIME(AMMOResourceNode, TreeKind);
}

const TArray<FMMOTreeKind>& AMMOResourceNode::Kinds()
{
	static const TArray<FMMOTreeKind> None;
	const UClass* Class = UMMOModuleSettings::Get()->TreeClass.LoadSynchronous();
	return Class ? Class->GetDefaultObject<AMMOResourceNode>()->TreeKinds : None;
}

void AMMOResourceNode::BeginPlay()
{
	Super::BeginPlay();
	if (TreeKind != INDEX_NONE) { OnRep_Tree(); }
	Refresh();
}

void AMMOResourceNode::EndPlay(const EEndPlayReason::Type Reason)
{
	ReturnInstance();
	Super::EndPlay(Reason);
}

float AMMOResourceNode::GetWorkSeconds() const
{
	return Kind == EMMOWork::Herb ? PickSeconds : Strikes * UMMOProfessionComponent::StrikeSeconds;
}

// ---- Trees of the scenery -----------------------------------------------------------------------

bool AMMOResourceNode::FindTree(const UWorld& World, const FVector& Near, float Reach, FTransform& Out, int32& OutKind)
{
	const TArray<FMMOTreeKind>& All = Kinds();
	if (All.IsEmpty()) { return false; }
	TArray<FOverlapResult> Found;
	World.OverlapMultiByObjectType(Found, Near, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(Reach));
	double Best = FMath::Square(double(Reach) + 60.0);
	bool bFound = false;
	for (const FOverlapResult& Each : Found)
	{
		const UInstancedStaticMeshComponent* Trees = Cast<UInstancedStaticMeshComponent>(Each.GetComponent());
		if (!Trees || !Trees->GetStaticMesh() || !Trees->IsValidInstance(Each.ItemIndex)) { continue; }
		const int32 Which = All.IndexOfByPredicate([Trees](const FMMOTreeKind& K) { return K.Whole.Get() == Trees->GetStaticMesh(); });
		FTransform At;
		if (Which == INDEX_NONE || !Trees->GetInstanceTransform(Each.ItemIndex, At, true) || At.GetScale3D().X < 0.05) { continue; }
		const double Distance = FVector::DistSquared2D(At.GetLocation(), Near);
		if (Distance < Best) { Best = Distance; Out = At; OutKind = Which; bFound = true; }
	}
	return bFound;
}

AMMOResourceNode* AMMOResourceNode::MakeTree(UWorld& World, const FTransform& Where, int32 Kind)
{
	const TArray<FMMOTreeKind>& All = Kinds();
	UClass* Class = UMMOModuleSettings::Get()->TreeClass.LoadSynchronous();
	if (!Class || !All.IsValidIndex(Kind)) { return nullptr; }
	AMMOResourceNode* Node = World.SpawnActorDeferred<AMMOResourceNode>(Class, Where, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Node) { return nullptr; }
	Node->TreeKind = int8(Kind);
	Node->Kind = EMMOWork::Chop;
	Node->Skill = All[Kind].Skill;
	Node->NetDormancy = DORM_Awake;
	Node->FinishSpawning(Where);
	return Node;
}

void AMMOResourceNode::OnRep_Tree()
{
	const TArray<FMMOTreeKind>& All = Kinds();
	if (!All.IsValidIndex(TreeKind) || !HasActorBegunPlay() && !IsActorBeginningPlay()) { return; }
	const FMMOTreeKind& Tree = All[TreeKind];
	Kind = EMMOWork::Chop;
	InteractRadius = 150.f;
	ItemId = Tree.ItemId;
	Skill = Tree.Skill;
	CutHeight = Tree.CutHeight;
	WholeMesh = Tree.Whole.LoadSynchronous();
	RestMesh = Tree.Stump.LoadSynchronous();
	TopMesh = Tree.Top.LoadSynchronous();
	TakeInstance();
	Refresh();
}

void AMMOResourceNode::TakeInstance()
{
	if (Scenery.IsValid()) { return; }
	// By place, not by number: nothing guarantees the same order on every machine.
	TArray<FOverlapResult> Found;
	GetWorld()->OverlapMultiByObjectType(Found, GetActorLocation() + FVector(0.0, 0.0, 100.0), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(120.f));
	for (const FOverlapResult& Each : Found)
	{
		UInstancedStaticMeshComponent* Trees = Cast<UInstancedStaticMeshComponent>(Each.GetComponent());
		FTransform At;
		if (!Trees || Trees->GetStaticMesh() != WholeMesh || !Trees->GetInstanceTransform(Each.ItemIndex, At, true) || FVector::DistSquared(At.GetLocation(), GetActorLocation()) > 900.0) { continue; }
		Scenery = Trees;
		Instance = Each.ItemIndex;
		InstanceAt = At;
		FTransform Away = At;
		Away.SetScale3D(FVector(Nothing));
		Trees->UpdateInstanceTransform(Instance, Away, true, true, true);
		SetActorScale3D(At.GetScale3D()); // the scale does not come with the spawn over the network
		return;
	}
	UE_LOG(LogMMO, Verbose, TEXT("Tree at %s: no instance there."), *GetActorLocation().ToCompactString());
}

void AMMOResourceNode::ReturnInstance()
{
	if (UInstancedStaticMeshComponent* Trees = Scenery.Get(); Trees && !GetWorld()->bIsTearingDown) { Trees->UpdateInstanceTransform(Instance, InstanceAt, true, true, true); }
	Scenery = nullptr;
}

void AMMOResourceNode::SetWorker(AMMOPlayerCharacter* Who)
{
	Worker = Who;
	// A tree of the scenery nobody works at any more becomes scenery again.
	if (TreeKind != INDEX_NONE && !bGone) { SetLifeSpan(Who ? 0.f : 15.f); }
}

// ---- Gathering ----------------------------------------------------------------------------------

void AMMOResourceNode::Harvest(AMMOPlayerCharacter& By)
{
	if (!HasAuthority() || bGone) { return; }
	Worker = nullptr;
	SetLifeSpan(0.f);
	SetNetDormancy(DORM_Awake);
	const FVector Away = GetActorLocation() - By.GetActorLocation();
	FallYaw = float(FMath::RadiansToDegrees(FMath::Atan2(Away.Y, Away.X))) + FMath::FRandRange(-20.f, 20.f);
	GoneAt = float(ServerTime(GetWorld()));
	bGone = true;
	OnRep_Gone();
	ForceNetUpdate();
	GetWorldTimerManager().SetTimer(RegrowTimer, this, &AMMOResourceNode::Regrow, FMath::Max(RespawnSeconds, FallSeconds + LieSeconds + 1.f), false);
	SetInstigator(&By);
	if (Kind == EMMOWork::Chop) { GetWorldTimerManager().SetTimer(LootTimer, this, &AMMOResourceNode::DropWood, FallSeconds, false); return; }
	By.GetProfessions()->AddMaterial(ItemId, FMath::RandRange(MinCount, FMath::Max(MinCount, MaxCount)));
	if (!RareItemId.IsNone() && FMath::FRand() < RareChance) { By.GetProfessions()->AddMaterial(RareItemId, 1); }
}

void AMMOResourceNode::DropWood()
{
	UClass* Class = PickupClass ? PickupClass.Get() : AMMOItemPickup::StaticClass();
	const FVector Way = FRotator(0.f, FallYaw, 0.f).Vector();
	// In reach of whoever stands at the stump, beside the trunk.
	FTransform At(GetActorLocation() + Way * 190.0 + FVector(-Way.Y, Way.X, 0.0) * 70.0);
	FHitResult Hit;
	if (GetWorld()->LineTraceSingleByObjectType(Hit, At.GetLocation() + FVector(0.0, 0.0, 250.0), At.GetLocation() - FVector(0.0, 0.0, 600.0), FCollisionObjectQueryParams(ECC_WorldStatic))) { At.SetLocation(Hit.ImpactPoint); }
	AMMOItemPickup* Wood = GetWorld()->SpawnActorDeferred<AMMOItemPickup>(Class, At, nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (!Wood) { return; }
	Wood->ItemId = ItemId;
	Wood->Count = FMath::RandRange(MinCount, FMath::Max(MinCount, MaxCount));
	Wood->RespawnSeconds = 0.f;
	Wood->Reserve(Cast<AMMOPlayerCharacter>(GetInstigator()), 30.f);
	Wood->SetLifeSpan(120.f);
	Wood->FinishSpawning(At);
}

void AMMOResourceNode::Regrow()
{
	bGone = false;
	OnRep_Gone();
	ForceNetUpdate();
	if (TreeKind != INDEX_NONE) { SetLifeSpan(4.f); } // the instance takes over
	else { SetNetDormancy(DORM_DormantAll); }
}

void AMMOResourceNode::OnRep_Gone()
{
	const bool bFresh = bGone && ServerTime(GetWorld()) - GoneAt < FallSeconds + 1.0;
	bFalling = bGone && Kind == EMMOWork::Chop && TopMesh && bFresh && GetNetMode() != NM_DedicatedServer;
	bCrashed = false;
	Angle = 0.f;
	Speed = 4.f;
	Grown = bGone ? 0.f : 0.02f;
	if (bFalling && FallSound) { UGameplayStatics::PlaySoundAtLocation(this, UMMOSoundSet::Pick(FallSound), GetActorLocation() + FVector(0.0, 0.0, 200.0)); }
	Refresh();
}

void AMMOResourceNode::Refresh()
{
	if (Whole->GetStaticMesh() != WholeMesh) { Whole->SetStaticMesh(WholeMesh); }
	if (Rest->GetStaticMesh() != RestMesh) { Rest->SetStaticMesh(RestMesh); }
	if (Top->GetStaticMesh() != TopMesh) { Top->SetStaticMesh(TopMesh); }
	Whole->SetVisibility(!bGone);
	Whole->SetCollisionEnabled(bGone || Kind == EMMOWork::Herb ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryAndPhysics);
	Rest->SetVisibility(bGone && RestMesh);
	Rest->SetCollisionEnabled(bGone && RestMesh && Kind != EMMOWork::Herb ? ECollisionEnabled::QueryAndPhysics : ECollisionEnabled::NoCollision);
	Top->SetVisibility(bFalling);
	if (bFalling)
	{
		// The far edge of the cut is the hinge.
		const FVector Way = FRotator(0.f, FallYaw - GetActorRotation().Yaw, 0.f).Vector();
		Hinge->SetRelativeLocation(Way * 18.0 + FVector(0.0, 0.0, CutHeight));
		Hinge->SetRelativeRotation(FRotator::ZeroRotator);
		Top->SetRelativeLocation(-Hinge->GetRelativeLocation());
		Top->SetRelativeScale3D(FVector::OneVector);
	}
	SetActorTickEnabled(GetNetMode() != NM_DedicatedServer && (bFalling || Shake > 0.f || (!bGone && Grown < 1.f)));
}

// ---- What one sees ------------------------------------------------------------------------------

void AMMOResourceNode::ShowStrike(const FVector& From)
{
	const FVector Way = (GetActorLocation() - From).GetSafeNormal2D();
	ShakeAxis = GetActorTransform().InverseTransformVectorNoScale(FVector(-Way.Y, Way.X, 0.0));
	Shake = 1.f;
	SetActorTickEnabled(true);
}

void AMMOResourceNode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (Shake > 0.f)
	{
		Shake = FMath::Max(0.f, Shake - DeltaSeconds * 2.2f);
		const float Swing = (Kind == EMMOWork::Chop ? 0.9f : 0.5f) * Shake * Shake * FMath::Sin((1.f - Shake) * 26.f);
		Whole->SetRelativeRotation(FQuat(ShakeAxis, FMath::DegreesToRadians(Swing)));
	}
	if (!bGone && Grown < 1.f)
	{
		Grown = FMath::Min(1.f, Grown + DeltaSeconds / 2.5f);
		Whole->SetRelativeScale3D(FVector(FMath::InterpEaseOut(0.02f, 1.f, Grown, 2.f)));
	}
	if (bFalling)
	{
		const double Age = ServerTime(GetWorld()) - GoneAt;
		if (!bCrashed || Speed != 0.f)
		{
			// A pole that tips over: slowly at first, then faster and faster.
			Speed += 165.f * FMath::Sin(FMath::DegreesToRadians(FMath::Max(3.f, Angle))) * DeltaSeconds;
			Angle += Speed * DeltaSeconds;
			constexpr float Ground = 86.f; // the crown keeps the trunk a little off the ground
			if (Angle >= Ground)
			{
				Angle = Ground;
				if (!bCrashed && CrashSound) { UGameplayStatics::PlaySoundAtLocation(this, UMMOSoundSet::Pick(CrashSound), GetActorLocation() + FRotator(0.f, FallYaw, 0.f).Vector() * 300.0); }
				bCrashed = true;
				Speed = Speed > 25.f ? -0.16f * Speed : 0.f; // bounces once or twice
			}
		}
		const FVector Way = FRotator(0.f, FallYaw - GetActorRotation().Yaw, 0.f).Vector();
		Hinge->SetRelativeRotation(FQuat(FVector(-Way.Y, Way.X, 0.0), FMath::DegreesToRadians(Angle)));
		if (Age > FallSeconds + LieSeconds)
		{
			const float Left = 1.f - float(Age - FallSeconds - LieSeconds);
			Top->SetRelativeScale3D(FVector(FMath::Max(0.01f, Left), FMath::Max(0.01f, Left), 1.f));
			if (Left <= 0.f) { bFalling = false; Top->SetVisibility(false); }
		}
	}
	if (!bFalling && Shake <= 0.f && (bGone || Grown >= 1.f)) { SetActorTickEnabled(false); }
}
