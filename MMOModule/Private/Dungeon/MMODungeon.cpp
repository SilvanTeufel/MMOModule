// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Dungeon/MMODungeon.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Party/MMOPartyComponent.h"
#include "Progression/MMOProgressionComponent.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Components/WeaponComponent.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "GameModes/RTSGameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "TimerManager.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

AMMODungeon::AMMODungeon()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true;

	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	SetRootComponent(Trigger);
	Trigger->InitSphereRadius(400.f);
	Trigger->SetCollisionProfileName(TEXT("OverlapAllDynamic"));

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Trigger);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	static ConstructorHelpers::FObjectFinder<UStaticMesh> MeshFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
	if (MeshFinder.Succeeded())
	{
		Body->SetStaticMesh(MeshFinder.Object);
		Body->SetRelativeScale3D(FVector(2.f, 2.f, 0.5f));
	}

	// Default the mobs to RTSUnitTemplate's BP_UnitBase (exact path — same as AMMOMobSpawner).
	static ConstructorHelpers::FClassFinder<AUnitBase> UnitBP(
		TEXT("/RTSUnitTemplate/RTSUnitTemplate/Blueprints/Characters/BP_UnitBase"));
	if (UnitBP.Succeeded())
	{
		MobClass = UnitBP.Class;
		BossClass = UnitBP.Class;
	}
}

void AMMODungeon::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMODungeon, bActive);
	DOREPLIFETIME(AMMODungeon, CurrentWave);
	DOREPLIFETIME(AMMODungeon, bBossPhase);
}

void AMMODungeon::BeginPlay()
{
	Super::BeginPlay();
	if (HasAuthority())
	{
		Trigger->OnComponentBeginOverlap.AddDynamic(this, &AMMODungeon::OnTriggerBegin);
	}
}

void AMMODungeon::OnTriggerBegin(UPrimitiveComponent*, AActor* OtherActor, UPrimitiveComponent*, int32, bool, const FHitResult&)
{
	if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(OtherActor))
	{
		StartDungeon(Player);
	}
}

void AMMODungeon::StartDungeon(AMMOPlayerCharacter* InStarter)
{
	if (!HasAuthority() || bActive || !InStarter)
	{
		return;
	}
	Starter = InStarter;
	EncounterCenter = InStarter->GetActorLocation(); // spawn on the player's ground, not the (maybe-floating) actor
	bActive = true;
	bBossPhase = false;
	CurrentWave = 1;
	bPhaseEngaged = false;
	UE_LOG(LogMMO, Log, TEXT("Dungeon '%s' started by %s (%d waves)."), *GetName(), *InStarter->GetName(), NumWaves);
	SpawnWave(/*bBoss*/false);
	GetWorldTimerManager().SetTimer(PollTimer, this, &AMMODungeon::Poll, 0.5f, true);
}

void AMMODungeon::SpawnOne(TSubclassOf<AUnitBase> Class)
{
	ARTSGameModeBase* GameMode = GetWorld() ? Cast<ARTSGameModeBase>(GetWorld()->GetAuthGameMode()) : nullptr;
	if (!Class || !GameMode)
	{
		return;
	}
	const FVector Base = EncounterCenter;
	const FVector Loc(Base.X + FMath::FRandRange(-SpawnRadius, SpawnRadius),
		Base.Y + FMath::FRandRange(-SpawnRadius, SpawnRadius), Base.Z + 120.f);
	FTransform Xf; Xf.SetLocation(Loc);

	AUnitBase* Unit = Cast<AUnitBase>(UGameplayStatics::BeginDeferredActorSpawnFromClass(
		this, Class, Xf, ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn));
	if (!Unit)
	{
		return;
	}
	Unit->Tags.Add(FName("MMODungeonMob")); // tag so completion-counting is exact (no pointer/proximity guessing)
	Unit->TeamId = MobTeamId;
	Unit->SetMeshRotationServer();
	Unit->UnitState = UnitData::Patrol;
	Unit->UnitStatePlaceholder = UnitData::Patrol;
	UGameplayStatics::FinishSpawningActor(Unit, Xf);
	Unit->InitializeAttributes();
	GameMode->AddUnitIndexAndAssignToAllUnitsArray(Unit);
	Unit->ScheduleDelayedNavigationUpdate();
}

