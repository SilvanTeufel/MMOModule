// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Spawning/MMOMobSpawner.h"
#include "Spawning/MMOLeashComponent.h"
#include "Spawning/MMOThreatComponent.h"
#include "Actors/Waypoint.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/BoxComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerStart.h"
#include "Store/MMOVendor.h"
#include "GAS/AttributeSetBase.h"
#include "Quests/MMOContracts.h"
#include "GameModes/RTSGameModeBase.h"
#include "System/MMOServerUnit.h"
#include "Kismet/GameplayStatics.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/BillboardComponent.h"
#include "Settings/MMOModuleSettings.h"
#include "Mass/MassActorBindingComponent.h"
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

	if (bPatrol) { MakeWaypoint(); }
	CheckPlayers();
	GetWorldTimerManager().SetTimer(CheckTimer, this, &AMMOMobSpawner::CheckPlayers, CheckSeconds, true, FMath::FRandRange(0.1f, CheckSeconds));
	GetWorldTimerManager().SetTimer(TopUpTimer, this, &AMMOMobSpawner::TopUp,
		FMath::Max(1.f, RespawnInterval), /*bLoop*/ true);
}

float AMMOMobSpawner::GetPatrolRadius() const { return bPatrol && Waypoint ? float(Waypoint->PatrolCloseOffset.X) : 0.f; }

void AMMOMobSpawner::MakeWaypoint()
{
	const UMMOModuleSettings& Settings = *UMMOModuleSettings::Get();
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FVector Place = Waypoint ? Waypoint->GetActorLocation() : GetActorLocation();
	FNavLocation OnMesh;
	if (Nav && Nav->ProjectPointToNavigation(Place, OnMesh, FVector(SpawnRadius, SpawnRadius, 1000.f))) { Place = OnMesh.Location; }

	// Nobody wants wolves at the counter or where one comes into the world.
	FVector Safe = FVector::ZeroVector;
	double Nearest = TNumericLimits<double>::Max();
	auto Look = [&](const AActor& Each)
	{
		const double Way = FVector::Dist2D(Each.GetActorLocation(), Place);
		if (Way < Nearest) { Nearest = Way; Safe = Each.GetActorLocation(); }
	};
	for (TActorIterator<AMMOVendor> It(GetWorld()); It; ++It) { Look(**It); }
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It) { Look(**It); }
	const float Least = Settings.PatrolRadiusMin;
	const float Most = float(FMath::Clamp(Nearest - Settings.PatrolKeepAway, double(Least), double(FMath::Max(Least, Settings.PatrolRadiusMax))));
	const float Radius = FMath::FRandRange(Least, Most);
	if (!Waypoint && Nav && Nearest < Radius + Settings.PatrolKeepAway)
	{
		const FVector Away = (Place - Safe).GetSafeNormal2D() * (Radius + Settings.PatrolKeepAway - Nearest);
		if (Nav->ProjectPointToNavigation(Place + Away, OnMesh, FVector(600.f, 600.f, 1500.f))) { Place = OnMesh.Location; }
	}

	if (!Waypoint)
	{
		const FTransform At(Place);
		Waypoint = GetWorld()->SpawnActorDeferred<AWaypoint>(AWaypoint::StaticClass(), At, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (!Waypoint) { return; }
		Waypoint->SetReplicates(false); // only the server sends mobs on their way
		Waypoint->TeamId = MobTeamId;
		Waypoint->BoxComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Waypoint->FinishSpawning(At);
		Waypoint->SetActorTickEnabled(false);
	}
	Waypoint->PatrolCloseToWaypoint = true;
	Waypoint->PatrolCloseOffset = FVector2D(Radius);
	Waypoint->PatrolCloseMinInterval = Settings.PatrolIdleMin;
	Waypoint->PatrolCloseMaxInterval = FMath::Max(Settings.PatrolIdleMin, Settings.PatrolIdleMax);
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

namespace
{
	void ApplyMobValues(AUnitBase& Unit, int32 Level)
	{
		UAttributeSetBase* A = Unit.Attributes;
		if (!A) { return; }
		const UMMOModuleSettings& Settings = *UMMOModuleSettings::Get();
		const FMMOMobValues* Values = nullptr;
		for (const UClass* Type = Unit.GetClass(); Type && !Values; Type = Type->GetSuperClass()) { Values = Settings.MobValues.Find(FSoftClassPath(Type)); }
		const FMMOMobValues Own{ A->GetMaxHealth(), A->GetAttackDamage(), A->GetShield() }; // of the class
		const FMMOMobValues& Base = Values ? *Values : Own;
		const int32 Above = FMath::Max(0, Level - 1);
		const float Health = Base.Health * Settings.MobHealthFactor * (1.f + Settings.MobHealthPerLevel * Above);
		A->SetAttributeMaxHealth(Health);
		A->SetAttributeHealth(Health);
		A->SetAttributeAttackDamage(Base.Damage * Settings.MobDamageFactor * (1.f + Settings.MobDamagePerLevel * Above));
		if (!Values) { return; }
		if (Base.Reach > 0.f) { A->SetAttributeRange(Base.Reach); }
		A->SetAttributeMaxShield(Base.Shield);
		A->SetAttributeShield(Base.Shield);
		if (Base.Shield <= 0.f) { A->SetAttributeShieldRegeneration(0.f); }
	}
}

AUnitBase* AMMOMobSpawner::SpawnMob(UWorld* World, TSubclassOf<AUnitBase> Class, const FVector& Location, int32 TeamId,
	TEnumAsByte<UnitData::EState> State, float LeashRadius, const FVector& Home, float AggroRadius, int32 Level, AWaypoint* Around)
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
	if (Around) { State = UnitData::PatrolRandom; Unit->NextWaypoint = Around; }
	Unit->UnitState = State;
	Unit->UnitStatePlaceholder = State;
	const UMMOCrowdBodyComponent* Baked = AActor::GetActorClassDefaultComponent<UMMOCrowdBodyComponent>(Class);
	if (MMOCrowd::IsWithoutSkeletons() || (MMOCrowd::AreMobsBaked() && Baked && Baked->Look)) { Unit->bUseSkeletalMovement = false; } // replicated, the clients follow

	if (AggroRadius > 0.f && Unit->MassActorBindingComponent) // the entity takes it from there
	{
		Unit->MassActorBindingComponent->SightRadius = AggroRadius;
		Unit->MassActorBindingComponent->LoseSightRadius = FMath::Max(AggroRadius * 1.5f, 1500.f);
	}
	UGameplayStatics::FinishSpawningActor(Unit, Xf);

	Unit->InitializeAttributes();
	ApplyMobValues(*Unit, Level);
	// The host sets the attributes to those of the class once more when the entity comes into being, a moment from now.
	Unit->RunAfterAttributeInit([Weak = TWeakObjectPtr<AUnitBase>(Unit), Level]() { if (AUnitBase* Mob = Weak.Get()) { ApplyMobValues(*Mob, Level); } });
	Unit->SetLevelData(0, FMath::Max(1, Level), 0, 0, 0, 0);
	GameMode->AddUnitIndexAndAssignToAllUnitsArray(Unit); // assigns replicated UnitIndex + registers
	// Not AUnitBase::ScheduleDelayedNavigationUpdate: its timer does not notice when the unit is gone by then.
	if (UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Unit->GetWorld())) { Nav->UpdateActorInNavOctree(*Unit); }
	Unit->GetWorldTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Unit, [Unit]() { Unit->UpdateNavigationRelevance(); }));
	MMOServerUnit::Reduce(*Unit);
	NewObject<UMMOThreatComponent>(Unit)->RegisterComponent();
	if (LeashRadius > 0.f || Around)
	{
		UMMOLeashComponent* Leash = NewObject<UMMOLeashComponent>(Unit);
		Leash->Home = Home;
		Leash->Radius = LeashRadius;
		Leash->Waypoint = Around;
		Leash->RegisterComponent();
	}
	return Unit;
}

