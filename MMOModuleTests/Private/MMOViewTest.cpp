// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.View: pictures of the world from fixed places, to compare it before and after a change. Every argument is a
// place, X/Y/Z/Yaw/Pitch, with Z above the ground there. "hud" keeps the interface. Logs what the graphics card needs.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Camera/CameraActor.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "MMOTestRun.h"
#include "RHIStats.h"

namespace MMOViewTest
{
	static FAutoConsoleCommandWithWorldAndArgs GView(TEXT("MMO.Test.View"), TEXT("Pictures from places given as X/Y/Z/Yaw/Pitch."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			MMOTestRun::Begin();
			struct FState { TArray<TArray<double>> Places; TWeakObjectPtr<ACameraActor> Camera; int32 Next = -1, Frames = 0; float Time = 0.f; double Cost = 0.0; bool bHud = false, bShot = false; };
			TSharedRef<FState> State = MakeShared<FState>();
			for (const FString& Arg : Args)
			{
				if (Arg == TEXT("hud")) { State->bHud = true; continue; }
				TArray<FString> Parts;
				Arg.ParseIntoArray(Parts, TEXT("/"));
				TArray<double>& Place = State->Places.AddDefaulted_GetRef();
				for (int32 i = 0; i < 5; ++i) { Place.Add(Parts.IsValidIndex(i) ? FCString::Atod(*Parts[i]) : 0.0); }
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float Dt)
			{
				UWorld* World = nullptr;
				for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); } }
				APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
				AMMOPlayerCharacter* Me = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
				if (!Me) { return true; }
				State->Time += Dt;
				if (State->Next < 0)
				{
					if (State->Time < 9.f) { return true; }
					State->Camera = World->SpawnActor<ACameraActor>();
					PC->SetViewTarget(State->Camera.Get());
					if (PC->GetHUD() && !State->bHud) { PC->GetHUD()->bShowHUD = false; }
				}
				const float Wait = State->Next < 0 ? 0.f : 3.2f;
				if (State->Next >= 0 && State->Time > 1.6f && State->Time < 2.8f) { State->Cost += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()); ++State->Frames; }
				if (State->Next >= 0 && !State->bShot && State->Time > 2.8f) { State->bShot = true; PC->ConsoleCommand(TEXT("Shot")); }
				if (State->Time < Wait) { return true; }
				if (State->Next >= 0) { MMOTestRun::Check(true, FString::Printf(TEXT("Bild %d"), State->Next), FString::Printf(TEXT("GPU %.2f ms"), State->Cost / FMath::Max(1, State->Frames))); }
				if (++State->Next >= State->Places.Num()) { MMOTestRun::End(); return false; }
				const TArray<double>& P = State->Places[State->Next];
				FVector At(P[0], P[1], 0.0);
				FHitResult Floor;
				if (World->LineTraceSingleByObjectType(Floor, FVector(P[0], P[1], 20000.0), FVector(P[0], P[1], -20000.0), FCollisionObjectQueryParams(ECC_WorldStatic))) { At.Z = Floor.ImpactPoint.Z; }
				State->Camera->SetActorLocationAndRotation(At + FVector(0.0, 0.0, P[2]), FRotator(P[4], P[3], 0.0));
				State->Time = State->Cost = 0.f; State->Frames = 0; State->bShot = false;
				return true;
			}));
		}));
}

#endif
