// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Patrol [seconds]: every spawner has a waypoint with a radius out of the settings; its mobs change between walking
// and standing, stay within the radius, and take the patrol up again after they have been lured away.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Actors/Waypoint.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "GAS/AttributeSetBase.h"
#include "HAL/IConsoleManager.h"
#include "Mass/UnitMassTag.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Settings/MMOModuleSettings.h"
#include "Spawning/MMOLeashComponent.h"
#include "Spawning/MMOMobSpawner.h"
#include "Store/MMOVendor.h"

namespace MMOPatrolTest
{
	struct FSeen { int32 Samples = 0, Walks = 0, Rests = 0, Other = 0; bool bWalking = false; FVector Start = FVector::ZeroVector; double Farthest = 0.0, Out = 0.0; };

	struct FRun
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AMMOMobSpawner> Camp;
		TWeakObjectPtr<AUnitBase> Prey;
		TMap<TWeakObjectPtr<AUnitBase>, FSeen> Seen;
		TMap<TWeakObjectPtr<AUnitBase>, TWeakObjectPtr<AMMOMobSpawner>> From;
		FVector Stand = FVector::ZeroVector;
		float Seconds = 60.f, Time = 0.f, Next = 0.f;
		int32 Phase = 0;
		bool bChased = false;

		void Go(int32 To) { Phase = To; Time = 0.f; Next = 0.f; }

