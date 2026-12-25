// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Characters/MMOPlayerCharacter.h"
#include "Controller/MMOPlayerController.h"
#include "Characters/Unit/UnitBase.h"
#include "Core/MMOTypes.h"
#include "GAS/AttributeSetBase.h"
#include "Net/MMONetTypes.h"
#include "Settings/MMOModuleSettings.h"
#include "Spawning/MMOMobSpawner.h"
#include "MMOLoadConnection.h"
#include "Containers/Ticker.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "ProfilingDebugging/MiscTrace.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "Engine/ActorChannel.h"
#include "Misc/App.h"
#include "MMOLog.h"

/**
 * Zone load test: `MMO.Load.Start <Players> <Mobs> [MeasureSeconds=20] [Radius=5000]`, run ON the server.
 *
 * Every bot is a real AMMOPlayerCharacter possessed by a real controller that owns its own simulated
 * net connection. So the server pays what it would pay for a player: replaying input commands, gathering
 * and serializing every actor relevant to THAT player's position. What is not covered is the socket
 * itself (UMMOLoadConnection drops the packets after acknowledging them) and packet loss.
 */
namespace MMOLoadTest
{
	struct FBot
	{
		TWeakObjectPtr<AMMOPlayerCharacter> Pawn;
		FVector2f Input = FVector2f(0.f, 1.f);
		float Yaw = 0.f;
		float NextTurn = 0.f;
		uint16 Seq = 0;
		float StepAcc = 0.f;
	};

	TAutoConsoleVariable<int32> CVarMobTeam(TEXT("MMO.Load.MobTeam"), 2, TEXT("Team of the load test's mobs. 1 = the players' team, nobody fights."));

	struct FState
	{
		TWeakObjectPtr<UWorld> World;
		TArray<FBot> Bots;
		TArray<TWeakObjectPtr<UNetConnection>> Connections;
		TArray<TSubclassOf<AUnitBase>> MobClasses;
		FVector Center = FVector::ZeroVector;
		int32 WantPlayers = 0;
		int32 WantMobs = 0;
		int32 SpawnedMobs = 0;
		float Radius = 5000.f;
		float MeasureSeconds = 20.f;
		float Clock = 0.f;
		float LastStep = 0.f;
		int32 StepFrom = 0;
		float SettledAt = -1.f;
		uint64 BytesAtStart = 0;
		TArray<float> WorkMs;
		TArray<float> FrameMs;
		FTSTicker::FDelegateHandle Ticker;
	};

	static TUniquePtr<FState> GState;

	/** Units need a few seconds for their Mass entity and attributes; measuring earlier flatters the result. */
	static constexpr float SettleSeconds = 12.f;

	static float Percentile(TArray<float> Values, float Pct)
	{
		if (Values.Num() == 0) { return 0.f; }
		Values.Sort();
		return Values[FMath::Clamp(FMath::CeilToInt(Pct * Values.Num()) - 1, 0, Values.Num() - 1)];
	}

	static uint64 TotalOutBytes(const FState& S)
	{
		uint64 Total = 0;
		for (const TWeakObjectPtr<UNetConnection>& C : S.Connections)
		{
			if (C.IsValid()) { Total += C->OutTotalBytes; }
		}
		return Total;
	}

	static FVector RandomPoint(const FState& S, float Z)
	{
		const float Angle = FMath::FRandRange(0.f, UE_TWO_PI);
		const float R = S.Radius * FMath::Sqrt(FMath::FRand());
		FVector At = S.Center + FVector(FMath::Cos(Angle) * R, FMath::Sin(Angle) * R, 0.f);
		FHitResult Ground;
		if (S.World->LineTraceSingleByObjectType(Ground, At + FVector(0, 0, 20000), At - FVector(0, 0, 5000), FCollisionObjectQueryParams(ECC_WorldStatic))) { At.Z = Ground.ImpactPoint.Z; }
		return At + FVector(0, 0, Z);
	}

