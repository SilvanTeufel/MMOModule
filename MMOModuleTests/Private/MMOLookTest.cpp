// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Look: turns the anime look on and off with the button in the menu, checks that it is on the screen and what it
// costs. "poses" shows the fighting stance of every class instead. "shots" takes pictures.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Animation/MMOAnimInstance.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/MMOInventoryComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "RHI.h"
#include "UnrealClient.h"
#include "Engine/GameViewportClient.h"
#include "RHIStats.h"
#include "Progression/MMOProgressionComponent.h"
#include "UI/MMOHUD.h"
#include "UI/MMOLook.h"

namespace MMOLookTest
{
	struct FRun : TSharedFromThis<FRun>
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ACameraActor> Camera;
		TArray<FName> Classes, Weapons;
		EMMOLook Before = UMMOLookComponent::Get();
		bool bShots = false, bPoses = false, bShot = false;
		TArray<FLinearColor> Plain, Picture;
		FDelegateHandle Handle;
		bool bAsked = false;
		int32 Step = -1, Frames = 0;
		float Time = 0.f, Waited = 0.f;
		double Sum = 0.0, Cost[3] = { 0.0, 0.0, 0.0 };

		APlayerController* PC() const { return World.IsValid() ? World->GetFirstPlayerController() : nullptr; }
		AMMOPlayerCharacter* Me() const { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
		void Shot(const FString& Name) const { if (bShots) { UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), *Name); PC()->ConsoleCommand(TEXT("Shot")); } }

		static bool Fail() { MMOTestRun::Check(false, TEXT("Start"), TEXT("kein Spieler")); MMOTestRun::End(); return false; }

		bool Tick(float Dt)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) // the command may come before the map is there
			{
				if (!World.IsValid() && Context.World() && Context.World()->IsGameWorld() && Context.World()->GetFirstPlayerController()) { World = Context.World(); }
			}
			if (!World.IsValid()) { return (Waited += Dt) < 90.f || Fail(); }
			AMMOHUD* Hud = PC() ? Cast<AMMOHUD>(PC()->GetHUD()) : nullptr;
			if (!Me() || !Hud) { return true; }
			Time += Dt;
			return bPoses ? Pose() : Look(*Hud);
		}

		/** Asks for the picture, it comes with the next frame. */
		void Ask(TSharedRef<FRun> Self)
		{
			Picture.Reset();
			if (!Handle.IsValid())
			{
				Handle = UGameViewportClient::OnScreenshotCaptured().AddLambda([Self](int32 W, int32 H, const TArray<FColor>& Pixels)
				{
					// The middle, coarse.
					for (int32 y = H / 5; y < H * 4 / 5; y += 3) { for (int32 x = W / 5; x < W * 4 / 5; x += 3) { const FColor& P = Pixels[y * W + x]; Self->Picture.Add(FLinearColor(P.R, P.G, P.B)); } }
				});
			}
			FScreenshotRequest::RequestScreenshot(false);
		}

		bool Look(AMMOHUD& Hud)
		{
			if (Step < 0) { if (Time < 8.f) { return true; } UMMOLookComponent::Set(EMMOLook::Natural); Step = 0; Time = 0.f; return true; }
			const UMMOLookComponent* Look = Hud.FindComponentByClass<UMMOLookComponent>();
			if (Time < 1.5f) { return true; }
			if (!bAsked) { Sum += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()); ++Frames; }
			if (Time > 2.2f && !bShot) { bShot = true; Shot(FString::Printf(TEXT("look%d"), Step)); }
			if (Time < 4.f) { return true; }
			const int32 Kind = Step % 3;
			if (!bShots && !bAsked) { bAsked = true; Ask(AsShared()); return true; }
			if (!bShots && Picture.IsEmpty() && Time < 7.f) { return true; }
			const TArray<FLinearColor> Now = Picture;
			bAsked = false;
			double Differs = 0.0;
			if (Kind == 0) { Plain = Now; }
			else { for (int32 i = 0; i < FMath::Min(Now.Num(), Plain.Num()); ++i) { Differs += (FMath::Abs(Now[i].R - Plain[i].R) + FMath::Abs(Now[i].G - Plain[i].G) + FMath::Abs(Now[i].B - Plain[i].B)) / 3.0 / Now.Num(); } }
			Cost[Kind] += Sum / FMath::Max(1, Frames) * 0.5;
			MMOTestRun::Check(Look && Look->IsShown() == (Kind != 0) && int32(UMMOLookComponent::Get()) == Kind && (bShots || FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) || Now.Num()) && (bShots || Kind == 0 || Differs > 3.0),
				FString::Printf(TEXT("Aussehen %s"), *UMMOLookComponent::GetLabel().ToString()), FString::Printf(TEXT("%.1f von 255 anders als natuerlich"), Differs));
			Time = 0.f; Sum = 0.0; Frames = 0; bShot = false;
			if (++Step < 6) { Hud.NotifyHitBoxClick(TEXT("menu_look")); return true; } // twice around: the second time everything is loaded
			UMMOLookComponent::Set(Before);
			UGameViewportClient::OnScreenshotCaptured().Remove(Handle);
			MMOTestRun::Check(Cost[2] - Cost[0] < 4.0, TEXT("Preis des Anime-Looks"), FString::Printf(TEXT("GPU %.2f ms natuerlich, %.2f leicht, %.2f Anime"), Cost[0], Cost[1], Cost[2]));
			MMOTestRun::End();
			return false;
		}

		bool Pose()
		{
			AMMOPlayerCharacter& P = *Me();
			if (!Camera.IsValid())
			{
				Camera = World->SpawnActor<ACameraActor>();
				Camera->GetCameraComponent()->SetFieldOfView(38.f);
				if (bShots) { PC()->SetViewTarget(Camera.Get()); PC()->GetHUD()->bShowHUD = false; }
			}
			const FVector Eye = P.GetActorLocation() + P.GetActorRotation().RotateVector(FVector(430.0, 250.0, 40.0));
			Camera->SetActorLocationAndRotation(Eye, (P.GetActorLocation() - FVector(0, 0, 12) - Eye).Rotation());
			if (Step < 0) { if (Time < 8.f) { return true; } Step = 0; Time = 0.f; return true; }
			// The weapon makes the class.
			UMMOInventoryComponent* Bag = P.GetInventory();
			if (Time < 1.f && Bag->GetEquippedId(EMMOEquipSlot::Weapon) != Weapons[Step])
			{
				P.GetProgression()->Level = 10;
				P.GetClasses()->ChooseClass(Classes[Step]);
				const int32 Index = Bag->GetBagItemIds().IndexOfByKey(Weapons[Step]);
				if (Index != INDEX_NONE) { Bag->Server_EquipFromBag(Index); } else { Bag->AddToBagById(Weapons[Step]); }
				return true;
			}
			UMMOAnimInstance* Anim = Cast<UMMOAnimInstance>(P.GetMesh()->GetAnimInstance());
			if (Time > 1.f && Time < 1.4f && Anim) { Anim->PlayAction(EMMOAction::Hit); }
			if (Time < 2.8f) { return true; }
			Shot(Classes[Step].ToString());
			const FVector Hips = P.GetMesh()->GetBoneLocation("pelvis"), L = P.GetMesh()->GetBoneLocation("foot_l"), R = P.GetMesh()->GetBoneLocation("foot_r");
			const double Wide = FVector::Dist2D(L, R), High = Hips.Z - FMath::Min(L.Z, R.Z);
			// The sole of the lower foot against the ground.
			FHitResult Hit;
			const double Low = FMath::Min(P.GetMesh()->GetBoneLocation("ball_l").Z, P.GetMesh()->GetBoneLocation("ball_r").Z);
			World->LineTraceSingleByChannel(Hit, L + FVector(0, 0, 60), L - FVector(0, 0, 200), ECC_WorldStatic, FCollisionQueryParams(NAME_None, false, &P));
			const double Gap = Low - Hit.ImpactPoint.Z;
			UE_LOG(LogMMO, Display, TEXT("Hoehe: Figur %.1f ueber %s, Kapsel %.1f, Netz %.1f, Wurzel %.1f"), P.GetActorLocation().Z - Hit.ImpactPoint.Z, *GetNameSafe(Hit.GetActor()), P.GetSimpleCollisionHalfHeight(), P.GetMesh()->GetRelativeLocation().Z, P.GetMesh()->GetBoneLocation("root").Z - Hit.ImpactPoint.Z);
			MMOTestRun::Check(Wide > 48.0 && Wide < 120.0 && High < 85.0 && Gap < 4.0, FString::Printf(TEXT("Kampfhaltung %s"), *Classes[Step].ToString()), FString::Printf(TEXT("Waffe %d, Fuesse %.0f cm auseinander, Huefte %.0f cm darueber, Ballen %.1f cm ueber dem Boden"), int32(P.GetWeaponStyle()), Wide, High, Gap));
			Time = 0.f;
			if (++Step < Classes.Num()) { return true; }
			MMOTestRun::End();
			return false;
		}
	};

	static FAutoConsoleCommandWithWorldAndArgs GLook(TEXT("MMO.Test.Look"), TEXT("Turns the anime look on and off and measures it. Arguments: poses (fighting stance of every class instead), shots"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			TSharedRef<FRun> Run = MakeShared<FRun>();
			Run->bShots = Args.Contains(TEXT("shots"));
			Run->bPoses = Args.Contains(TEXT("poses"));
			Run->Weapons = { "sword_iron", "shield_iron", "dagger_iron", "staff_oak", "scepter_oak", "bow_hunter" };
			Run->Classes = { "Sword", "Shield", "Dagger", "Mage", "Healer", "Bow" };
			MMOTestRun::Begin();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
		}));
}

#endif