		bool Tick(float Dt)
		{
			APlayerController* PC = World.IsValid() ? World->GetFirstPlayerController() : nullptr;
			AMMOPlayerCharacter* Me = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
			if (!World.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
			if (!Me) { return true; }
			Time += Dt;
			if (Me->Attributes && Phase > 0) { Me->Attributes->SetAttributeHealth(Me->Attributes->GetMaxHealth()); }
			const UMMOModuleSettings& Set = *UMMOModuleSettings::Get();
			switch (Phase)
			{
			case 0:
			{
				if (Time < 8.f) { return true; }
				int32 Num = 0, Wrong = 0, Close = 0;
				float Least = 1e9f, Most = 0.f;
				double Best = 1e18;
				for (TActorIterator<AMMOMobSpawner> It(World.Get()); It; ++It)
				{
					const float R = It->GetPatrolRadius();
					++Num;
					Wrong += R < Set.PatrolRadiusMin - 1.f || R > Set.PatrolRadiusMax + 1.f;
					Least = FMath::Min(Least, R); Most = FMath::Max(Most, R);
					if (!It->Waypoint) { continue; }
					bool bNear = false;
					for (TActorIterator<AMMOVendor> V(World.Get()); V; ++V) { bNear |= FVector::Dist2D(V->GetActorLocation(), It->Waypoint->GetActorLocation()) < R + Set.PatrolKeepAway * 0.5; }
					for (TActorIterator<APlayerStart> V(World.Get()); V; ++V) { bNear |= FVector::Dist2D(V->GetActorLocation(), It->Waypoint->GetActorLocation()) < R + Set.PatrolKeepAway * 0.5; }
					Close += bNear;
					const double Way = FVector::Dist2D(It->GetActorLocation(), Me->GetActorLocation()) - It->MaxAlive * 3000.0;
					if (Way < Best) { Best = Way; Camp = *It; }
				}
				MMOTestRun::Check(Num > 0 && Wrong == 0, TEXT("jede Gruppe hat einen Wegpunkt mit Radius"), FString::Printf(TEXT("%d Gruppen, Radius %.0f bis %.0f"), Num, Least, Most));
				MMOTestRun::Check(Close == 0, TEXT("Patrouillen halten Abstand zu Haendlern und Startpunkten"), FString::Printf(TEXT("%d zu nah"), Close));
				if (!Camp.IsValid()) { MMOTestRun::End(); return false; }
				// Near enough that the camp is awake, too far to be seen.
				Stand = Camp->Waypoint->GetActorLocation() + (Me->GetActorLocation() - Camp->Waypoint->GetActorLocation()).GetSafeNormal2D() * FMath::Min(double(Camp->GetPatrolRadius()) + 2500.0, FVector::Dist2D(Me->GetActorLocation(), Camp->Waypoint->GetActorLocation()));
				if (FVector::Dist2D(Stand, Me->GetActorLocation()) > 500.0) { Me->TeleportServer(Stand + FVector(0, 0, 300)); }
				Go(1);
				return true;
			}
			case 1:
				if (Time < 4.f || Time < Next) { return true; }
				Next = Time + 0.25f;
				for (TActorIterator<AMMOMobSpawner> It(World.Get()); It; ++It)
				{
					if (!It->IsAwake() || !It->Waypoint) { continue; }
					for (const TWeakObjectPtr<AUnitBase>& Mob : It->GetMobs())
					{
						if (!Mob.IsValid()) { continue; }
						FSeen* S = Seen.Find(Mob);
						if (!S) { S = &Seen.Add(Mob); S->Start = Mob->GetActorLocation(); From.Add(Mob, *It); }
						const bool bWalk = UMMOLeashComponent::HasTag(*Mob, FMassStatePatrolRandomTag::StaticStruct()), bRest = UMMOLeashComponent::HasTag(*Mob, FMassStatePatrolIdleTag::StaticStruct());
						if (bWalk && !S->bWalking) { ++S->Walks; S->bWalking = true; }
						if (bRest && S->bWalking) { ++S->Rests; S->bWalking = false; }
						++S->Samples;
						S->Other += !bWalk && !bRest;
						S->Farthest = FMath::Max(S->Farthest, FVector::Dist2D(Mob->GetActorLocation(), S->Start));
						S->Out = FMath::Max(S->Out, FVector::Dist2D(Mob->GetActorLocation(), It->Waypoint->GetActorLocation()) - It->GetPatrolRadius());
					}
				}
				if (Time > Seconds)
				{
					int32 Moved = 0, Switched = 0, Outside = 0, Busy = 0;
					double Way = 0.0;
					for (const TPair<TWeakObjectPtr<AUnitBase>, FSeen>& Each : Seen)
					{
						const FSeen& S = Each.Value;
						Moved += S.Farthest > 300.0; Switched += S.Walks > 0 && S.Rests > 0; Busy += S.Other > 12; Way += S.Farthest;
						Outside += S.Out > 600.0;
						if (S.Farthest <= 300.0 || S.Out > 600.0 || S.Other > 12)
						{
							const AUnitBase* Mob = Each.Key.Get();
							UE_LOG(LogMMO, Display, TEXT("MMO_PATROL %s: seen %d times, %d other, walks %d, rests %d, moved %.0f, out %.0f, to the player %.0f, health %.0f, state %d"), *GetNameSafe(Mob), S.Samples, S.Other, S.Walks, S.Rests, S.Farthest, S.Out,
								Mob ? FVector::Dist2D(Mob->GetActorLocation(), Me->GetActorLocation()) : -1.0, Mob && Mob->Attributes ? Mob->Attributes->GetHealth() : -1.f, Mob ? int32(Mob->GetUnitState()) : -1);
						}
					}
					const int32 Num = Seen.Num();
					MMOTestRun::Check(Num > 0 && Moved >= Num * 0.9, TEXT("Mobs sind unterwegs"), FString::Printf(TEXT("%d von %d, im Mittel %.0f cm weit"), Moved, Num, Num ? Way / Num : 0.0));
					MMOTestRun::Check(Num > 0 && Switched >= Num * 0.6, TEXT("Wechsel zwischen PatrolRandom und PatrolIdle"), FString::Printf(TEXT("%d von %d in %.0f s"), Switched, Num, Seconds));
					MMOTestRun::Check(Outside == 0, TEXT("bleiben im Radius"), FString::Printf(TEXT("%d ausserhalb, %d laenger mit anderem beschaeftigt"), Outside, Busy));
					Go(2);
				}
				return true;
			case 2: // lure one away
				if (Time < Next) { return true; }
				Next = Time + 0.5f;
				if (!Prey.IsValid()) { for (const TWeakObjectPtr<AUnitBase>& Mob : Camp->GetMobs()) { if (Mob.IsValid()) { Prey = Mob; } } }
				if (!Prey.IsValid()) { if (Time > 15.f) { MMOTestRun::Check(false, TEXT("Mob zum Weglocken"), FString()); MMOTestRun::End(); return false; } return true; }
				bChased = UMMOLeashComponent::HasTag(*Prey, FMassStateChaseTag::StaticStruct()) || UMMOLeashComponent::HasTag(*Prey, FMassStateAttackTag::StaticStruct()) || UMMOLeashComponent::HasTag(*Prey, FMassStatePauseTag::StaticStruct());
				if (!bChased && FVector::Dist2D(Me->GetActorLocation(), Prey->GetActorLocation()) > 650.0) { Me->TeleportServer(Prey->GetActorLocation() + FVector(450, 0, 60)); }
				if (bChased || Time > 15.f)
				{
					MMOTestRun::Check(bChased, TEXT("greift von der Patrouille aus an"), FString::Printf(TEXT("nach %.1f s"), Time));
					Go(3);
				}
				return true;
			default: // and vanish
				if (Time < 2.f) { return true; }
				if (Next == 0.f) { Next = 1.f; Me->TeleportServer(Stand + FVector(0, 0, 300)); }
				if (!Prey.IsValid()) { MMOTestRun::Check(false, TEXT("nimmt die Patrouille wieder auf"), TEXT("Mob ist weg")); MMOTestRun::End(); return false; }
				if (Time > 6.f && (UMMOLeashComponent::HasTag(*Prey, FMassStatePatrolRandomTag::StaticStruct()) || Time > 40.f))
				{
					MMOTestRun::Check(Time <= 40.f, TEXT("nimmt die Patrouille wieder auf"), FString::Printf(TEXT("nach %.1f s"), Time));
					MMOTestRun::End();
					return false;
				}
				return true;
			}
		}
	};