	static bool SpawnBot(FState& S)
	{
		UWorld* World = S.World.Get();
		AGameModeBase* GM = World ? World->GetAuthGameMode() : nullptr;
		UNetDriver* Driver = World ? World->GetNetDriver() : nullptr;
		if (!GM)
		{
			return false;
		}

		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APlayerController* PC = World->SpawnActor<APlayerController>(GM->PlayerControllerClass, FTransform::Identity, Params);
		AMMOPlayerCharacter* Pawn = World->SpawnActor<AMMOPlayerCharacter>(GM->DefaultPawnClass, FTransform(RandomPoint(S, 100.f)), Params);
		if (!PC || !Pawn)
		{
			return false;
		}

		if (Driver)
		{
			UMMOLoadConnection* Conn = NewObject<UMMOLoadConnection>();
			Conn->InitConnection(Driver, USOCK_Open, World->URL, 1000000);
			Conn->PretendHandshake();
			Conn->InitSendBuffer();
			Driver->AddClientConnection(Conn);
			PC->Player = Conn;
			PC->NetConnection = Conn;
			PC->SetReplicates(true);
			PC->SetAutonomousProxy(true);
			Conn->HandleClientPlayer(PC, Conn);
			Conn->SetClientWorldPackageName(Driver->GetWorldPackage()->GetFName());
			S.Connections.Add(Conn);
		}

		Pawn->TeamId = 1;
		PC->Possess(Pawn);
		UE_LOG(LogMMO, Verbose, TEXT("Bot %s hash %u"), *PC->GetName(), GetTypeHash(PC->GetFName()));

		FBot& Bot = S.Bots.AddDefaulted_GetRef();
		Bot.Pawn = Pawn;
		Bot.Yaw = FMath::FRandRange(0.f, 360.f);
		return true;
	}

	static void DriveBots(FState& S, float Dt)
	{
		const float Step = FMath::Max(0.001f, UMMOModuleSettings::Get()->FixedStepSeconds);
		for (FBot& Bot : S.Bots)
		{
			AMMOPlayerCharacter* Pawn = Bot.Pawn.Get();
			if (!Pawn) { continue; }

			// Bots do not fight back. Dead ones would all return to the one start point, and a test meant to be
			// spread over the zone would measure a crowd. So somebody heals them; the mobs keep fighting.
			if (Pawn->Attributes && Pawn->Attributes->GetHealth() > 0.f && Pawn->Attributes->GetHealth() < 0.6f * Pawn->Attributes->GetMaxHealth())
			{
				Pawn->Attributes->SetAttributeHealth(Pawn->Attributes->GetMaxHealth());
			}
			if (S.Clock >= Bot.NextTurn)
			{
				Bot.NextTurn = S.Clock + FMath::FRandRange(2.f, 5.f);
				Bot.Yaw = FMath::FRandRange(0.f, 360.f);
				Bot.Input = FMath::FRand() < 0.25f ? FVector2f::ZeroVector : FVector2f(0.f, 1.f);
			}
			const FVector ToCenter = S.Center - Pawn->GetActorLocation();
			if (ToCenter.Size2D() > S.Radius)
			{
				Bot.Yaw = ToCenter.Rotation().Yaw;
				Bot.Input = FVector2f(0.f, 1.f);
			}

			// Same shape a real client sends: whole fixed steps, dense sequence numbers.
			Bot.StepAcc += Dt;
			const int32 Steps = FMath::Min(FMath::FloorToInt(Bot.StepAcc / Step), 8);
			if (Steps <= 0) { continue; }
			Bot.StepAcc = FMath::Min(Bot.StepAcc - Steps * Step, Step);

			FMMOInputCmd Cmd;
			Cmd.SetInputVector(Bot.Input);
			Cmd.ViewYaw = Bot.Yaw;
			Cmd.Seq = ++Bot.Seq;
			Cmd.StepCount = static_cast<uint8>(Steps);
			Pawn->EnqueueCommands({ Cmd });
		}
	}

