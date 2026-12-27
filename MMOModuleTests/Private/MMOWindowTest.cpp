// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Windows opens windows one after the other and takes a picture of each. An argument is the name of a window and,
// if wanted, the box the pointer is on: talents:tree_node_4_5 characters queue. class=Mage and points=20 set the scene.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOClassTypes.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Instances/MMOArenaComponent.h"
#include "MMOTestRun.h"
#include "UI/MMOHUD.h"

namespace MMOWindowTest
{
	static void Open(AMMOHUD& Hud, AMMOPlayerCharacter& Me, const FString& Name)
	{
		if (Name == TEXT("talents")) { Hud.ToggleTalents(); }
		else if (Name == TEXT("characters")) { Hud.ToggleCharacters(); }
		else if (Name == TEXT("inventory")) { Hud.ToggleInventory(); }
		else if (Name == TEXT("groups")) { Hud.ToggleGroups(); }
		else if (Name == TEXT("arena")) { Hud.ToggleArena(); }
		else if (Name == TEXT("map")) { Hud.ToggleMap(); }
		else if (Name == TEXT("menu")) { Hud.ToggleMenu(); }
		else if (Name == TEXT("queue")) { if (Me.GetArena()->GetQueuedSize()) { Me.GetArena()->Server_Leave(); } else { Me.GetArena()->Server_Join(2); } }
	}

	static FAutoConsoleCommandWithWorldAndArgs GWindows(TEXT("MMO.Test.Windows"), TEXT("Opens windows and takes pictures. Arguments: talents, characters, inventory, groups, arena, map, menu, queue, each with :box to point at; class=, points="),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			MMOTestRun::Begin();
			TArray<FString> Windows;
			FString Class;
			int32 Points = 0;
			for (const FString& Arg : Args) { if (!FParse::Value(*Arg, TEXT("class="), Class) && !FParse::Value(*Arg, TEXT("points="), Points)) { Windows.Add(Arg); } }
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Windows, Class, Points, Time = -9.f, Next = 0, Part = 0](float Dt) mutable
			{
				AMMOPlayerCharacter* Me = nullptr;
				APlayerController* PC = nullptr;
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					UWorld* World = Context.World();
					if (World && World->IsGameWorld() && World->GetFirstPlayerController()) { PC = World->GetFirstPlayerController(); Me = Cast<AMMOPlayerCharacter>(PC->GetPawn()); break; }
				}
				AMMOHUD* Hud = PC ? Cast<AMMOHUD>(PC->GetHUD()) : nullptr;
				if (!Me || !Hud) { return true; }
				Time += Dt;
				if (Time < 0.f) { return true; }
				if (Next == 0 && Part == 0 && !Class.IsEmpty())
				{
					UMMOClassComponent* Classes = Me->GetClasses();
					Classes->ChooseClass(FName(Class));
					Classes->StartPoints = Points + 3;
					for (int32 i = 0, t = 0; i < Points && t < 400; ++t) { i += Classes->Invest(Classes->GetCurrentIndex(), (t * 7) % 45); }
				}
				if (Next >= Windows.Num()) { MMOTestRun::End(); return false; }
				FString Name = Windows[Next], Box;
				Windows[Next].Split(TEXT(":"), &Name, &Box);
				if (Part == 0) { Open(*Hud, *Me, Name); Part = 1; Time = 0.f; }
				else if (Part == 1 && Time > 0.8f) { if (!Box.IsEmpty()) { Hud->NotifyHitBoxBeginCursorOver(FName(Box)); } Part = 2; Time = 0.f; }
				else if (Part == 2 && Time > 0.4f) { PC->ConsoleCommand(TEXT("Shot showui")); Part = 3; Time = 0.f; }
				else if (Part == 3 && Time > 0.5f)
				{
					MMOTestRun::Check(true, Name, Box);
					if (!Box.IsEmpty()) { Hud->NotifyHitBoxEndCursorOver(FName(Box)); }
					Open(*Hud, *Me, Name);
					Part = 0; Time = 0.f; ++Next;
				}
				return true;
			}));
		}));
}

#endif
