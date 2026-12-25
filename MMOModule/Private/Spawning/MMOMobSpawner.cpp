// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Spawning/MMOMobSpawner.h"
#include "Spawning/MMOLeashComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "GameModes/RTSGameModeBase.h"
#include "System/MMOServerUnit.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/BillboardComponent.h"
#include "Settings/MMOModuleSettings.h"
#include "Visual/MMOCrowdBodyComponent.h"
#include "Algo/Count.h"
#include "MMOLog.h"

static constexpr float CheckSeconds = 0.5f;

AMMOMobSpawner::AMMOMobSpawner()
{
	PrimaryActorTick.bCanEverTick = false;

	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	SetRootComponent(SceneRoot);

#if WITH_EDITORONLY_DATA
	if (UBillboardComponent* Billboard = CreateDefaultSubobject<UBillboardComponent>(TEXT("Billboard")))
	{
		Billboard->SetupAttachment(SceneRoot);
		Billboard->bIsEditorOnly = true;
	}
#endif

	// Default mob = RTSUnitTemplate's demo unit (the same class the placed test mob uses). Referencing
	// content is allowed; the plugin is untouched. Designers can override MobClass per spawner.
	static ConstructorHelpers::FClassFinder<AUnitBase> MobBP(
		TEXT("/RTSUnitTemplate/RTSUnitTemplate/Blueprints/Characters/BP_UnitBase"));
	if (MobBP.Succeeded())
	{
		MobClass = MobBP.Class;
	}
}

void AMMOMobSpawner::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority())
	{
		return; // server owns the population; clients get mobs via replication
	}

	FNavLocation OnMesh;
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (Nav && !Nav->ProjectPointToNavigation(GetActorLocation(), OnMesh, FVector(SpawnRadius, SpawnRadius, 1000.f)))
	{
		// The host pushes units that stand off the navmesh across the map, and they find no way home.
		UE_LOG(LogMMO, Warning, TEXT("%s stands on no navmesh. Extend the NavMeshBoundsVolume, run Build Paths and save the map."), *GetActorNameOrLabel());
	}

	CheckPlayers();
	GetWorldTimerManager().SetTimer(CheckTimer, this, &AMMOMobSpawner::CheckPlayers, CheckSeconds, true, FMath::FRandRange(0.1f, CheckSeconds));
	GetWorldTimerManager().SetTimer(TopUpTimer, this, &AMMOMobSpawner::TopUp,
		FMath::Max(1.f, RespawnInterval), /*bLoop*/ true);
}

bool AMMOMobSpawner::IsPlayerNear(const FVector& Location, float Distance) const
{
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		const APawn* Pawn = It->IsValid() ? (*It)->GetPawn() : nullptr;
		if (Pawn && FVector::DistSquared2D(Pawn->GetActorLocation(), Location) < FMath::Square(double(Distance))) { return true; }
	}
	return false;
}

int32 AMMOMobSpawner::GetNumAlive() const
{
	return Algo::CountIf(Spawned, [](const TWeakObjectPtr<AUnitBase>& Mob) { return Mob.IsValid() && Mob->GetUnitState() != UnitData::Dead; });
}

void AMMOMobSpawner::CheckPlayers()
{
	const float Radius = UMMOModuleSettings::Get()->MobSleepRadius;
	const bool bNeeded = Radius <= 0.f || IsPlayerNear(GetActorLocation(), Radius + (bAwake ? 1000.f : 0.f));
	LonelySeconds = bNeeded ? 0.f : LonelySeconds + CheckSeconds;
	if (bNeeded && !bAwake)
	{
		bAwake = true;
		TopUp();
	}
	else if (bAwake && LonelySeconds > 5.f)
	{
		bAwake = false;
		// Whoever has been lured away stays until nobody can see it any more.
		for (const TWeakObjectPtr<AUnitBase>& Mob : Spawned)
		{
			if (!Mob.IsValid() || Mob->GetUnitState() == UnitData::Dead) { continue; }
			if (IsPlayerNear(Mob->GetActorLocation(), Radius)) { bAwake = true; continue; }
			Mob->Destroy();
		}
	}
}