	static void Report(FState& S)
	{
		UWorld* World = S.World.Get();
		int32 AliveMobs = 0;
		int32 Players = 0;
		for (TActorIterator<AUnitBase> It(World); It; ++It)
		{
			if (It->IsA<AMMOPlayerCharacter>()) { ++Players; }
			else if (It->Attributes && It->Attributes->GetHealth() > 0.f) { ++AliveMobs; }
		}
		double WorkSum = 0.0, FrameSum = 0.0;
		for (float V : S.WorkMs) { WorkSum += V; }
		for (float V : S.FrameMs) { FrameSum += V; }
		const int32 N = FMath::Max(1, S.WorkMs.Num());
		const double Seconds = FMath::Max(0.001, FrameSum / 1000.0);
		const double KBs = double(TotalOutBytes(S) - S.BytesAtStart) / 1024.0 / Seconds;
		const int32 Conns = FMath::Max(1, S.Connections.Num());

		UE_LOG(LogMMO, Display,
			TEXT("MMO_LOAD players=%d mobs=%d conns=%d | work avg=%.1fms p95=%.1fms max=%.1fms | tick=%.1fHz | out per client=%.1fKB/s total=%.1fMbit/s | mem=%.1fGB"),
			Players, AliveMobs, S.Connections.Num(), WorkSum / N, Percentile(S.WorkMs, 0.95f), Percentile(S.WorkMs, 1.f),
			N / Seconds, KBs / Conns, KBs * 8.0 / 1024.0, FPlatformMemory::GetStats().UsedPhysical / 1073741824.0);
		TRACE_END_REGION(TEXT("MMOLoad"));
		UE_LOG(LogMMO, Display, TEXT("MMO_RUN_DONE"));
	}

	static bool Tick(float Dt)
	{
		if (!GState || !GState->World.IsValid())
		{
			GState.Reset();
			return false;
		}
		FState& S = *GState;
		S.Clock += Dt;

		// Spread spawning: hundreds of actors in one frame would trip the net driver's timeouts.
		for (int32 i = 0; i < 5 && S.Bots.Num() < S.WantPlayers; ++i)
		{
			if (!SpawnBot(S)) { S.WantPlayers = S.Bots.Num(); }
		}
		for (int32 i = 0; i < 10 && S.SpawnedMobs < S.WantMobs && S.MobClasses.Num() > 0; ++i)
		{
			AMMOMobSpawner::SpawnMob(S.World.Get(), S.MobClasses[S.SpawnedMobs % S.MobClasses.Num()], RandomPoint(S, 120.f), CVarMobTeam.GetValueOnGameThread());
			++S.SpawnedMobs;
		}
		DriveBots(S, Dt);

		const bool bAllSpawned = S.Bots.Num() >= S.WantPlayers && S.SpawnedMobs >= S.WantMobs;
		if (bAllSpawned && S.SettledAt < 0.f)
		{
			S.SettledAt = S.Clock + SettleSeconds;
			UE_LOG(LogMMO, Display, TEXT("MMO_LOAD all spawned after %.1fs, settling."), S.Clock);
		}
		if (S.SettledAt < 0.f || S.Clock < S.SettledAt)
		{
			S.BytesAtStart = TotalOutBytes(S);
			return true;
		}

		if (S.Clock - S.LastStep >= 10.f && S.WorkMs.Num() > S.StepFrom)
		{
			// The course matters: right after spawning every client still has to meet its surroundings.
			double Sum = 0.0; int32 Channels = 0;
			for (int32 i = S.StepFrom; i < S.WorkMs.Num(); ++i) { Sum += S.WorkMs[i]; }
			for (const auto& Conn : S.Connections) { if (Conn.IsValid()) { Channels += Conn->OpenChannels.Num(); } }
			UE_LOG(LogMMO, Display, TEXT("MMO_LOAD_STEP %.0fs work=%.1fms channels per client=%d"), S.Clock - S.SettledAt, Sum / (S.WorkMs.Num() - S.StepFrom), Channels / FMath::Max(1, S.Connections.Num()));
			TMap<FString, int32> ByClass;
			for (const auto& Conn : S.Connections)
			{
				if (!Conn.IsValid()) { continue; }
				for (const UChannel* Channel : Conn->OpenChannels)
				{
					const UActorChannel* ActorChannel = Cast<UActorChannel>(Channel);
					++ByClass.FindOrAdd(ActorChannel ? GetNameSafe(ActorChannel->Actor ? ActorChannel->Actor->GetClass() : nullptr) : TEXT("other"));
				}
			}
			ByClass.ValueSort([](int32 A, int32 B) { return A > B; });
			FString Line;
			for (const TPair<FString, int32>& Pair : ByClass) { Line += FString::Printf(TEXT(" %s=%.1f"), *Pair.Key, double(Pair.Value) / FMath::Max(1, S.Connections.Num())); }
			UE_LOG(LogMMO, Display, TEXT("MMO_LOAD_CHANNELS%s"), *Line);
			// Where are the players? Dying in a fight takes them all to the same start point.
			double Spread = 0.0, Crowd = 0.0; int32 Dead = 0;
			for (const FBot& Bot : S.Bots)
			{
				const AMMOPlayerCharacter* Pawn = Bot.Pawn.Get();
				if (!Pawn) { continue; }
				Spread += FVector::Dist2D(Pawn->GetActorLocation(), S.Center);
				Dead += Pawn->Attributes && Pawn->Attributes->GetHealth() <= 0.f;
				for (const FBot& Other : S.Bots)
				{
					Crowd += Other.Pawn.IsValid() && FVector::Dist2D(Other.Pawn->GetActorLocation(), Pawn->GetActorLocation()) < 6000.0;
				}
			}
			UE_LOG(LogMMO, Display, TEXT("MMO_LOAD_WHERE mean distance to centre %.0f, players within 60 m of a player %.1f, dead %d"),
				Spread / FMath::Max(1, S.Bots.Num()), Crowd / FMath::Max(1, S.Bots.Num()), Dead);
			S.LastStep = S.Clock; S.StepFrom = S.WorkMs.Num();
		}
		if (S.WorkMs.IsEmpty()) { S.LastStep = S.Clock; TRACE_BEGIN_REGION(TEXT("MMOLoad")); }
		const float FrameMs = Dt * 1000.f;
		S.FrameMs.Add(FrameMs);
		S.WorkMs.Add(FMath::Max(0.f, FrameMs - static_cast<float>(FApp::GetIdleTime() * 1000.0)));
		if (S.Clock - S.SettledAt >= S.MeasureSeconds)
		{
			Report(S);
			GState.Reset();
			return false;
		}
		return true;
	}

