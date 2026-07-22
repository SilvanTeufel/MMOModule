// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Spawning/MMOMobSpawner.h"
#include "Characters/Unit/UnitBase.h"
#include "GameModes/RTSGameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/BillboardComponent.h"
#include "MMOLog.h"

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

	TopUp();
	GetWorldTimerManager().SetTimer(TopUpTimer, this, &AMMOMobSpawner::TopUp,
		FMath::Max(1.f, RespawnInterval), /*bLoop*/ true);
}

void AMMOMobSpawner::TopUp()
{
	if (!HasAuthority())
	{
		return;
	}

	// Drop dead / destroyed / despawned mobs from the tracking list.
	Spawned.RemoveAll([](const TWeakObjectPtr<AUnitBase>& Ptr)
	{
		const AUnitBase* U = Ptr.Get();
		return !U || U->GetUnitState() == UnitData::Dead;
	});

	int32 Guard = 0;
	while (Spawned.Num() < MaxAlive && Guard++ < 32)
	{
		if (!SpawnOne())
		{
			break; // spawn failed (no class / no game mode) — don't spin
		}
	}
}

AUnitBase* AMMOMobSpawner::SpawnOne()
{
	if (!MobClass)
	{
		return nullptr;
	}

	ARTSGameModeBase* GameMode = GetWorld() ? Cast<ARTSGameModeBase>(GetWorld()->GetAuthGameMode()) : nullptr;
	if (!GameMode)
	{
		return nullptr;
	}

	const FVector Base = GetActorLocation();
	const FVector Loc(
		Base.X + FMath::FRandRange(-SpawnRadius, SpawnRadius),
		Base.Y + FMath::FRandRange(-SpawnRadius, SpawnRadius),
		Base.Z + SpawnZOffset);

	FTransform Xf;
	Xf.SetLocation(Loc);

	// The RTS runtime-spawn recipe (mirrors AUnitSpawnPlatform::SpawnUnit).
	AUnitBase* Unit = Cast<AUnitBase>(UGameplayStatics::BeginDeferredActorSpawnFromClass(
		this, MobClass, Xf, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn));
	if (!Unit)
	{
		return nullptr;
	}

	// Set team/state BEFORE FinishSpawning so the unit BP's BeginPlay (which builds the Mass entity)
	// already sees the correct values.
	Unit->TeamId = MobTeamId;
	Unit->SetMeshRotationServer();
	Unit->UnitState = InitialState;
	Unit->UnitStatePlaceholder = InitialState;

	UGameplayStatics::FinishSpawningActor(Unit, Xf);

	Unit->InitializeAttributes();
	GameMode->AddUnitIndexAndAssignToAllUnitsArray(Unit); // assigns replicated UnitIndex + registers
	Unit->ScheduleDelayedNavigationUpdate();

	Spawned.Add(Unit);
	UE_LOG(LogMMO, Log, TEXT("%s spawned mob %s (team %d, idx %d). Alive=%d/%d"),
		*GetName(), *Unit->GetName(), MobTeamId, Unit->UnitIndex, Spawned.Num(), MaxAlive);
	return Unit;
}
