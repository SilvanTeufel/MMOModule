// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Body: what the body does while the player only looks around. Feet that stay on the ground while he turns on
// the spot, the head that follows the camera, and blows that turn the whole body, standing and running. "shots" takes pictures.

#include "CoreMinimal.h"
#include "Animation/AnimMontage.h"

#if !UE_BUILD_SHIPPING

#include "Animation/MMOAnimInstance.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Mass/MassActorBindingComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"

namespace MMOBodyTest
{
	struct FStep { FString Name; TFunction<bool()> Run; float Limit; };
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TArray<FStep> GSteps;
	static int32 GStep = 0, GMark = 0, GFrom = 0;
	static float GTime = 0.f, GDelta = 0.f, GYaw = 0.f, GSum = 0.f, GMost = 0.f, GLast = 0.f, GShotAt = 0.f;
	static double GSlide = 0.0, GWay = 0.0;
	static FVector GFeet[2];
	static FString GNote;
	static bool GShots = false;
	static TWeakObjectPtr<ACameraActor> GCamera;

	static APlayerController* PC() { return GWorldPtr.IsValid() ? GWorldPtr->GetFirstPlayerController() : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static UMMOAnimInstance* Anim() { return Cast<UMMOAnimInstance>(Me()->GetMesh()->GetAnimInstance()); }
	static void Add(const FString& Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }
	static void Walk(float Forward) { if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("MMO.Test.CtrlForward"))) { Var->Set(Forward, ECVF_SetByConsole); } }
	static FVector Bone(FName Name) { return Me()->GetMesh()->GetBoneLocation(Name); }
	static void Shot(const FString& Name) { if (GShots) { UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), *Name); PC()->ConsoleCommand(TEXT("Shot")); } }
	/** Where the hips point, in the world. */
	static float HipYaw()
	{
		const FVector Across = Bone("thigh_r") - Bone("thigh_l");
		return float(FMath::RadiansToDegrees(FMath::Atan2(Across.Y, Across.X)));
	}

	/** How far a knee is beside the line from hip to foot, in cm. Outwards is above 0: bow legs. Inwards below: knock knees. */
	static float KneeOut(int32 Side)
	{
		const FVector Hip = Bone(Side ? "thigh_r" : "thigh_l"), Foot = Bone(Side ? "foot_r" : "foot_l"), Knee = Bone(Side ? "calf_r" : "calf_l");
		const FVector Across = (Bone("thigh_r") - Bone("thigh_l")).GetSafeNormal2D() * (Side ? 1.0 : -1.0);
		return float((Knee - FMath::ClosestPointOnSegment(Knee, Hip, Foot)) | Across);
	}

	static void AddTurn(float Speed)
	{
		Add(FString::Printf(TEXT("auf der Stelle drehen, %.0f Grad je Sekunde"), Speed), 6.f, [Speed]()
		{
			static float Since = 0.f;
			static bool bWasDown[2] = { false, false };
			static double Body = 0.0, Jump = 0.0, Speed2 = 0.0;
			static FVector Was;
			static float Still[2], Knock, Bow;
			if (GMark == 0) { GMark = 1; Knock = Bow = 0.f; for (int32 i = 0; i < 2; ++i) { Still[i] = KneeOut(i); } Body = Jump = Speed2 = 0.0; Was = Me()->GetActorLocation(); GYaw = float(Me()->GetActorRotation().Yaw); GSlide = GWay = 0.0; GFrom = Anim()->GetStepsOnSpot(); Since = 0.f; GSum = 0.f; GShotAt = 0.6f; }
			else
			{
				for (int32 i = 0; i < 2; ++i)
				{
					const FVector Now = Bone(i ? "foot_r" : "foot_l");
					const double Moved = FVector::Dist2D(Now, GFeet[i]);
					// What the body has turned, a foot without steps would have slid.
					GWay += FVector::Dist2D(Now, Me()->GetActorLocation()) * FMath::DegreesToRadians(FMath::Abs(Speed) * GDelta);
					if (Anim()->IsFootDown(i) && bWasDown[i]) { GSlide += Moved; }
					bWasDown[i] = Anim()->IsFootDown(i);
				}
			}
			{
				const FVector Here = Me()->GetActorLocation();
				const double Moved = FVector::Dist2D(Here, Was), MeshOff = FVector::Dist2D(Here, Me()->GetMesh()->GetComponentLocation());
				Body += Moved; Jump = FMath::Max(Jump, Moved); Speed2 = FMath::Max(Speed2, Me()->GetVelocity().Size2D());
				if (Moved > 20.0 || MeshOff > 20.0) { UE_LOG(LogMMO, Display, TEXT("MMO_BODY %.2f s: %s -> %s, Mesh %.0f cm daneben, v %.0f"), GTime, *Was.ToCompactString(), *Here.ToCompactString(), MeshOff, Me()->GetVelocity().Size2D()); }
				Was = Here;
			}
			for (int32 i = 0; i < 2; ++i) { const float More = KneeOut(i) - Still[i]; Knock = FMath::Min(Knock, More); Bow = FMath::Max(Bow, More); }
			GFeet[0] = Bone("foot_l"); GFeet[1] = Bone("foot_r");
			Since += GDelta;
			PC()->SetControlRotation(FRotator(-14.f, PC()->GetControlRotation().Yaw + Speed * GDelta, 0.f));
			if (Since > GShotAt && GShotAt < 1.3f) { Shot(FString::Printf(TEXT("turn%.0f"), Speed)); GShotAt += 0.13f; }
			if (Since < 2.f) { return false; }
			const int32 Count = Anim()->GetStepsOnSpot() - GFrom;
			GNote = FString::Printf(TEXT("%d Schritte, am Boden %.0f cm gerutscht, ohne Schritte waeren es %.0f; Koerper %.0f cm, groesster Sprung %.0f, Tempo %.0f; Knie hoechstens %.1f cm nach innen, %.1f nach aussen (im Stand %.1f und %.1f)"), Count, GSlide, GWay, Body, Jump, Speed2, -Knock, Bow, Still[0], Still[1]);
			return (Count >= 4 && GSlide < 0.25 * GWay && Knock > -5.f && Bow < 7.f) || (GTime = 1000.f, false);
		});
		Add(TEXT("danach stehen die Fuesse wieder richtig"), 1.6f, []()
		{
			const FVector2f Feet = Anim()->GetFeetYaw();
			GNote = FString::Printf(TEXT("%.1f und %.1f Grad"), Feet.X, Feet.Y);
			return GTime > 1.2f && FMath::Abs(Feet.X) < 5.f && FMath::Abs(Feet.Y) < 5.f;
		});
	}

	static void AddLook(const TCHAR* Name, float Pitch, float Least, float Most)
	{
		Add(Name, 2.f, [Pitch, Least, Most, Name = FString(Name)]()
		{
			// Before, straight ahead; then the head against that.
			if (GMark == 0) { PC()->SetControlRotation(FRotator(-14.f, PC()->GetControlRotation().Yaw, 0.f)); if (GTime < 0.7f) { return false; } GSum = float(Bone("head").Z); GMost = float((Bone("head") - Bone("neck_01")).Rotation().Pitch); GMark = 1; }
			PC()->SetControlRotation(FRotator(Pitch, PC()->GetControlRotation().Yaw, 0.f));
			const FRotator Head = Anim()->GetHeadLook();
			const float Tilt = float((Bone("head") - Bone("neck_01")).Rotation().Pitch) - GMost;
			GNote = FString::Printf(TEXT("Blick %.0f Grad, Hals %.0f Grad"), Head.Pitch, Tilt);
			if (GTime < 1.6f) { return false; }
			Shot(Name);
			return Head.Pitch > Least && Head.Pitch < Most && FMath::Abs(Tilt) > 3.f;
		});
	}

	static void AddSpin(const TCHAR* Name, float Turns, bool bRun)
	{
		Add(FString::Printf(TEXT("%s dreht den Koerper%s"), Name, bRun ? TEXT(" im Laufen") : TEXT("")), 4.f, [Turns, bRun, Name = FString(Name)]()
		{
			if (GMark == 0)
			{
				PC()->SetControlRotation(FRotator(-14.f, PC()->GetControlRotation().Yaw, 0.f));
				Walk(bRun ? 1.f : 0.f);
				if (GTime < 1.2f) { return false; }
				UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, *FString::Printf(TEXT("/MMOModule/MMOModule/Characters/Manny/Montages/AM_MMO_%s.AM_MMO_%s"), *Name, *Name));
				Anim()->PlayBodyMontage(Montage, false);
				GMark = 1; GSum = 0.f; GLast = HipYaw(); GShotAt = GTime + 0.1f;
				return false;
			}
			const float Now = HipYaw();
			GSum += FRotator::NormalizeAxis(Now - GLast);
			GLast = Now;
			if (GTime > GShotAt && GShotAt < 2.4f) { Shot(Name); GShotAt += 0.11f; }
			GNote = FString::Printf(TEXT("%.0f Grad"), GSum);
			if (GTime < 2.7f) { return false; }
			Walk(0.f);
			return FMath::Abs(FMath::Abs(GSum) - 360.f * Turns) < 40.f;
		});
	}

	static bool Tick(float)
	{
		if (!GWorldPtr.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
		if (!Me()) { return true; }
		GDelta = GWorldPtr->GetDeltaSeconds();
		GTime += GDelta;
		if (GShots)
		{
			if (!GCamera.IsValid())
			{
				GCamera = GWorldPtr->SpawnActor<ACameraActor>();
				GCamera->GetCameraComponent()->SetFieldOfView(40.f);
				PC()->SetViewTarget(GCamera.Get());
				if (PC()->GetHUD()) { PC()->GetHUD()->bShowHUD = false; }
			}
			// From the front and a little from the side, always from the same direction.
			const FVector Eye = Me()->GetActorLocation() + FVector(330.0, 190.0, 60.0);
			GCamera->SetActorLocationAndRotation(Eye, (Me()->GetActorLocation() - FVector(0, 0, 6) - Eye).Rotation());
		}
		const FStep& Step = GSteps[GStep];
		const bool bOk = Step.Run();
		if (!bOk && GTime < Step.Limit) { return true; }
		MMOTestRun::Check(bOk, Step.Name, GNote);
		GTime = 0.f; GMark = 0; GNote.Reset();
		if (++GStep < GSteps.Num()) { return true; }
		Walk(0.f);
		MMOTestRun::End();
		return false;
	}

	static void Build(const TArray<FString>& Args)
	{
		auto Has = [&Args](const TCHAR* Word) { return Args.Contains(Word) || !Args.ContainsByPredicate([](const FString& A) { return A != TEXT("shots"); }); };
		Add(TEXT("bereit"), 40.f, []() { return GTime > 6.f && Anim() && Me()->MassActorBindingComponent && Me()->MassActorBindingComponent->GetEntityHandle().IsSet(); });
		if (Has(TEXT("turn"))) { AddTurn(90.f); AddTurn(-170.f); AddTurn(360.f); }
		if (Has(TEXT("look"))) { AddLook(TEXT("nach oben sehen"), 35.f, 20.f, 50.f); AddLook(TEXT("nach unten sehen"), -60.f, -45.f, -20.f); }
		if (Has(TEXT("spin"))) { AddSpin(TEXT("Whirl"), 2.f, false); AddSpin(TEXT("Attack_Sword3"), 1.f, false); AddSpin(TEXT("Whirl"), 2.f, true); }
	}

	static FAutoConsoleCommandWithWorldAndArgs GBody(TEXT("MMO.Test.Body"), TEXT("Feet, head and turns of the body. Arguments: turn, look, spin, shots"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			MMOTestRun::Begin();
			GSteps.Reset(); GStep = 0; GTime = 0.f; GMark = 0;
			GShots = Args.Contains(TEXT("shots"));
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Args, Waited = 0.f](float Dt) mutable
			{
				if (!GSteps.IsEmpty()) { return Tick(Dt); }
				Waited += Dt;
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					UWorld* World = Context.World();
					if (World && World->IsGameWorld() && World->GetFirstPlayerController() && Cast<AMMOPlayerCharacter>(World->GetFirstPlayerController()->GetPawn())) { GWorldPtr = World; break; }
				}
				if (GWorldPtr.IsValid() && Me()) { Build(Args); return true; }
				if (Waited < 90.f) { return true; }
				MMOTestRun::Check(false, TEXT("Start"), TEXT("kein Spieler"));
				MMOTestRun::End();
				return false;
			}));
		}));
}

#endif
