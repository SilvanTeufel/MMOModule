// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Show plays effects side by side in front of a fixed camera and takes pictures at fixed times. Arguments are
// names of visuals (Spell_Fireball, Status_Burn, Attack_Sword) or single layers: k:Mesh:Material:Start:End:Seconds:R:G:B:Z,
// with "decal" as the mesh for a decal of that radius. cols=4 sets the number in a row, times=0.1,0.3 the moments.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Camera/CameraActor.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Components/CapsuleComponent.h"
#include "Engine/TargetPoint.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "MMOTestRun.h"
#include "Materials/MaterialInterface.h"
#include "UObject/StrongObjectPtr.h"
#include "Visual/MMOEffects.h"

namespace MMOShowTest
{
	static const TCHAR* Root = TEXT("/MMOModule/MMOModule/Effects/");

	static UMMOAbilityVisual* Find(const FString& Name)
	{
		if (!Name.StartsWith(TEXT("k:")))
		{
			for (const TCHAR* Folder : { TEXT("Spells"), TEXT("Status"), TEXT("Attacks"), TEXT("Abilities") })
			{
				if (UMMOAbilityVisual* Found = LoadObject<UMMOAbilityVisual>(nullptr, *FString::Printf(TEXT("%s%s/DA_MMO_%s.DA_MMO_%s"), Root, Folder, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet)) { return Found; }
			}
			return nullptr;
		}
		TArray<FString> P;
		Name.ParseIntoArray(P, TEXT(":"));
		P.SetNum(10);
		UMMOAbilityVisual* Made = NewObject<UMMOAbilityVisual>();
		FMMOEffectLayer& Layer = Made->Layers.AddDefaulted_GetRef();
		UMaterialInterface* Material = LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%sMaterials/M_MMO_FX_%s.M_MMO_FX_%s"), Root, *P[2], *P[2]));
		const bool bDecal = P[1] == TEXT("decal");
		Layer.Phase = bDecal ? EMMOEffectPhase::Area : EMMOEffectPhase::Impact;
		if (bDecal) { Layer.Decal = Material; Layer.DecalRadius = FCString::Atof(*P[3]); }
		else
		{
			Layer.Material = Material;
			Layer.Mesh = LoadObject<UStaticMesh>(nullptr, *(P[1] == TEXT("Sphere") || P[1] == TEXT("Plane") || P[1] == TEXT("Cylinder")
				? FString::Printf(TEXT("/Engine/BasicShapes/%s.%s"), *P[1], *P[1]) : FString::Printf(TEXT("%sMeshes/SM_MMO_FX_%s.SM_MMO_FX_%s"), Root, *P[1], *P[1])));
			Layer.StartScale = FVector(FCString::Atof(*P[3]));
			Layer.EndScale = FVector(FCString::Atof(*P[4]));
			Layer.Offset.Z = FCString::Atof(*P[9]);
		}
		Layer.Duration = FMath::Max(0.05f, FCString::Atof(*P[5]));
		Layer.Color = FLinearColor(FCString::Atof(*P[6]), FCString::Atof(*P[7]), FCString::Atof(*P[8]));
		return Made;
	}

	static FAutoConsoleCommandWithWorldAndArgs GShow(TEXT("MMO.Test.Show"), TEXT("Plays effects side by side and takes pictures."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			MMOTestRun::Begin();
			struct FState
			{
				TArray<TStrongObjectPtr<UMMOAbilityVisual>> Visuals;
				TArray<TWeakObjectPtr<AActor>> From, To;
				TArray<float> Times = { 0.1f, 0.3f, 0.6f, 1.1f };
				TWeakObjectPtr<ACameraActor> Camera;
				int32 Columns = 4, Next = 0;
				float Time = -7.f, Wide = 460.f, Lead = 0.f;
				bool bCast = false, bPlayed = false, bAlone = false;
			};
			TSharedRef<FState> State = MakeShared<FState>();
			for (const FString& Arg : Args)
			{
				if (Arg.StartsWith(TEXT("cols="))) { State->Columns = FCString::Atoi(*Arg.Mid(5)); continue; }
				if (Arg.StartsWith(TEXT("wide="))) { State->Wide = FCString::Atof(*Arg.Mid(5)); continue; }
				if (Arg.StartsWith(TEXT("cast="))) { State->Lead = FCString::Atof(*Arg.Mid(5)); continue; }
				if (Arg.StartsWith(TEXT("times=")))
				{
					TArray<FString> Parts;
					Arg.Mid(6).ParseIntoArray(Parts, TEXT("/"));
					State->Times.Reset();
					for (const FString& Part : Parts) { State->Times.Add(FCString::Atof(*Part)); }
					continue;
				}
				UMMOAbilityVisual* Visual = Find(Arg);
				MMOTestRun::Check(Visual != nullptr, Arg, FString());
				if (Visual) { State->Visuals.Emplace(Visual); }
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([State](float Dt)
			{
				UWorld* World = nullptr;
				for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); } }
				APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
				AMMOPlayerCharacter* Me = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
				if (!Me) { return true; }
				State->Time += World->GetDeltaSeconds();
				UMMOEffectSubsystem* Effects = World->GetSubsystem<UMMOEffectSubsystem>();
				if (!State->Camera.IsValid())
				{
					FVector At = Me->GetActorLocation() + FVector(-2500.0, -2500.0, 0.0);
					FHitResult Floor;
					if (World->LineTraceSingleByChannel(Floor, At + FVector(0.0, 0.0, 500.0), At - FVector(0.0, 0.0, 3000.0), ECC_WorldStatic)) { At.Z = Floor.ImpactPoint.Z + 90.0; }
					const int32 Rows = FMath::DivideAndRoundUp(State->Visuals.Num(), State->Columns);
					for (int32 i = 0; i < State->Visuals.Num(); ++i)
					{
						const FVector Place = At + FVector(-double(i / State->Columns) * State->Wide * 1.15, (i % State->Columns - (State->Columns - 1) * 0.5) * State->Wide, 0.0);
						const bool bFlies = State->Visuals[i]->Layers.ContainsByPredicate([](const FMMOEffectLayer& L) { return L.Phase == EMMOEffectPhase::Flight; });
						for (const bool bTo : { false, true })
						{
							// Somebody to scale it by, too.
							const FVector Spot = Place + FVector(0.0, bFlies ? (bTo ? 0.3 : -0.3) * State->Wide : 0.0, 0.0);
							AActor* Made = World->SpawnActor<ATargetPoint>(Spot, FRotator(0.f, 90.f, 0.f));
							Made->SetActorHiddenInGame(false);
							UCapsuleComponent* Capsule = NewObject<UCapsuleComponent>(Made);
							Capsule->InitCapsuleSize(34.f, 90.f);
							Capsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
							Capsule->SetWorldTransform(Made->GetActorTransform());
							Made->SetRootComponent(Capsule);
							Capsule->RegisterComponent();
							if (bTo || bFlies)
							{
								USkeletalMeshComponent* Body = NewObject<USkeletalMeshComponent>(Made);
								Body->SetSkeletalMeshAsset(Me->GetMesh()->GetSkeletalMeshAsset());
								Body->SetupAttachment(Made->GetRootComponent());
								Body->SetRelativeLocationAndRotation(FVector(0.0, 0.0, -90.0), FRotator(0.f, bTo && bFlies ? 90.f : -90.f, 0.f));
								Body->RegisterComponent();
								Body->SetVisibility(true);
								Body->SetReceivesDecals(false);
							}
							(bTo ? State->To : State->From).Add(Made);
						}
					}
					State->Camera = World->SpawnActor<ACameraActor>();
					const double Back = State->Columns * State->Wide * 0.50 + 60.0;
					const FVector Eye = At + FVector(Back, 0.0, Back * 0.30 + Rows * 60.0);
					State->Camera->SetActorLocationAndRotation(Eye, (At + FVector(-(Rows - 1) * State->Wide * 0.5, 0.0, 10.0) - Eye).Rotation());
					PC->SetViewTarget(State->Camera.Get());
					if (PC->GetHUD()) { PC->GetHUD()->bShowHUD = false; }
					TArray<const UMMOAbilityVisual*> All;
					for (const TStrongObjectPtr<UMMOAbilityVisual>& Visual : State->Visuals) { All.Add(Visual.Get()); }
					Effects->Warm(All, State->To[0].Get());
				}
				if (!State->bCast && State->Lead > 0.f && State->Time >= -State->Lead)
				{
					State->bCast = true;
					for (int32 i = 0; i < State->Visuals.Num(); ++i) { Effects->PlayCast(State->Visuals[i].Get(), State->From[i].Get(), State->Lead + 0.02f); }
				}
				if (!State->bPlayed && State->Time >= 0.f)
				{
					State->bPlayed = true;
					State->Time = 0.f;
					for (int32 i = 0; i < State->Visuals.Num(); ++i)
					{
						const bool bFlies = State->From[i]->GetActorLocation() != State->To[i]->GetActorLocation();
						// What goes off around a place is told the ground there, as in the game.
						const bool bGround = !State->Visuals[i]->Layers.ContainsByPredicate([](const FMMOEffectLayer& L) { return L.Phase == EMMOEffectPhase::Impact; }) || State->Visuals[i]->GetName().Contains(TEXT("Nova"));
						if (State->Visuals[i]->GetName().Contains(TEXT("Status"))) { Effects->PlayCast(State->Visuals[i].Get(), State->To[i].Get(), 3.f); }
						Effects->PlayRelease(State->Visuals[i].Get(), State->From[i].Get(), bGround ? nullptr : State->To[i].Get(), State->To[i]->GetActorLocation() - FVector(0.0, 0.0, bGround ? 90.0 : 0.0), State->Visuals[i]->FallSeconds > 0.f ? State->Visuals[i]->FallSeconds : 0.1f, bFlies ? 0.35f : 0.f, 260.f);
					}
				}
				if (State->Next < State->Times.Num() && State->Time >= State->Times[State->Next]) { ++State->Next; PC->ConsoleCommand(TEXT("Shot")); }
				if (State->Next < State->Times.Num() || State->Time < State->Times.Last() + 0.7f) { return true; }
				MMOTestRun::End();
				return false;
			}));
		}));
}

#endif
