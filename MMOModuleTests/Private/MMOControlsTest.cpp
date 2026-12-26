// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Controls presses real keys and mouse buttons, through the player controller like the viewport does, and
// checks what the pawn, the camera, the pointer, the windows and the feet do.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Animation/AnimSequence.h"
#include "Animation/MMOAnimInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Input/MMOControls.h"
#include "InputKeyEventArgs.h"
#include "MassEntityManager.h"
#include "MMOTestRun.h"
#include "MMOLog.h"
#include "UI/MMOHUD.h"
#include "UI/MMOLanguage.h"
#include "Classes/MMOClassComponent.h"

namespace MMOControlsTest
{
	struct FRun;
	struct FStep
	{
		FString Name;
		float Seconds;
		TFunction<void(FRun&)> Begin;
		/** Called once when the time is up. */
		TFunction<bool(FRun&)> Check;
	};

	struct FRun : public TSharedFromThis<FRun>
	{
		TWeakObjectPtr<UWorld> World;
		TArray<FStep> Steps;
		int32 Index = -1;
		float Time = 0.f;
		bool bShots = false;
		FString Note;
		FMMOControls Before = FMMOControls::Get();

		// Taken when a step begins.
		FVector From;
		FRotator View;
		float BodyYaw = 0.f;
		float Peak = 0.f;
		FVector FootMin, FootMax;