void AMMOMobSpawner::TopUp()
{
	// Drop dead / destroyed / despawned mobs from the tracking list.
	Spawned.RemoveAll([](const TWeakObjectPtr<AUnitBase>& Ptr)
	{
		const AUnitBase* U = Ptr.Get();
		return !U || U->GetUnitState() == UnitData::Dead;
	});
	if (bAwake && !GetWorldTimerManager().TimerExists(RefillTimer)) { Refill(); }
}

void AMMOMobSpawner::Refill()
{
	// A failed spawn (no class, no game mode) waits for the next top-up.
	if (bAwake && Spawned.Num() < MaxAlive && SpawnOne() && Spawned.Num() < MaxAlive)
	{
		RefillTimer = GetWorldTimerManager().SetTimerForNextTick(this, &AMMOMobSpawner::Refill);
	}
}

AUnitBase* AMMOMobSpawner::SpawnMob(UWorld* World, TSubclassOf<AUnitBase> Class, const FVector& Location, int32 TeamId,
	TEnumAsByte<UnitData::EState> State, float LeashRadius, const FVector& Home)
{
	ARTSGameModeBase* GameMode = World ? Cast<ARTSGameModeBase>(World->GetAuthGameMode()) : nullptr;
	if (!Class || !GameMode)
	{
		return nullptr;
	}

	const FTransform Xf(Location);

	// The RTS runtime-spawn recipe (mirrors AUnitSpawnPlatform::SpawnUnit).
	AUnitBase* Unit = Cast<AUnitBase>(UGameplayStatics::BeginDeferredActorSpawnFromClass(
		World, Class, Xf, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn));
	if (!Unit)
	{
		return nullptr;
	}

	// Set team/state BEFORE FinishSpawning so the unit BP's BeginPlay (which builds the Mass entity)
	// already sees the correct values.
	Unit->TeamId = TeamId;
	Unit->SetMeshRotationServer();
	Unit->UnitState = State;
	Unit->UnitStatePlaceholder = State;
	const UMMOCrowdBodyComponent* Baked = AActor::GetActorClassDefaultComponent<UMMOCrowdBodyComponent>(Class);
	if (MMOCrowd::IsWithoutSkeletons() || (MMOCrowd::AreMobsBaked() && Baked && Baked->Look)) { Unit->bUseSkeletalMovement = false; } // replicated, the clients follow

	UGameplayStatics::FinishSpawningActor(Unit, Xf);

	Unit->InitializeAttributes();
	GameMode->AddUnitIndexAndAssignToAllUnitsArray(Unit); // assigns replicated UnitIndex + registers
	Unit->ScheduleDelayedNavigationUpdate();
	MMOServerUnit::Reduce(*Unit);
	if (LeashRadius > 0.f)
	{
		UMMOLeashComponent* Leash = NewObject<UMMOLeashComponent>(Unit);
		Leash->Home = Home;
		Leash->Radius = LeashRadius;
		Leash->RegisterComponent();
	}
	return Unit;
}

AUnitBase* AMMOMobSpawner::SpawnOne()
{
	const FVector Base = GetActorLocation();
	const FVector Loc(
		Base.X + FMath::FRandRange(-SpawnRadius, SpawnRadius),
		Base.Y + FMath::FRandRange(-SpawnRadius, SpawnRadius),
		Base.Z + SpawnZOffset);

	AUnitBase* Unit = SpawnMob(GetWorld(), MobClass, Loc, MobTeamId, InitialState, LeashRadius, Base);
	if (Unit)
	{
		Spawned.Add(Unit);
		UE_LOG(LogMMO, Log, TEXT("%s spawned mob %s (team %d, idx %d). Alive=%d/%d"),
			*GetName(), *Unit->GetName(), MobTeamId, Unit->UnitIndex, Spawned.Num(), MaxAlive);
	}
	return Unit;
}