FVector AMMOMobSpawner::FindSpot() const
{
	const FVector Base = GetActorLocation();
	const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FVector Best = Base;
	double Farthest = -1.0;
	// Several spread along the edge, and as far as there is room further apart than they can see: then a player
	// can pull one of them without the others.
	const double Wanted = FMath::Max(MinSpacing, AggroRadius * 1.3f);
	for (int32 Try = 0; Try < 32; ++Try)
	{
		FVector2D Off = FMath::RandPointInCircle(SpawnRadius);
		if (MaxAlive > 1) { Off = Off.GetSafeNormal() * SpawnRadius * FMath::FRandRange(0.8, 1.0); }
		FVector Spot = Base + FVector(Off, 0.0);
		FNavLocation OnMesh;
		if (Nav)
		{
			if (!Nav->ProjectPointToNavigation(Spot, OnMesh, FVector(80.f, 80.f, 1000.f))) { continue; }
			Spot = OnMesh.Location;
		}
		double Nearest = TNumericLimits<double>::Max();
		for (const TWeakObjectPtr<AUnitBase>& Mob : Spawned)
		{
			if (Mob.IsValid()) { Nearest = FMath::Min(Nearest, FVector::Dist2D(Mob->GetActorLocation(), Spot)); }
		}
		if (Nearest > Farthest) { Farthest = Nearest; Best = Spot; }
		if (Nearest >= Wanted) { break; }
	}
	return Best;
}

AUnitBase* AMMOMobSpawner::SpawnOne()
{
	const FVector Home = FindSpot(); // everybody has their own, and returns to it
	AUnitBase* Unit = SpawnMob(GetWorld(), MobClass, Home + FVector(0.0, 0.0, SpawnZOffset), MobTeamId, InitialState, LeashRadius, Home, AggroRadius, MobLevel, bPatrol ? Waypoint.Get() : nullptr);
	if (Unit)
	{
		if (!UMMOModuleSettings::Get()->bMobsFightEachOther) // its entity follows
		{
			for (TActorIterator<AMMOMobSpawner> It(GetWorld()); It; ++It) { if (It->MobTeamId >= 0 && It->MobTeamId < 63) { Unit->AlliedTeamsMask |= 1LL << It->MobTeamId; } }
		}
		if (const FName Contract = UMMOContractSubsystem::IdOf(*this); !Contract.IsNone()) { Unit->Tags.Add(Contract); }
		if (UMMOThreatComponent* Threat = UMMOThreatComponent::Find(Unit)) { Threat->HelpRadius = HelpRadius; }
		Spawned.Add(Unit);
		UE_LOG(LogMMO, Log, TEXT("%s spawned mob %s (team %d, idx %d). Alive=%d/%d"),
			*GetName(), *Unit->GetName(), MobTeamId, Unit->UnitIndex, Spawned.Num(), MaxAlive);
	}
	return Unit;
}