void AMMODungeon::SpawnWave(bool bBoss)
{
	const int32 Count = bBoss ? 1 : MobsPerWave;
	const TSubclassOf<AUnitBase> Class = bBoss ? (BossClass ? BossClass : MobClass) : MobClass;
	bPhaseEngaged = false; // wait until these mobs are seen alive before this phase can complete
	for (int32 i = 0; i < Count; ++i)
	{
		SpawnOne(Class);
	}
	UE_LOG(LogMMO, Log, TEXT("Dungeon '%s': %s spawned (%d units)."), *GetName(), bBoss ? TEXT("BOSS") : *FString::Printf(TEXT("wave %d"), CurrentWave), Count);
}

int32 AMMODungeon::CountNearbyAliveMobs() const
{
	// Count by our own tag, not tracked pointers (the hybrid Mass spawn can swap the actor) nor proximity
	// (a nearby mob spawner would interfere): exactly the mobs THIS dungeon spawned, that are still alive.
	if (!GetWorld())
	{
		return 0;
	}
	int32 Alive = 0;
	for (TActorIterator<AUnitBase> It(GetWorld()); It; ++It)
	{
		const AUnitBase* U = *It;
		if (U && U->ActorHasTag(FName("MMODungeonMob")) && U->Attributes && U->Attributes->GetHealth() > 0.f)
		{
			++Alive;
		}
	}
	return Alive;
}

int32 AMMODungeon::GetMobsAlive() const
{
	return CountNearbyAliveMobs();
}

void AMMODungeon::Poll()
{
	if (!HasAuthority() || !bActive)
	{
		return;
	}
	const int32 AliveNow = CountNearbyAliveMobs();
	if (AliveNow > 0)
	{
		bPhaseEngaged = true; // the mobs have shown up alive
		return;               // still fighting this wave/boss
	}
	if (!bPhaseEngaged)
	{
		return; // mobs are still spawning/initialising — don't complete an unfought phase
	}
	// Cleared the current group. Advance: more waves -> next wave; else boss; else complete.
	if (!bBossPhase && CurrentWave < NumWaves)
	{
		++CurrentWave;
		SpawnWave(false);
	}
	else if (!bBossPhase)
	{
		bBossPhase = true;
		SpawnWave(true);
	}
	else
	{
		Complete();
	}
}

void AMMODungeon::Complete()
{
	UE_LOG(LogMMO, Log, TEXT("Dungeon '%s' cleared! Rewarding party."), *GetName());
	AMMOPlayerCharacter* S = Starter.Get();
	TArray<AMMOPlayerCharacter*> Recipients;
	if (S && S->GetParty() && S->GetParty()->IsInParty())
	{
		Recipients = S->GetParty()->GetPartyMembers();
	}
	else if (S)
	{
		Recipients.Add(S);
	}
	for (AMMOPlayerCharacter* R : Recipients)
	{
		if (!R) { continue; }
		if (RewardGold > 0 && R->GetWeaponComponent()) { R->GetWeaponComponent()->AddGold(RewardGold); }
		if (RewardXP > 0 && R->GetProgression()) { R->GetProgression()->GrantXP(RewardXP); }
		if (!RewardItemId.IsNone() && R->GetInventory()) { R->GetInventory()->AddToBagById(RewardItemId); }
	}
	ResetDungeon();
}

void AMMODungeon::ResetDungeon()
{
	GetWorldTimerManager().ClearTimer(PollTimer);
	bActive = false;
	bBossPhase = false;
	bPhaseEngaged = false;
	CurrentWave = 0;
	Starter = nullptr;
	// Note: any remaining mobs are left to the RTS to clean up on death; we no longer track them.
}