		AMMOPlayerController* PC() const { return World.IsValid() ? Cast<AMMOPlayerController>(World->GetFirstPlayerController()) : nullptr; }
		AMMOPlayerCharacter* Me() const { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
		AMMOHUD* Hud() const { return PC() ? Cast<AMMOHUD>(PC()->GetHUD()) : nullptr; }

		UMMOAnimInstance* Anim() const { return Cast<UMMOAnimInstance>(Me()->GetMesh()->GetAnimInstance()); }
		FVector Hand() const { return Me()->GetActorTransform().InverseTransformPosition(Me()->GetMesh()->GetBoneLocation(TEXT("hand_r"))); }
		FVector HandFrom;
		bool bFoeNear = false;

		void Key(FKey K, bool bDown) const { PC()->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); }
		void Tap(FKey K) const { Key(K, true); Key(K, false); }
		void Mouse(float X, float Y) const
		{
			if (X != 0.f) { PC()->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseX, IE_Axis, X, 1)); }
			if (Y != 0.f) { PC()->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::MouseY, IE_Axis, Y, 1)); }
		}
		void Shot(const TCHAR* Name) const
		{
			if (bShots) { UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), Name); PC()->ConsoleCommand(TEXT("Shot showui")); }
		}
		FVector Moved() const { return FRotator(0.f, View.Yaw, 0.f).UnrotateVector(Me()->GetActorLocation() - From); }
		float BodyTurned() const { return FRotator::NormalizeAxis(Me()->GetActorRotation().Yaw - BodyYaw); }
		float ViewTurned() const { return FRotator::NormalizeAxis(PC()->GetControlRotation().Yaw - View.Yaw); }
		float FootTravel() const { return (FootMax - FootMin).Size(); }

		void Add(const TCHAR* Name, float Seconds, TFunction<void(FRun&)> Begin, TFunction<bool(FRun&)> Check) { Steps.Add({ Name, Seconds, MoveTemp(Begin), MoveTemp(Check) }); }
		void Pause(float Seconds) { Add(TEXT(""), Seconds, [](FRun&) {}, [](FRun&) { return true; }); }

		/** Holds a key and then looks at where the pawn went. */
		void AddMove(const TCHAR* Name, EMMOCommand Command, float Seconds, TFunction<bool(FRun&, const FVector&)> Check)
		{
			Add(Name, Seconds, [Command](FRun& R) { R.Key(FMMOControls::Get().GetKey(Command), true); }, [Command, Check](FRun& R)
			{
				const FVector M = R.Moved();
				R.Note = FString::Printf(TEXT("vor %.0f, rechts %.0f, hoch %.0f cm, Figur %.0f Grad, Kamera %.0f Grad, Fuss %.0f cm, %s"), M.X, M.Y, R.Peak, R.BodyTurned(), R.ViewTurned(), R.FootTravel(),
					*GetNameSafe(R.Anim() ? R.Anim()->GetBase() : nullptr));
				const bool bOk = Check(R, M);
				R.Key(FMMOControls::Get().GetKey(Command), false);
				return bOk;
			});
			Pause(0.5f);
		}

		bool Tick(float Dt)
		{
			if (!World.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); Finish(); return false; }
			AMMOPlayerCharacter* Pawn = Me();
			if (!Pawn || !Hud()) { return true; }
			if (Index < 0)
			{
				// The entity of a new pawn appears a few seconds after it does, on a big map later still.
				FMassEntityManager* EM = nullptr;
				FMassEntityHandle Entity;
				if (!Pawn->GetMassEntityData(EM, Entity) || !EM || !EM->IsEntityValid(Entity)) { return true; }
			}
			Time += Dt;
			if (Index < 0)
			{
				if (Time < 4.f) { return true; }
				Index = 0; Time = 0.f; Start();
				return true;
			}
			const FVector Foot = Pawn->GetMesh()->GetComponentTransform().InverseTransformPosition(Pawn->GetMesh()->GetBoneLocation(TEXT("foot_l")));
			FootMin = FootMin.ComponentMin(Foot); FootMax = FootMax.ComponentMax(Foot);
			Peak = FMath::Max(Peak, float(Pawn->GetActorLocation().Z - From.Z));
			if (Time < Steps[Index].Seconds) { return true; }

			Note.Reset();
			const bool bOk = Steps[Index].Check(*this);
			if (!Steps[Index].Name.IsEmpty())
			{
				MMOTestRun::Check(bOk, FString::Printf(TEXT("[%s] %s"), World->GetNetMode() == NM_Client ? TEXT("Client") : TEXT("Host"), *Steps[Index].Name), Note);
			}
			Time = 0.f;
			if (++Index < Steps.Num()) { Start(); return true; }
			Finish();
			return false;
		}

		void Start()
		{
			From = Me()->GetActorLocation();
			View = PC()->GetControlRotation();
			BodyYaw = Me()->GetActorRotation().Yaw;
			Peak = 0.f;
			FootMin = FVector(1e9); FootMax = FVector(-1e9);
			Steps[Index].Begin(*this);
		}

		void Finish()
		{
			FMMOControls::Get() = Before; // the player's own keys
			FMMOControls::Get().Save();
			MMOTestRun::End();
		}
	};

	static void Build(FRun& R)
	{
		R.Add(TEXT("Mauszeiger sichtbar"), 0.1f, [](FRun&) {}, [](FRun& R) { return R.PC()->ShouldShowMouseCursor(); });
		R.AddMove(TEXT("vorwaerts"), EMMOCommand::Forward, 1.2f, [](FRun& R, const FVector& M) { return M.X > 300 && FMath::Abs(M.Y) < 40 && R.FootTravel() > 25; });
		R.AddMove(TEXT("rueckwaerts ohne Umdrehen"), EMMOCommand::Back, 1.2f, [](FRun& R, const FVector& M) { return M.X < -150 && FMath::Abs(M.Y) < 40 && FMath::Abs(R.BodyTurned()) < 15 && R.FootTravel() > 15; });
		R.AddMove(TEXT("seitwaerts links"), EMMOCommand::StrafeLeft, 1.2f, [](FRun& R, const FVector& M) { return M.Y < -300 && FMath::Abs(M.X) < 40 && FMath::Abs(R.ViewTurned()) < 5; });
		R.AddMove(TEXT("seitwaerts rechts"), EMMOCommand::StrafeRight, 1.2f, [](FRun& R, const FVector& M) { return M.Y > 300 && FMath::Abs(M.X) < 40 && FMath::Abs(R.ViewTurned()) < 5; });
		R.AddMove(TEXT("nach links drehen"), EMMOCommand::TurnLeft, 0.6f, [](FRun& R, const FVector& M) { return R.BodyTurned() < -60 && R.ViewTurned() < -60 && M.Size2D() < 20; });
		R.AddMove(TEXT("nach rechts drehen"), EMMOCommand::TurnRight, 0.6f, [](FRun& R, const FVector& M) { return R.BodyTurned() > 60 && R.ViewTurned() > 60 && M.Size2D() < 20; });
		R.AddMove(TEXT("springen"), EMMOCommand::Jump, 0.5f, [](FRun& R, const FVector&) { return R.Peak > 50; });
		R.Pause(0.8f);

		const TPair<const TCHAR*, EMMOAction> Actions[] = { { TEXT("Schuss zeigt sich am Koerper"), EMMOAction::Shoot }, { TEXT("Schlag zeigt sich am Koerper"), EMMOAction::Melee },
			{ TEXT("Zaubern zeigt sich am Koerper"), EMMOAction::Cast }, { TEXT("Treffer zeigt sich am Koerper"), EMMOAction::Hit } };
		for (const auto& A : Actions)
		{
			R.Add(A.Key, 0.25f, [Which = A.Value](FRun& R) { R.HandFrom = R.Hand(); if (R.Anim()) { R.Anim()->PlayAction(Which); } }, [Which = A.Value](FRun& R)
			{
				const double Way = FVector::Dist(R.Hand(), R.HandFrom);
				R.Note = FString::Printf(TEXT("Hand %.0f cm"), Way);
				R.Shot(TEXT("aktion"));
				return R.Anim() && (R.Anim()->GetAction() == Which || (Which == EMMOAction::Hit && R.Anim()->IsFlinching())) && Way > (Which == EMMOAction::Hit ? 2.0 : 15.0);
			});
			R.Add(TEXT(""), 1.f, [](FRun& R) { if (R.Anim()) { R.Anim()->PlayAction(EMMOAction::None); } }, [](FRun&) { return true; });
		}

		R.Add(TEXT("Maus ohne Taste dreht nicht"), 0.4f, [](FRun& R) { R.Mouse(60, 30); }, [](FRun& R)
		{
			R.Note = FString::Printf(TEXT("Kamera %.1f Grad"), R.ViewTurned());
			return FMath::Abs(R.ViewTurned()) < 0.5f;
		});
		R.Add(TEXT("linke Taste blendet den Zeiger aus"), 0.2f, [](FRun& R) { R.Key(EKeys::LeftMouseButton, true); }, [](FRun& R) { return !R.PC()->bShowMouseCursor && R.PC()->IsTurningCamera(); });
		R.Add(TEXT("Ziehen dreht nur die Kamera: rechts und nach oben"), 0.3f, [](FRun& R) { R.Mouse(250, 60); }, [](FRun& R)
		{
			const float Up = FRotator::NormalizeAxis(R.PC()->GetControlRotation().Pitch - R.View.Pitch);
			R.Note = FString::Printf(TEXT("Kamera %.1f Grad, hoch %.1f, Figur %.1f"), R.ViewTurned(), Up, R.BodyTurned());
			R.Shot(TEXT("kamera"));
			return R.ViewTurned() > 5 && Up > 1 && FMath::Abs(R.BodyTurned()) < 2;
		});
		R.Add(TEXT("nach dem Loslassen steht die Kamera wieder hinter der Figur"), 1.6f, [](FRun& R) { R.Key(EKeys::LeftMouseButton, false); }, [](FRun& R)
		{
			const float Off = FRotator::NormalizeAxis(R.PC()->GetControlRotation().Yaw - R.Me()->GetActorRotation().Yaw);
			R.Note = FString::Printf(TEXT("%.1f Grad daneben"), Off);
			return R.PC()->bShowMouseCursor && FMath::Abs(Off) < 3;
		});

		R.Add(TEXT("rechte Taste blendet den Zeiger aus und lenkt"), 0.2f, [](FRun& R) { R.Key(EKeys::RightMouseButton, true); }, [](FRun& R) { return !R.PC()->bShowMouseCursor && R.PC()->IsSteering(); });
		R.Add(TEXT("Ziehen mit rechts dreht Figur und Kamera zusammen"), 0.5f, [](FRun& R) { R.Mouse(250, 0); }, [](FRun& R)
		{
			R.Note = FString::Printf(TEXT("Kamera %.1f Grad, Figur %.1f"), R.ViewTurned(), R.BodyTurned());
			return R.ViewTurned() > 5 && FMath::Abs(R.ViewTurned() - R.BodyTurned()) < 3;
		});
		R.AddMove(TEXT("beim Lenken gehen A und D zur Seite"), EMMOCommand::TurnLeft, 0.8f, [](FRun& R, const FVector& M) { return M.Y < -150 && FMath::Abs(R.ViewTurned()) < 3; });
		R.Add(TEXT("beide Tasten: laufen"), 0.9f, [](FRun& R) { R.Key(EKeys::LeftMouseButton, true); }, [](FRun& R)
		{
			const FVector M = R.Moved();
			R.Note = FString::Printf(TEXT("vor %.0f, rechts %.0f cm"), M.X, M.Y);
			return M.X > 200 && FMath::Abs(M.Y) < 40;
		});
		R.Add(TEXT("losgelassen steht die Figur, der Zeiger ist wieder da"), 0.8f, [](FRun& R) { R.Key(EKeys::LeftMouseButton, false); R.Key(EKeys::RightMouseButton, false); }, [](FRun& R)
		{
			return R.PC()->bShowMouseCursor && !R.PC()->IsSteering() && R.Me()->GetVelocity().Size() < 5.f;
		});

		const TPair<EMMOCommand, bool (AMMOHUD::*)() const> Windows[] = { { EMMOCommand::Inventory, &AMMOHUD::IsInventoryOpen }, { EMMOCommand::QuestLog, &AMMOHUD::IsQuestLogOpen },
			{ EMMOCommand::Talents, &AMMOHUD::IsTalentsOpen }, { EMMOCommand::Achievements, &AMMOHUD::IsAchievementsOpen }, { EMMOCommand::Guild, &AMMOHUD::IsGuildOpen } };
		for (const auto& W : Windows)
		{
			const FString Label = FMMOControls::Info(W.Key).Label.ToString();
			R.Add(*(Label + TEXT(" per Taste auf")), 0.15f, [C = W.Key](FRun& R) { R.Tap(FMMOControls::Get().GetKey(C)); }, [F = W.Value](FRun& R) { return (R.Hud()->*F)(); });
			R.Add(*(Label + TEXT(" per Esc zu")), 0.15f, [](FRun& R) { R.Tap(EKeys::Escape); }, [F = W.Value](FRun& R) { return !(R.Hud()->*F)() && !R.Hud()->IsMenuOpen(); });
			R.Add(*(Label + TEXT(" per Knopf auf und zu")), 0.15f, [C = W.Key](FRun& R) { R.Hud()->NotifyHitBoxClick(*FString::Printf(TEXT("cmd_%d"), int32(C))); }, [F = W.Value](FRun& R)
			{
				const bool bOpen = (R.Hud()->*F)();
				R.Hud()->OnEscape();
				return bOpen && !(R.Hud()->*F)();
			});
		}
		R.Add(TEXT("Esc oeffnet das Menue"), 0.5f, [](FRun& R) { R.Tap(EKeys::Escape); }, [](FRun& R) { R.Shot(TEXT("menue")); return R.Hud()->IsMenuOpen(); });
		// Text with a key of its own, text in an asset, and back again.
		R.Add(TEXT("Sprache wechseln"), 0.6f, [](FRun& R) { R.Hud()->NotifyHitBoxClick(TEXT("menu_language")); }, [Before = FString(), Asset = FString()](FRun& R) mutable
		{
			const auto Name = [&R]() { return R.Me()->GetClasses() && R.Me()->GetClasses()->GetClassData(0) ? R.Me()->GetClasses()->GetClassData(0)->Description.ToString() : FString(); };
			Before = FMMOControls::Info(EMMOCommand::Forward).Label.ToString(); Asset = Name();
			const FString First = FMMOLanguage::GetCurrent();
			R.Shot(TEXT("sprache"));
			for (int32 i = 1; i < FMMOLanguage::GetAll().Num(); ++i) { FMMOLanguage::Next(); }
			const bool bOk = FMMOLanguage::GetAll().Num() > 1 && FMMOLanguage::GetCurrent() != First && FMMOControls::Info(EMMOCommand::Forward).Label.ToString() != Before && Name() != Asset;
			UE_LOG(LogMMO, Display, TEXT("Sprache %s '%s' '%s' -> %s '%s' '%s'"), *First, *Before, *Asset, *FMMOLanguage::GetCurrent(), *FMMOControls::Info(EMMOCommand::Forward).Label.ToString(), *Name());
			return bOk;
		});
		R.Add(TEXT("Steuerungsseite"), 0.8f, [](FRun& R) { R.Hud()->NotifyHitBoxClick(TEXT("menu_controls")); }, [](FRun& R) { R.Shot(TEXT("steuerung")); return R.Hud()->IsControlsOpen(); });
		R.Add(TEXT("Taste neu belegen"), 0.3f, [](FRun& R)
		{
			R.Hud()->NotifyHitBoxClick(*FString::Printf(TEXT("bind_%d"), int32(EMMOCommand::Inventory)));
			R.Tap(EKeys::L);
		}, [](FRun& R) { return FMMOControls::Get().GetKey(EMMOCommand::Inventory) == EKeys::L && R.PC()->GetWaitingCommand() == EMMOCommand::Count; });
		R.Add(TEXT("Esc fuehrt zurueck ins Spiel"), 0.2f, [](FRun& R) { R.Tap(EKeys::Escape); R.Tap(EKeys::Escape); }, [](FRun& R) { return !R.Hud()->IsMenuOpen(); });
		R.Add(TEXT("neue Taste wirkt"), 0.2f, [](FRun& R) { R.Tap(EKeys::L); }, [](FRun& R) { return R.Hud()->IsInventoryOpen(); });
		R.Add(TEXT("alte Taste wirkt nicht mehr"), 0.2f, [](FRun& R) { R.Hud()->OnEscape(); R.Tap(EKeys::I); }, [](FRun& R) { return !R.Hud()->IsInventoryOpen(); });
		R.Add(TEXT("zuruecksetzen"), 0.2f, [](FRun& R) { R.Hud()->NotifyHitBoxClick(TEXT("ctl_reset")); }, [](FRun&) { return FMMOControls::Get().GetKey(EMMOCommand::Inventory) == EKeys::I; });
		R.Add(TEXT("Tab waehlt ein Ziel"), 1.f, [](FRun& R)
		{
			// Look at the nearest enemy first, Tab only considers what is in front.
			AUnitBase* Best = nullptr;
			for (TActorIterator<AUnitBase> It(R.World.Get()); It; ++It)
			{
				if (It->TeamId != R.Me()->TeamId && (!Best || R.Me()->GetDistanceTo(*It) < R.Me()->GetDistanceTo(Best))) { Best = *It; }
			}
			if (Best) { R.PC()->SetControlRotation(FRotator(-10.f, (Best->GetActorLocation() - R.Me()->GetActorLocation()).Rotation().Yaw, 0.f)); }
			R.bFoeNear = Best && R.Me()->GetDistanceTo(Best) < 2500.f;
			R.Tap(FMMOControls::Get().GetKey(EMMOCommand::NextTarget));
		}, [](FRun& R)
		{
			R.Note = R.bFoeNear ? GetNameSafe(R.Me()->GetCurrentTarget()) : TEXT("kein Gegner in Reichweite");
			return !R.bFoeNear || R.Me()->GetCurrentTarget();
		});
	}

	static FAutoConsoleCommandWithWorldAndArgs GControls(TEXT("MMO.Test.Controls"), TEXT("Presses keys and mouse buttons and checks what happens, in every game window of this process. 'shots' takes screenshots."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			const bool bShots = Args.Contains(TEXT("shots"));
			MMOTestRun::Begin(); // held until all windows have started
			// One window after the other: they share the key bindings.
			TSharedRef<TArray<TSharedRef<FRun>>> Runs = MakeShared<TArray<TSharedRef<FRun>>>();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Runs, bShots, Waited = 0.f, Current = 0](float Dt) mutable
			{
				if (Runs->IsEmpty())
				{
					Waited += Dt;
					for (const FWorldContext& Context : GEngine->GetWorldContexts())
					{
						UWorld* World = Context.World();
						if (!World || !World->IsGameWorld() || !World->GetFirstPlayerController() || !Cast<AMMOPlayerController>(World->GetFirstPlayerController())) { continue; }
						TSharedRef<FRun> Run = MakeShared<FRun>();
						Run->World = World; Run->bShots = bShots;
						Build(*Run);
						Runs->Add(Run);
					}
					if (Runs->IsEmpty() && Waited < 60.f) { return true; }
					if (Runs->IsEmpty()) { MMOTestRun::Check(false, TEXT("Start"), TEXT("kein Spieler")); MMOTestRun::End(); return false; }
					for (int32 i = 1; i < Runs->Num(); ++i) { MMOTestRun::Begin(); }
				}
				if (!(*Runs)[Current]->Tick(Dt)) { ++Current; }
				return Current < Runs->Num();
			}));
		}));
}

#endif