	static void Start(const TArray<FString>& Args, UWorld* World)
	{
		if (!World || World->GetNetMode() == NM_Client || GState)
		{
			UE_LOG(LogMMO, Warning, TEXT("MMO.Load.Start: server only, one run at a time."));
			return;
		}
		GState = MakeUnique<FState>();
		FState& S = *GState;
		S.World = World;
		S.WantPlayers = Args.IsValidIndex(0) ? FCString::Atoi(*Args[0]) : 50;
		S.WantMobs = Args.IsValidIndex(1) ? FCString::Atoi(*Args[1]) : 150;
		S.MeasureSeconds = Args.IsValidIndex(2) ? FCString::Atof(*Args[2]) : 20.f;
		S.Radius = Args.IsValidIndex(3) ? FCString::Atof(*Args[3]) : 5000.f;

		// Use the zone's own mob types, so the mix matches what players meet there.
		for (TActorIterator<AMMOMobSpawner> It(World); It; ++It)
		{
			if (It->MobClass) { S.MobClasses.AddUnique(It->MobClass); }
		}
		if (S.MobClasses.Num() == 0)
		{
			if (TSubclassOf<AUnitBase> Default = GetDefault<AMMOMobSpawner>()->MobClass) { S.MobClasses.Add(Default); }
		}
		S.Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
		UE_LOG(LogMMO, Display, TEXT("MMO_LOAD start: %d players, %d mobs, radius %.0f."), S.WantPlayers, S.WantMobs, S.Radius);
	}

	static FAutoConsoleCommandWithWorldAndArgs GStartCmd(
		TEXT("MMO.Load.Start"),
		TEXT("Server: MMO.Load.Start <Players> <Mobs> [MeasureSeconds=20] [Radius=5000]. Logs one MMO_LOAD line."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Start));
}

#endif // !UE_BUILD_SHIPPING