	static FAutoConsoleCommandWithWorldAndArgs GPatrol(TEXT("MMO.Test.Patrol"), TEXT("Watches the patrols of the mobs. Argument: seconds."), FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		TSharedRef<FRun> Run = MakeShared<FRun>();
		Run->World = World;
		if (Args.Num()) { Run->Seconds = FCString::Atof(*Args[0]); }
		MMOTestRun::Begin();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
	}));

	/** What a client sees of it. */
	static FAutoConsoleCommand GWatch(TEXT("MMO.Test.PatrolWatch"), TEXT("On a client: do the mobs of the server walk evenly?"), FConsoleCommandDelegate::CreateLambda([]()
	{
		struct FMob { FVector Last = FVector::ZeroVector; double Way = 0.0; int32 Jumps = 0, Frames = 0; double Worst = 0.0; };
		TSharedRef<TMap<TWeakObjectPtr<AUnitBase>, FMob>> Mobs = MakeShared<TMap<TWeakObjectPtr<AUnitBase>, FMob>>();
		TSharedRef<float> Next = MakeShared<float>(10.f);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Mobs, Next](float Dt)
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); } }
			if (!World) { return true; }
			for (TActorIterator<AUnitBase> It(World); It; ++It)
			{
				if (It->IsA<AMMOPlayerCharacter>()) { continue; }
				FMob& M = Mobs->FindOrAdd(*It);
				const FVector Here = It->GetActorLocation();
				if (++M.Frames > 60)
				{
					const double Step = FVector::Dist2D(Here, M.Last);
					M.Way += Step;
					M.Worst = FMath::Max(M.Worst, Step);
					M.Jumps += Step > 60.0 + 1200.0 * Dt;
				}
				M.Last = Here;
			}
			if ((*Next -= Dt) > 0.f) { return true; }
			*Next = 10.f;
			int32 Num = 0, Walked = 0, Jumps = 0;
			double Way = 0.0, Worst = 0.0;
			for (const TPair<TWeakObjectPtr<AUnitBase>, FMob>& Each : *Mobs) { ++Num; Walked += Each.Value.Way > 300.0; Jumps += Each.Value.Jumps; Way += Each.Value.Way; Worst = FMath::Max(Worst, Each.Value.Worst); }
			UE_LOG(LogMMO, Display, TEXT("MMO_PATROLWATCH %d mobs, %d walked, %.0f m in all, %d jumps, worst %.0f cm"), Num, Walked, Way / 100.0, Jumps, Worst);
			return true;
		}));
	}));
}

#endif
