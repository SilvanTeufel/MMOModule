// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.World visits the places of the big zone: solid trees and rocks, the railway, the inn with its notice board
// and a meal, the portals with their instances, and the arena. Standalone or on the server. Arguments pick the parts:
// solid, onto, mount, ride, map, train, inn, guild, arena, Dampfwerk, Krypta, Kristalllabor, camps, shots.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Characters/MMOPlayerCharacter.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Camera/CameraActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WeaponComponent.h"
#include "Containers/Ticker.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "HAL/IConsoleManager.h"
#include "Instances/MMOArenaComponent.h"
#include "Instances/MMOArenaInstance.h"
#include "Instances/MMODungeonInstance.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Party/MMOGroupFinder.h"
#include "Progression/MMOProgressionComponent.h"
#include "Quests/MMOContracts.h"
#include "Quests/MMOQuestComponent.h"
#include "Spawning/MMOMobSpawner.h"
#include "Store/MMOVendor.h"
#include "UI/MMOHUD.h"
#include "Mass/MassActorBindingComponent.h"
#include "World/MMOMount.h"
#include "World/MMORailway.h"
#include "World/MMORespawnPoint.h"
#include "Abilities/MMOGameplayAbility.h"
#include "NavigationPath.h"
#include "NavigationSystem.h"
#include "World/MMOTrain.h"

namespace MMOWorldTest
{
	struct FStep { FString Name; TFunction<bool()> Run; float Limit; };
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TArray<FStep> GSteps;
	static int32 GStep = 0, GMark = 0;
	static float GTime = 0.f, GClock = 0.f, GWorst = 0.f, GBefore = 0.f;
	static FString GNote;
	static bool GShots = false;
	static FVector GAt, GGoal, GLast;
	static FString GFrom;

	static APlayerController* PC() { return GWorldPtr.IsValid() ? GWorldPtr->GetFirstPlayerController() : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static AMMOHUD* Hud() { return Cast<AMMOHUD>(PC()->GetHUD()); }
	static void Add(const FString& Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }
	static void Shot(const FString& Name)
	{
		if (GShots) { UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), *Name); PC()->ConsoleCommand(TEXT("Shot showui")); }
	}
	static void Walk(float Forward)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("MMO.Test.CtrlForward"))) { Var->Set(Forward, ECVF_SetByConsole); }
	}
	static void Look(const FVector& At, float Pitch = -12.f) { PC()->SetControlRotation(FRotator(Pitch, (At - Me()->GetActorLocation()).Rotation().Yaw, 0.f)); }
	static double Away(const FVector& From) { return FVector::Dist2D(From, Me()->GetActorLocation()); }

	template <class T> static T* First(TFunctionRef<bool(T&)> Accept)
	{
		for (TActorIterator<T> It(GWorldPtr.Get()); It; ++It) { if (Accept(**It)) { return *It; } }
		return nullptr;
	}

	/** One of the scattered things with free ground on the near side, so that nothing else can do the stopping. */
	static bool FindScattered(const TCHAR* Mesh, float Stop, double Ring, FVector& OutAt, FVector& OutFrom)
	{
		double Best = TNumericLimits<double>::Max();
		for (TObjectIterator<UInstancedStaticMeshComponent> It; It; ++It)
		{
			if (It->GetWorld() != GWorldPtr.Get() || !It->GetStaticMesh() || !It->GetStaticMesh()->GetName().EndsWith(Mesh)) { continue; }
			for (int32 i = 0; i < It->GetInstanceCount(); ++i)
			{
				FTransform T;
				It->GetInstanceTransform(i, T, true);
				const FVector P = T.GetLocation(), Out = P.GetSafeNormal2D();
				const double D = FMath::Abs(P.Size2D() - Ring);
				if (D > Best) { continue; }
				FHitResult Hit;
				const FVector A = P - Out * 600.0 + FVector(0.0, 0.0, 110.0), B = P - Out * (Stop + 60.0) + FVector(0.0, 0.0, 110.0);
				if (GWorldPtr->SweepSingleByObjectType(Hit, A, B, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(45.f))) { continue; }
				Best = D; OutAt = P; OutFrom = P - Out * 550.0;
			}
		}
		return Best < TNumericLimits<double>::Max();
	}

	/** Runs straight at it and must be stopped at its trunk. */
	static void AddSolid(const TCHAR* Mesh, float Stop)
	{
		Add(FString(TEXT("Hindernis ")) + Mesh, 14.f, [Mesh, Stop]()
		{
			if (GMark == 0)
			{
				if (!FindScattered(Mesh, Stop, 11000.0, GGoal, GAt)) { GNote = TEXT("keins gefunden"); return false; }
				Me()->DashTo(GAt + FVector(0.0, 0.0, 110.0));
				GMark = 1; GClock = GTime; GWorst = 1e6f;
				return false;
			}
			Look(GGoal);
			if (GTime - GClock < 1.f) { return false; }
			Walk(1.f);
			GWorst = FMath::Min(GWorst, float(Away(GGoal)));
			if (GTime - GClock < 4.5f) { return false; }
			Walk(0.f);
			if (GMark == 1) { GMark = 2; Shot(FString(TEXT("solid_")) + Mesh); }
			const double Beyond = FVector::DotProduct(Me()->GetActorLocation() - GGoal, (GGoal - GAt).GetSafeNormal2D());
			GNote = FString::Printf(TEXT("naechster Abstand %.0f, dahinter %.0f, gelaufen %.0f"), GWorst, Beyond, Away(GAt));
			return Beyond < 0.0 && GWorst > 20.f && Away(GAt) > 80.0;
		});
	}

	/** Runs, jumps and must stand on top. */
	static void AddOnto(const TCHAR* Mesh)
	{
		Add(FString(TEXT("springt auf ")) + Mesh, 14.f, [Mesh]()
		{
			if (GMark == 0)
			{
				if (!FindScattered(Mesh, 60.f, 5000.0, GGoal, GAt)) { GNote = TEXT("keins gefunden"); return false; }
				Me()->DashTo(GAt + FVector(0.0, 0.0, 110.0));
				GMark = 1;
				return false;
			}
			Look(GGoal);
			if (GTime < 1.5f) { return false; }
			const double Left = Away(GGoal), Feet = Me()->GetActorLocation().Z - Me()->GetSimpleCollisionHalfHeight() - GGoal.Z;
			Walk(Left > 25.0 ? 1.f : 0.f);
			Me()->SetInputButton(EMMOInputButton::Jump, Left < 190.0 && Feet < 20.0);
			if (Left > 60.0 || Feet < 45.0 || FMath::Abs(Me()->GetVelocity().Z) > 5.0) { GClock = GTime; }
			GNote = FString::Printf(TEXT("Fuesse %.0f cm ueber dem Boden, %.0f cm von der Mitte"), Feet, Left);
			if (GTime - GClock < 1.5f) { return false; }
			Me()->SetInputButton(EMMOInputButton::Jump, false);
			Shot(FString(TEXT("onto_")) + Mesh);
			return true;
		});
	}

	static void AddMount()
	{
		Add(TEXT("sanft aufsteigen"), 14.f, []()
		{
			static TWeakObjectPtr<AMMOMount> Horse;
			if (GMark == 0)
			{
				Horse = First<AMMOMount>([](AMMOMount& M) { return M.GetClass()->GetName().Contains(TEXT("Horse")) || M.GetClass()->GetName().Contains(TEXT("Pferd")); });
				if (!Horse.IsValid()) { GNote = TEXT("kein Pferd"); return false; }
				GMark = 1; Me()->DashTo(Horse->GetActorLocation() + Horse->GetActorRightVector() * 230.0 + FVector(0.0, 0.0, 110.0));
				return false;
			}
			Look(Horse->GetActorLocation());
			if (GTime < 3.f) { return false; }
			// The hips say what one sees. Measured over a twentieth of a second: the pose is one frame behind, so from one uneven frame to
			// the next the numbers would jump although nothing does. A real jump still counts in full.
			static float Since = 0.f;
			const FVector Hips = Me()->GetMesh()->GetBoneLocation(TEXT("pelvis"));
			if (GMark == 1) { GMark = 2; GClock = Since = GTime; GWorst = 0.f; GLast = Hips; Me()->Server_Interact(Horse.Get()); return false; }
			if (GTime - Since >= 0.05f)
			{
				const float Speed = float(FVector::Dist(Hips, GLast)) / (GTime - Since);
				if (Speed > GWorst) { GWorst = Speed; GBefore = GTime - GClock; }
				GLast = Hips; Since = GTime;
			}
			if (GMark < 7 && GTime - GClock > 0.2f * (GMark - 1)) { Shot(FString::Printf(TEXT("mount_%d"), GMark - 2)); ++GMark; }
			if (GTime - GClock < 3.f) { return false; }
			GNote = FString::Printf(TEXT("Huefte hoechstens %.0f cm/s, nach %.2f s"), GWorst, GBefore);
			return Me()->GetMount() == Horse.Get() && GWorst < 700.f;
		});
		Add(TEXT("Pferd haelt vor dem Baum"), 14.f, []()
		{
			AMMOMount* Horse = Me()->GetMount();
			if (GMark == 0)
			{
				if (!Horse || !FindScattered(TEXT("Tree"), 60.f, 11000.0, GGoal, GAt)) { GNote = TEXT("nichts gefunden"); return false; }
				Me()->TeleportServer(GAt + FVector(0.0, 0.0, 110.0));
				GMark = 1; GClock = GTime; GWorst = 1e6f;
				return false;
			}
			Look(GGoal);
			if (GTime - GClock < 1.f) { return false; }
			Walk(1.f);
			GWorst = FMath::Min(GWorst, float(Away(GGoal)));
			if (GTime - GClock < 4.5f) { return false; }
			Walk(0.f);
			Shot(TEXT("mount_tree"));
			const double Beyond = FVector::DotProduct(Me()->GetActorLocation() - GGoal, (GGoal - GAt).GetSafeNormal2D());
			GNote = FString::Printf(TEXT("naechster Abstand %.0f, dahinter %.0f, gelaufen %.0f"), GWorst, Beyond, Away(GAt));
			return Beyond < 0.0 && GWorst > 20.f && Away(GAt) > 80.0;
		});
	}

	/** The nearest straight lane along X with level, empty ground. */
	static bool FindLane(double Length, FVector& OutFrom)
	{
		TArray<FVector> Starts;
		for (int32 X = -10; X <= 10; ++X) { for (int32 Y = -10; Y <= 10; ++Y) { Starts.Add(Me()->GetActorLocation() + FVector(X * 1500.0, Y * 1500.0, 0.0)); } }
		Starts.Sort([](const FVector& A, const FVector& B) { return Away(A) < Away(B); });
		const FCollisionObjectQueryParams All(FCollisionObjectQueryParams::AllObjects);
		for (const FVector& Start : Starts)
		{
			double Low = 1e9, High = -1e9;
			bool bGround = true;
			for (int32 i = 0; i <= 6 && bGround; ++i)
			{
				FHitResult Hit;
				const FVector At(Start.X + Length * i / 6.0, Start.Y, Start.Z);
				bGround = GWorldPtr->LineTraceSingleByObjectType(Hit, At + FVector(0.0, 0.0, 3000.0), At - FVector(0.0, 0.0, 3000.0), FCollisionObjectQueryParams(ECC_WorldStatic));
				Low = FMath::Min(Low, Hit.ImpactPoint.Z);
				High = FMath::Max(High, Hit.ImpactPoint.Z);
			}
			if (!bGround || High - Low > 60.0) { continue; }
			FHitResult Hit;
			const FVector From(Start.X, Start.Y, High + 150.0);
			if (GWorldPtr->SweepSingleByObjectType(Hit, From, From + FVector(Length, 0.0, 0.0), FQuat::Identity, All, FCollisionShape::MakeSphere(120.f))) { continue; }
			OutFrom = FVector(Start.X, Start.Y, High + 110.0);
			return true;
		}
		return false;
	}

	/** Every gait from the side. Hooves on the ground stay there, the hands are at the reins, the hips above the saddle. */
	static void AddRide()
	{
		static TWeakObjectPtr<AMMOMount> Horse;
		static TWeakObjectPtr<ACameraActor> Camera;
		Add(TEXT("aufs Pferd"), 14.f, []()
		{
			if (GMark == 0)
			{
				Horse = First<AMMOMount>([](AMMOMount& M) { return M.HasCreature(); });
				if (!Horse.IsValid()) { GNote = TEXT("kein Pferd mit Skelett"); return false; }
				GMark = 1; Me()->DashTo(Horse->GetActorLocation() - Horse->GetActorRightVector() * 200.0 + FVector(0.0, 0.0, 110.0));
				return false;
			}
			if (!Camera.IsValid()) { Camera = GWorldPtr->SpawnActor<ACameraActor>(); PC()->SetViewTarget(Camera.Get()); }
			const FVector At = Horse->GetActorLocation() + FVector(0.0, 0.0, 120.0), From = At - Horse->GetActorRightVector() * 330.0 - Horse->GetActorForwardVector() * 230.0 + FVector(0.0, 0.0, 60.0);
			Camera->SetActorLocationAndRotation(From, (At - From).Rotation());
			if (GTime < 3.f) { return false; }
			if (GMark == 1) { GMark = 2; GClock = GTime; Me()->Server_Interact(Horse.Get()); }
			if (GMark < 9 && GTime - GClock > 0.22f * (GMark - 1)) { Shot(FString::Printf(TEXT("up_%d"), GMark - 2)); ++GMark; }
			return GMark == 9 && GTime - GClock > 2.5f && Me()->GetMount() == Horse.Get();
		});
		struct FPace { const TCHAR* Name; float Forward; bool bSprint; int32 Gait; };
		for (const FPace& Pace : { FPace{ TEXT("Schritt"), 0.19f, false, 0 }, FPace{ TEXT("Trab"), 0.42f, false, 1 }, FPace{ TEXT("Galopp"), 1.f, false, 2 }, FPace{ TEXT("Renngalopp"), 1.f, true, 3 } })
		{
			Add(FString(TEXT("reitet: ")) + Pace.Name, 12.f, [Pace]()
			{
				static FVector Hoof[4];
				static double Slide, Way, Hands, Hips;
				static int32 Frames, Steps;
				if (!Horse.IsValid() || !Me()->GetMount()) { GNote = TEXT("nicht auf dem Pferd"); return false; }
				USkeletalMeshComponent* Body = Horse->GetCreature();
				if (GMark == 0) { GMark = 1; GClock = GTime; Slide = Way = Hands = Hips = 0.0; Frames = Steps = 0; if (!FindLane(Pace.Forward * (Pace.bSprint ? 6600.0 : 4600.0), GAt)) { GNote = TEXT("keine freie Bahn"); return false; } Me()->TeleportServer(GAt); PC()->SetControlRotation(FRotator(-10.f, 0.f, 0.f)); }
				Walk(Pace.Forward);
				Me()->SetInputButton(EMMOInputButton::Sprint, Pace.bSprint);
				const FVector At = Horse->GetActorLocation() + FVector(0.0, 0.0, 125.0), From = At + Horse->GetActorRightVector() * 520.0 * (Pace.Gait % 2 ? -1.0 : 1.0) + Horse->GetActorForwardVector() * 60.0 + FVector(0.0, 0.0, 20.0);
				Camera->SetActorLocationAndRotation(From, (At - From).Rotation());
				ON_SCOPE_EXIT { GLast = Horse->GetActorLocation(); };
				static const TCHAR* Names[4] = { TEXT("hoof_f_l"), TEXT("hoof_f_r"), TEXT("hoof_h_l"), TEXT("hoof_h_r") };
				const float Dt = GWorldPtr->GetDeltaSeconds();
				const bool bSteady = GTime - GClock > 1.8f;
				for (int32 i = 0; i < 4; ++i)
				{
					const FVector Now = Body->GetSocketLocation(Names[i]);
					if (bSteady && Dt > 0.f && Now.Z - Horse->GetActorLocation().Z < 6.6) { Slide += FVector::Dist2D(Now, Hoof[i]) / Dt; ++Steps; }
					Hoof[i] = Now;
				}
				if (bSteady)
				{
					++Frames;
					Way += Dt > 0.f ? FVector::Dist2D(Horse->GetActorLocation(), GLast) / Dt : 0.0;
					const USkeletalMeshComponent* Rider = Me()->GetMesh();
					Hands = FMath::Max(Hands, FVector::Dist((Rider->GetBoneLocation(TEXT("hand_l")) + Rider->GetBoneLocation(TEXT("hand_r"))) * 0.5, Body->GetSocketLocation(TEXT("rein"))));
					Hips = FMath::Max(Hips, FVector::Dist2D(Rider->GetBoneLocation(TEXT("pelvis")), Body->GetSocketLocation(TEXT("saddle"))));
				}
				if (GMark < 5 && GTime - GClock > 2.2f + 0.37f * (GMark - 1)) { Shot(FString::Printf(TEXT("ride_%d_%d"), Pace.Gait, GMark)); ++GMark; }
				if (GTime - GClock < 4.2f) { return false; }
				Me()->SetInputButton(EMMOInputButton::Sprint, false);
				const double Speed = FVector::Dist2D(GAt, Me()->GetActorLocation()) / (GTime - GClock), Slip = Steps ? Slide / Steps : 1e6;
				GNote = FString::Printf(TEXT("%.0f cm/s (zuletzt %.0f), Gangart %d, Hufe am Boden rutschen %.0f cm/s, Haende %.0f cm vom Zuegel, Huefte %.0f cm neben dem Sattel"), Speed, Way / FMath::Max(1, Frames), Horse->GetGaitState().Gait, Slip, Hands, Hips);
				return Horse->GetGaitState().Gait == Pace.Gait && Slip < FMath::Max(60.0, Speed * 0.38) && Hands < 24.0 && Hips < 24.0;
			});
		}
		Add(TEXT("steigt ab"), 8.f, []()
		{
			if (GMark == 0) { if (GTime < 1.5f) { return false; } GMark = 1; GClock = GTime; Me()->Server_Interact(Horse.Get()); }
			const FVector At = Horse->GetActorLocation() + FVector(0.0, 0.0, 120.0), From = At - Horse->GetActorRightVector() * 330.0 - Horse->GetActorForwardVector() * 230.0 + FVector(0.0, 0.0, 60.0);
			Camera->SetActorLocationAndRotation(From, (At - From).Rotation());
			if (GMark < 6 && GTime - GClock > 0.18f * GMark) { Shot(FString::Printf(TEXT("down_%d"), GMark)); ++GMark; }
			if (GTime - GClock < 2.f) { return false; }
			const double Off = FVector::Dist2D(Me()->GetMesh()->GetBoneLocation(TEXT("pelvis")), Me()->GetActorLocation());
			GNote = FString::Printf(TEXT("Huefte %.0f cm neben der Figur"), Off);
			PC()->SetViewTarget(Me());
			return !Me()->GetMount() && Off < 25.0;
		});
	}

	static void AddMap()
	{
		Add(TEXT("grosse Karte"), 12.f, []()
		{
			if (GMark == 0) { GMark = 1; Me()->DashTo(FVector(1500.0, -1500.0, 110.0)); return false; }
			if (GMark == 1 && GTime > 2.f) { GMark = 2; Shot(TEXT("map_mini")); }
			if (GMark == 2 && GTime > 2.5f) { GMark = 3; Hud()->ToggleMap(); }
			if (GMark == 3 && GTime > 4.f) { GMark = 4; Shot(TEXT("map_big")); }
			if (GTime < 5.f) { return false; }
			Hud()->ToggleMap();
			return true;
		});
	}

	static void AddTrain()
	{
		Add(TEXT("Zug faehrt nach Plan"), 5.f, []()
		{
			const AMMOTrain* Train = First<AMMOTrain>([](AMMOTrain&) { return true; });
			if (!Train) { GNote = TEXT("kein Zug"); return false; }
			GNote = FString::Printf(TEXT("%d Halte, Runde %.0f s"), Train->GetNumStops(), Train->GetRoundSeconds());
			return Train->GetNumStops() >= 5 && Train->GetRoundSeconds() > 100.0;
		});
		Add(TEXT("einsteigen"), 110.f, []()
		{
			AMMOTrain* Train = First<AMMOTrain>([](AMMOTrain&) { return true; });
			if (Me()->GetMount() == Train) { GFrom = Train->GetStationName().ToString(); Shot(TEXT("train_in")); return true; }
			GNote = FString::Printf(TEXT("%s, haelt %d"), *Train->GetStationName().ToString(), Train->IsHalting());
			if (!Train->IsHalting() || Train->GetSecondsLeft() < 5.f) { GMark = 0; }
			for (const FMMORailStation& Station : Train->Railway->Stations)
			{
				if (!Station.DisplayName.EqualTo(Train->GetStationName())) { continue; }
				// Onto the platform of the next station, then to the carriage as soon as it is there.
				if (!GAt.Equals(Station.Location)) { GAt = Station.Location; Me()->DashTo(GAt * 0.989 + FVector(0.0, GAt.Size2D() < 5000.0 ? 330.0 : 0.0, 160.0)); GMark = 0; return false; }
			}
			FVector Seat; float Yaw = 0.f;
			Train->GetSeatTransform(3, Seat, Yaw);
			Look(Seat);
			if (!Train->IsHalting()) { return false; }
			if (GMark == 0) { GMark = 1; GClock = GTime; Shot(TEXT("train_station")); Me()->DashTo(Train->GetStepOffPoint(3) + FVector(0.0, 0.0, 20.0)); return false; }
			if (GMark == 1 && GTime - GClock > 1.5f) { GMark = 2; AActor* Thing = Me()->FindInteractable(); GNote += FString::Printf(TEXT(", davor: %s"), *GetNameSafe(Thing)); if (Thing) { Me()->Server_Interact(Thing); } }
			return false;
		});
		Add(TEXT("mitfahren"), 40.f, []()
		{
			AMMOTrain* Train = Cast<AMMOTrain>(Me()->GetMount());
			if (!Train) { GNote = TEXT("abgeworfen"); return false; }
			if (Train->IsHalting()) { GLast = Me()->GetActorLocation(); GWorst = 0.f; GClock = GTime; return false; }
			// The rider keeps the place on the seat, however fast it goes.
			const float Dt = GWorldPtr->GetDeltaSeconds();
			const FVector Now = Me()->GetActorLocation();
			if (GMark++ > 5) { GWorst = FMath::Max(GWorst, FMath::Abs(float(FVector::Dist(Now, GLast)) - Train->GetPace() * Dt)); }
			GLast = Now;
			GBefore = FMath::Max(GBefore, Train->GetPace());
			if (GMark == 200) { Shot(TEXT("train_ride")); }
			if (GTime - GClock < 12.f) { return false; }
			Shot(TEXT("train_ride2"));
			GNote = FString::Printf(TEXT("bis %.0f cm/s, groesste Abweichung je Bild %.1f cm"), GBefore, GWorst);
			return GBefore > 1000.f && GWorst < 25.f;
		});
		Add(TEXT("naechster Halt, aussteigen"), 90.f, []()
		{
			AMMOTrain* Train = First<AMMOTrain>([](AMMOTrain&) { return true; });
			if (GMark == 0 && Train->IsHalting()) { GMark = 1; GClock = GTime; Shot(TEXT("train_arrive")); }
			if (GMark == 1 && GTime - GClock > 1.f) { GMark = 2; GClock = GTime; Me()->Server_Interact(Train); }
			if (GMark < 2 || GTime - GClock < 1.5f) { return false; }
			Shot(TEXT("train_out"));
			GNote = FString::Printf(TEXT("von %s nach %s, Hoehe ueber Gleis %.0f"), *GFrom, *Train->GetStationName().ToString(), Me()->GetActorLocation().Z - Train->GetActorLocation().Z);
			return !Me()->GetMount() && GFrom != Train->GetStationName().ToString();
		});
	}

	static AMMOVendor* QuestBoard() { return First<AMMOVendor>([](AMMOVendor& V) { return V.bContractBoard; }); }

	static void AddGuild()
	{
		static FName Taken;
		Add(TEXT("ins Gildenhaus hinein"), 20.f, []()
		{
			AMMOPortal* Master = First<AMMOPortal>([](AMMOPortal& P) { return P.Kind == EMMOPortalKind::Guild; });
			if (!Master) { GNote = TEXT("kein Gildenmeister"); return false; }
			const FVector Out = Master->GetActorForwardVector();
			if (GMark == 0) { GMark = 1; Me()->DashTo(Master->GetActorLocation() + Out * 2200.0 + FVector(0.0, 0.0, 110.0)); return false; }
			Look(Master->GetActorLocation(), GMark == 1 ? -2.f : -10.f);
			if (GMark == 1 && GTime > 2.f) { GMark = 2; Shot(TEXT("guild_front")); return false; }
			if (GMark == 2 && GTime > 3.f) { GMark = 3; Walk(1.f); return false; }
			GNote = FString::Printf(TEXT("noch %.0f, vor mir %s"), Away(Master->GetActorLocation()), *GetNameSafe(Me()->FindInteractable()));
			if (GMark != 3 || Away(Master->GetActorLocation()) > 310.0) { return false; }
			Walk(0.f);
			Shot(TEXT("guild_master"));
			return Me()->FindInteractable() == Master;
		});
		Add(TEXT("Auftragsbrett"), 14.f, []()
		{
			AMMOVendor* Board = QuestBoard();
			UMMOContractSubsystem* Contracts = UMMOContractSubsystem::Get(Me());
			UMMOQuestComponent* Quests = Me()->GetQuests();
			if (!Board || !Contracts || !Quests) { GNote = TEXT("kein Brett"); return false; }
			if (GMark == 0) { GMark = 1; Me()->DashTo(Board->GetActorLocation() + Board->GetActorForwardVector() * 300.0 + FVector(0.0, 0.0, 110.0)); return false; }
			Look(Board->GetActorLocation());
			if (GMark == 1 && GTime > 2.f) { GMark = 2; Shot(TEXT("guild_board")); return false; }
			if (GMark == 2 && GTime > 3.f && Me()->FindInteractable() == Board)
			{
				GMark = 3;
				Hud()->ToggleContracts();
				const TArray<FMMOContract>& All = Contracts->GetAll();
				if (All.Num() < 10) { GNote = FString::Printf(TEXT("nur %d"), All.Num()); GMark = 9; return false; }
				Taken = All[0].Id;
				Quests->Server_AcceptQuest(All.Last().Id); // far too dangerous
				Quests->Server_AcceptQuest(Taken);
				return false;
			}
			if (GMark == 3 && GTime > 4.5f) { GMark = 4; Shot(TEXT("guild_contracts")); return false; }
			if (GMark != 4 || GTime < 5.5f) { return false; }
			const TArray<FMMOContract>& All = Contracts->GetAll();
			FString Ranks;
			bool bRising = true;
			for (int32 i = 0; i < All.Num(); ++i)
			{
				Ranks += UMMOContractSubsystem::RankName(UMMOContractSubsystem::RankOf(All[i].GetLevel()));
				bRising &= i == 0 || All[i].GetLevel() >= All[i - 1].GetLevel();
			}
			GNote = FString::Printf(TEXT("%d Auftraege, Raenge %s, angenommen %s %d, zu schwer %d"), All.Num(), *Ranks, *Taken.ToString(), Quests->HasQuest(Taken), Quests->HasQuest(All.Last().Id));
			Hud()->ToggleContracts();
			return bRising && Ranks.StartsWith(TEXT("F")) && !Ranks.EndsWith(TEXT("F")) && Quests->HasQuest(Taken) && !Quests->HasQuest(All.Last().Id);
		});
		Add(TEXT("nur Gegner aus dem Gebiet zaehlen"), 40.f, []()
		{
			UMMOQuestComponent* Quests = Me()->GetQuests();
			AMMOMobSpawner* Camp = UMMOContractSubsystem::Get(Me())->FindNearest(Taken, FVector::ZeroVector);
			if (!Camp) { GNote = TEXT("kein Lager"); return false; }
			if (GMark == 0) { GMark = 1; Me()->DashTo(Camp->GetActorLocation() * 0.93 + FVector(0.0, 0.0, 400.0)); return false; }
			Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth());
			AUnitBase* Mob = nullptr;
			for (const TWeakObjectPtr<AUnitBase>& One : Camp->GetMobs()) { if (One.IsValid() && One->Attributes && One->Attributes->GetHealth() > 0.f) { Mob = One.Get(); } }
			if (GMark == 1 && Mob && GTime > 3.f)
			{
				GMark = 2; GClock = GTime;
				Quests->AdvanceKillQuests(1, Me()); // somebody else
				GNote = FString::Printf(TEXT("Stufe %d von %d, fremde zaehlen %d"), Mob->GetCharacterLevel(), Camp->MobLevel, Quests->GetQuestProgress(Taken));
				if (Mob->GetCharacterLevel() != Camp->MobLevel || Quests->GetQuestProgress(Taken) != 0) { GMark = 9; return false; }
				Me()->GetProgression()->MarkEngaged(Mob);
				Mob->Attributes->SetAttributeHealth(0.f);
			}
			if (GMark != 2 || GTime - GClock < 1.5f) { return false; }
			GNote += FString::Printf(TEXT(", nach dem Kampf %d"), Quests->GetQuestProgress(Taken));
			if (Quests->GetQuestProgress(Taken) != 1) { GMark = 9; return false; }
			return true;
		});
		Add(TEXT("abgeben und wieder annehmbar"), 14.f, []()
		{
			AMMOVendor* Board = QuestBoard();
			UMMOQuestComponent* Quests = Me()->GetQuests();
			const FMMOQuestDef Def = Quests->GetQuestDef(Taken);
			if (GMark == 0)
			{
				GMark = 1;
				AActor* Victim = GWorldPtr->SpawnActor<AActor>();
				Victim->Tags.Add(Taken);
				Quests->AdvanceKillQuests(Def.Objective.Count, Victim);
				Victim->Destroy();
				Me()->DashTo(Board->GetActorLocation() + Board->GetActorForwardVector() * 300.0 + FVector(0.0, 0.0, 110.0));
				return false;
			}
			if (GMark == 1 && GTime > 2.f && Me()->GetCurrentVendor() == Board) { GMark = 2; Hud()->ToggleContracts(); return false; }
			if (GMark == 2 && GTime > 3.f) { GMark = 3; Shot(TEXT("guild_ready")); GWorst = Me()->GetWeaponComponent()->GetGold(); return false; }
			if (GMark == 3 && GTime > 4.f) { GMark = 4; Quests->Server_TurnInQuest(Taken, -1); return false; }
			if (GMark != 4 || GTime < 5.f) { return false; }
			const int32 Paid = Me()->GetWeaponComponent()->GetGold() - int32(GWorst);
			GNote = FString::Printf(TEXT("%d Gold von %d, noch dabei %d, wieder frei %d"), Paid, Def.RewardGold, Quests->HasQuest(Taken), Quests->IsQuestAvailable(Taken));
			Hud()->ToggleContracts();
			return Paid == Def.RewardGold && Def.RewardGold > 0 && !Quests->HasQuest(Taken) && Quests->IsQuestAvailable(Taken);
		});
	}

	/** Every outfit once, seen from the front in the inventory. */
	static void AddGear()
	{
		static const TPair<const TCHAR*, const TCHAR*> Sets[] = { { TEXT("steam"), TEXT("sword_steam,shield_steam") }, { TEXT("tech"), TEXT("sword_plasma") }, { TEXT("rune"), TEXT("staff_tech") }, { TEXT("dragon"), TEXT("blaster") } };
		for (const TPair<const TCHAR*, const TCHAR*>& Set : Sets)
		{
			Add(FString(TEXT("Ausruestung ")) + Set.Key, 12.f, [Set]()
			{
				UMMOInventoryComponent* Bag = Me()->GetInventory();
				if (GMark == 0)
				{
					GMark = 1;
					Me()->GetProgression()->RestoreState(30, 0);
					Me()->DashTo(FVector(900.0, -900.0, 110.0));
					TArray<FString> Items;
					FString(Set.Value).ParseIntoArray(Items, TEXT(","));
					for (const TCHAR* Part : { TEXT("helmet_"), TEXT("chest_"), TEXT("gloves_"), TEXT("belt_") }) { if (Bag->GetItemDef(FName(*(FString(Part) + Set.Key))).IsValid()) { Items.Add(FString(Part) + Set.Key); } }
					int32 Worn = 0;
					for (const FString& Id : Items) { const FMMOItemDef Item = Bag->GetItemDef(FName(*Id)); Worn += Item.IsValid() && Bag->EquipItem(Item) ? 1 : 0; }
					GNote = FString::Printf(TEXT("%d von %d angelegt"), Worn, Items.Num());
					GWorst = Items.Num() - Worn;
					return false;
				}
				if (GMark == 1 && GTime > 2.f) { GMark = 2; Shot(FString(TEXT("gear_")) + Set.Key); return false; }
				if (GMark == 2 && GTime > 3.f) { GMark = 3; Hud()->ToggleInventory(); return false; }
				if (GMark == 3 && GTime > 5.f) { GMark = 4; Shot(FString(TEXT("gear_front_")) + Set.Key); return false; }
				if (GMark < 4 || GTime < 5.6f) { return false; }
				Hud()->ToggleInventory();
				return GWorst == 0.f;
			});
		}
	}

	/** The view of the headset without one, see MMO.VR sim. */
	static void AddVR()
	{
		Add(TEXT("VR an"), 14.f, []()
		{
			if (GMark == 0) { GMark = 1; Me()->DashTo(FVector(900.0, -900.0, 110.0)); return false; }
			if (GMark == 1 && GTime > 1.5f) { GMark = 2; PC()->ConsoleCommand(TEXT("MMO.VR sim -20 -8")); return false; }
			if (GMark == 2 && GTime > 5.f) { GMark = 3; Shot(TEXT("vr_view")); return false; }
			GNote = FString::Printf(TEXT("Oberflaeche auf der Tafel %d"), Hud()->IsOffscreen());
			return GMark == 3 && GTime > 5.6f && Hud()->IsOffscreen();
		});
		Add(TEXT("Tafel mit dem Zeigestrahl bedienen"), 30.f, []()
		{
			if (GMark == 0) { GMark = 1; Hud()->ToggleInventory(); return false; }
			if (GTime < 1.5f) { return false; }
			// Sweeps the beam over the panel until it rests on something that can be clicked.
			if (GMark < 200)
			{
				if (Hud()->IsPointerOnUI() && GMark > 1) { GClock += 1.f; }
				if (GClock >= 12.f) { Shot(TEXT("vr_panel")); GNote = FString::Printf(TEXT("nach %d Schritten auf der Tafel"), GMark); return true; }
				++GMark;
				PC()->ConsoleCommand(FString::Printf(TEXT("MMO.VR sim %d %d"), -16 + (GMark / 20) * 4, -30 + (GMark % 20) * 3));
			}
			return false;
		});
		Add(TEXT("in VR zum Auftragsbrett"), 14.f, []()
		{
			AMMOVendor* Board = QuestBoard();
			if (GMark == 0) { GMark = 1; Hud()->ToggleInventory(); PC()->ConsoleCommand(TEXT("MMO.VR sim -4 -6")); Me()->DashTo(Board->GetActorLocation() + Board->GetActorForwardVector() * 300.0 + FVector(0.0, 0.0, 110.0)); return false; }
			if (GMark == 1 && GTime > 2.f) { GMark = 2; Hud()->ToggleContracts(); return false; }
			if (GMark == 2 && GTime > 4.f) { GMark = 3; Shot(TEXT("vr_board")); return false; }
			if (GMark < 3 || GTime < 4.6f) { return false; }
			const bool bOpen = Hud()->IsContractsOpen();
			Hud()->ToggleContracts();
			return bOpen;
		});
		Add(TEXT("VR aus"), 8.f, []()
		{
			if (GMark == 0) { GMark = 1; PC()->ConsoleCommand(TEXT("MMO.VR 0")); return false; }
			if (GTime < 2.f) { return false; }
			Shot(TEXT("vr_back"));
			return !Hud()->IsOffscreen();
		});
	}

	static void AddInn()
	{
		Add(TEXT("Gruppensuche am Brett"), 12.f, []()
		{
			AMMOPortal* Board = First<AMMOPortal>([](AMMOPortal& P) { return P.Kind == EMMOPortalKind::GroupBoard; });
			if (!Board) { GNote = TEXT("kein Brett"); return false; }
			if (GMark == 0) { GMark = 1; Me()->DashTo(Board->GetActorLocation() + Board->GetActorForwardVector() * 220.0 + FVector(0.0, 0.0, 110.0)); return false; }
			Look(Board->GetActorLocation());
			if (GMark == 1 && GTime > 2.f) { GMark = 2; Shot(TEXT("inn_board")); return false; }
			if (GMark == 2 && GTime > 3.f) { GMark = 3; GNote = GetNameSafe(Me()->FindInteractable()); if (Me()->FindInteractable() != Board) { return false; } Hud()->ToggleGroups(); Me()->GetGroupFinder()->Server_Offer(TEXT("Krypta")); return false; }
			if (GMark == 3 && GTime > 4.5f) { GMark = 4; Shot(TEXT("inn_groups")); return false; }
			if (GMark < 4 || GTime < 5.5f) { return false; }
			Hud()->ToggleGroups();
			GNote += FString::Printf(TEXT(", Angebot %s, Ziele %d"), *Me()->GetGroupFinder()->GetOffer().ToString(), UMMOGroupFinderComponent::GetGoals(GWorldPtr.Get()).Num());
			const bool bOk = Me()->GetGroupFinder()->GetOffer() == TEXT("Krypta");
			Me()->GetGroupFinder()->Server_Withdraw();
			return bOk;
		});
		Add(TEXT("beim Wirt einkaufen"), 12.f, []()
		{
			AMMOVendor* Host = First<AMMOVendor>([](AMMOVendor& V) { return V.GetClass()->GetName().Contains(TEXT("Wirt")); });
			if (!Host) { GNote = TEXT("kein Wirt"); return false; }
			const FVector Before = Host->GetActorLocation() + Host->GetActorForwardVector() * 260.0;
			if (GMark == 0) { GMark = 1; Me()->DashTo(Before); return false; }
			Look(Host->GetActorLocation());
			GNote = FString::Printf(TEXT("Haendler %s, Abstand %.0f"), *GetNameSafe(Me()->GetCurrentVendor()), Away(Host->GetActorLocation()));
			if (GMark == 1 && GTime > 2.f && Me()->GetCurrentVendor() == Host)
			{
				GMark = 2; GClock = GTime; Shot(TEXT("inn_host"));
				Me()->GetWeaponComponent()->AddGold(500);
				Hud()->ToggleStore();
				for (const TCHAR* Item : { TEXT("food_roast"), TEXT("drink_tea"), TEXT("elixir_might") }) { Me()->GetInventory()->Server_BuyItem(FName(Item)); }
			}
			if (GMark == 2 && GTime - GClock > 1.5f) { GMark = 3; Shot(TEXT("inn_store")); return false; }
			if (GMark < 3 || GTime - GClock < 2.5f) { return false; }
			Hud()->ToggleStore();
			const UMMOSupplyComponent* Has = Me()->GetSupplies();
			GNote = FString::Printf(TEXT("Braten %d, Tee %d, Elixier %d"), Has->GetCount(TEXT("food_roast")), Has->GetCount(TEXT("drink_tea")), Has->GetCount(TEXT("elixir_might")));
			return Has->GetCount(TEXT("food_roast")) > 0 && Has->GetCount(TEXT("drink_tea")) > 0 && Has->GetCount(TEXT("elixir_might")) > 0;
		});
		for (int32 Meal = 0; Meal < 2; ++Meal)
		{
			Add(Meal ? TEXT("trinken") : TEXT("essen"), 45.f, [Meal]()
			{
				UMMOSupplyComponent* Has = Me()->GetSupplies();
				if (GMark == 0)
				{
					GMark = 1; Cast<AMMOPlayerController>(PC())->SetAbilityBar(2);
					if (!Meal) { Me()->DashTo(FVector(900.0, -900.0, 110.0)); } // where the camera has room
					Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth() * 0.2f); Me()->Attributes->SetAttributeMana(1.f);
					PC()->SetControlRotation(FRotator(-14.f, Meal ? 200.f : 130.f, 0.f));
					return false;
				}
				if (GMark == 1 && GTime < 5.f) { return false; } // the lost health counts as a fight
				if (GMark == 1)
				{
					GMark = 2;
					Me()->ActivateAbilitySlot(UMMOSupplyComponent::FirstSlot + UMMOSupplyComponent::NumPotions + Meal); // an empty kind keeps its place
					return false;
				}
				if (GMark == 2 && GTime > 6.f && !Has->IsEating()) { GNote = TEXT("isst nicht"); GMark = 9; }
				if (GMark == 2 && GTime > 8.f) { GMark = 3; Shot(Meal ? TEXT("inn_drink") : TEXT("inn_eat")); }
				if (GMark != 3 || Has->IsEating()) { return false; }
				const UAttributeSetBase* A = Me()->Attributes;
				GNote = FString::Printf(TEXT("%.0f s, Leben %.0f/%.0f, Mana %.0f/%.0f"), GTime, A->GetHealth(), A->GetMaxHealth(), A->GetMana(), A->GetMaxMana());
				Shot(Meal ? TEXT("inn_drunk") : TEXT("inn_eaten"));
				return Meal ? A->GetMana() > A->GetMaxMana() * 0.3f : A->GetHealth() > A->GetMaxHealth() * 0.4f;
			});
		}
	}

	static void AddDungeon(const FString& Kind)
	{
		Add(Kind + TEXT(": durch das Portal"), 15.f, [Kind]()
		{
			AMMOPortal* Portal = First<AMMOPortal>([&](AMMOPortal& P) { return P.Kind == EMMOPortalKind::Dungeon && P.Target == FName(*Kind); });
			if (!Portal) { GNote = TEXT("kein Portal"); return false; }
			if (GMark == 0) { GMark = 1; Me()->DashTo(Portal->GetActorLocation() + Portal->GetActorForwardVector() * 300.0 + FVector(0.0, 0.0, 130.0)); return false; }
			if (GMark == 1) { Look(Portal->GetActorLocation(), -4.f); }
			if (GMark == 1 && GTime > 3.f) { GMark = 2; Shot(Kind + TEXT("_portal")); }
			if (GMark == 2 && GTime > 4.f) { GMark = 3; GNote = GetNameSafe(Me()->FindInteractable()); Me()->Server_Interact(Me()->FindInteractable()); }
			if (GMark < 3 || GTime < 7.f) { return false; }
			Shot(Kind + TEXT("_entry"));
			const AMMODungeonInstance* In = Cast<AMMODungeonInstance>(Me()->GetInstance());
			GNote += FString::Printf(TEXT(", in %s, Gruppen %d, Hoehe %.0f"), *GetNameSafe(In), In ? In->GetGroupsLeft() : -1, Me()->GetActorLocation().Z);
			return In && In->GetGroupsLeft() > 0 && Me()->GetActorLocation().Z > 0.0;
		});
		Add(Kind + TEXT(": bis zum Boss"), 100.f, [Kind]()
		{
			AMMODungeonInstance* In = Cast<AMMODungeonInstance>(Me()->GetInstance());
			if (!In) { GNote = TEXT("draussen"); return false; }
			if (In->IsWon()) { Shot(Kind + TEXT("_won")); GNote += TEXT(", gewonnen"); return true; }
			Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth());
			const int32 Group = GMark / 3;
			if (!In->Groups.IsValidIndex(Group)) { GNote = TEXT("alle Gruppen besucht, nicht gewonnen"); return false; }
			const FVector At = In->GetActorTransform().TransformPosition(In->Groups[Group].Location);
			if (GMark % 3 == 0) { ++GMark; GClock = GTime; Me()->DashTo(At + (In->GetActorLocation() - At).GetSafeNormal2D() * 150.0 + FVector(0.0, 0.0, 110.0)); return false; }
			Look(At, -8.f);
			if (GMark % 3 == 1 && GTime - GClock > 1.6f) { ++GMark; Shot(Kind + FString::Printf(TEXT("_g%d"), Group)); }
			if (GMark % 3 != 2 || GTime - GClock < 2.2f) { return false; }
			int32 Fell = 0;
			for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It)
			{
				if (*It != Me() && It->TeamId == 2 && It->Attributes && It->Attributes->GetHealth() > 0.f && FVector::Dist2D(It->GetActorLocation(), At) < 1500.0) { It->Attributes->SetAttributeHealth(0.f); ++Fell; }
			}
			GNote += FString::Printf(TEXT(" %d"), Fell);
			++GMark;
			return false;
		});
		Add(Kind + TEXT(": wieder hinaus"), 10.f, [Kind]()
		{
			if (!Me()->GetInstance()) { GNote = Me()->GetActorLocation().ToCompactString(); return Away(FVector::ZeroVector) < 40000.0; }
			AMMOPortal* Exit = First<AMMOPortal>([](AMMOPortal& P) { return P.Kind == EMMOPortalKind::Exit && FVector::Dist2D(P.GetActorLocation(), Me()->GetInstance()->GetActorLocation()) < 1000.0; });
			if (!Exit) { GNote = TEXT("kein Ausgang"); return false; }
			if (GMark == 0) { GMark = 1; Me()->DashTo(Exit->GetActorLocation() + Exit->GetActorForwardVector() * 250.0 + FVector(0.0, 0.0, 110.0)); return false; }
			Look(Exit->GetActorLocation());
			if (GMark == 1 && GTime > 1.5f) { GMark = 2; Shot(Kind + TEXT("_exit")); }
			if (GMark == 2 && GTime > 2.f) { GMark = 3; Me()->Server_Interact(Me()->FindInteractable()); }
			return false;
		});
	}

	/** Whoever dies out there wakes up in the hospital, and can walk out of it. */
	static void AddHospital()
	{
		static TArray<FVector> Woke;
		for (int32 Round = 0; Round < 3; ++Round)
		{
			Add(FString::Printf(TEXT("Tod %d: im Krankenhaus wieder da"), Round + 1), 45.f, [Round]()
			{
				if (Round == 0 && GMark == 0) { Woke.Reset(); }
				if (GMark == 0) { GMark = 1; Me()->TeleportServer(FVector(1200.0, 1200.0, 160.0)); return false; }
				if (GMark == 1 && GTime > 1.5f) { GMark = 2; UMMOGameplayAbility::ApplyEffectDamage(Me(), -100000.f, Me()); return false; }
				if (GMark == 2 && Me()->IsMMODead()) { GMark = 3; GClock = GTime; }
				if (GMark == 3 && GTime - GClock > 1.5f) { GMark = 4; if (Round == 0) { Shot(TEXT("hospital_dead")); } }
				if (GMark < 4 || Me()->IsMMODead()) { return false; }
				if (GMark == 4) { GMark = 5; GClock = GTime; }
				if (GTime - GClock < 2.f) { return false; }
				const AMMORespawnPoint* Bed = First<AMMORespawnPoint>([](AMMORespawnPoint& P) { return FVector::Dist2D(P.GetActorLocation(), Me()->GetActorLocation()) < 60.0; });
				Shot(FString::Printf(TEXT("hospital_%d"), Round));
				Woke.AddUnique(Bed ? Bed->GetActorLocation() : FVector::ZeroVector);
				GNote = FString::Printf(TEXT("bei %s, %.0f ueber dem Boden, Leben %.0f"), *GetNameSafe(Bed), Bed ? Me()->GetActorLocation().Z - Bed->GetActorLocation().Z : -1.0, Me()->Attributes->GetHealth());
				return Bed && FMath::Abs(Me()->GetActorLocation().Z - Bed->GetActorLocation().Z - Me()->GetSimpleCollisionHalfHeight()) < 25.0 && Me()->Attributes->GetHealth() > 1.f;
			});
		}
		Add(TEXT("aus dem Krankenhaus hinaus"), 30.f, []()
		{
			const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GWorldPtr.Get());
			UNavigationPath* Path = Nav ? UNavigationSystemV1::FindPathToLocationSynchronously(GWorldPtr.Get(), Me()->GetActorLocation(), FVector(1200.0, 300.0, 0.0)) : nullptr;
			GNote = FString::Printf(TEXT("Weg %.0f cm, vollstaendig %d"), Path ? Path->GetPathLength() : -1.0, Path && Path->IsValid() && !Path->IsPartial());
			return Path && Path->IsValid() && !Path->IsPartial();
		});
	}

	static void AddArena()
	{
		Add(TEXT("Arena: anmelden"), 12.f, []()
		{
			AMMOPortal* Portal = First<AMMOPortal>([](AMMOPortal& P) { return P.Kind == EMMOPortalKind::Arena; });
			if (!Portal) { GNote = TEXT("kein Portal"); return false; }
			if (GMark == 0) { GMark = 1; Me()->DashTo(Portal->GetActorLocation() + Portal->GetActorForwardVector() * 300.0 + FVector(0.0, 0.0, 110.0)); return false; }
			Look(Portal->GetActorLocation(), -4.f);
			if (GMark == 1 && GTime > 2.f) { GMark = 2; Shot(TEXT("arena_portal")); Me()->GetArena()->Server_Join(2); }
			if (GMark < 2 || GTime < 3.5f) { return false; }
			GNote = FString::Printf(TEXT("Schlange %d"), Me()->GetArena()->GetQueuedSize());
			return Me()->GetArena()->GetQueuedSize() == 2;
		});
		Add(TEXT("Arena: mit dem X wieder abmelden"), 6.f, []()
		{
			AMMOHUD* Hud = Cast<AMMOHUD>(PC()->GetHUD());
			if (GMark == 0) { if (GTime < 0.5f) { return false; } GMark = 1; Shot(TEXT("arena_queue")); GNote = Hud->GetBoxNames().Contains(FName(TEXT("arena_leave"))) ? TEXT("X ist da") : TEXT("kein X"); Hud->NotifyHitBoxClick(TEXT("arena_leave")); }
			return GTime > 1.5f && GNote == TEXT("X ist da") && Me()->GetArena()->GetQueuedSize() == 0;
		});
		Add(TEXT("Arena: Uebungskampf"), 40.f, []()
		{
			if (GMark == 0) { GMark = 1; Me()->GetArena()->Server_Join(0); return false; }
			const AMMOArenaInstance* In = Cast<AMMOArenaInstance>(Me()->GetInstance());
			if (!In) { return false; }
			if (GMark == 1 && GTime > 3.f) { GMark = 2; Shot(TEXT("arena_wait")); }
			if (GMark == 2 && In->GetPhase() == EMMOArenaPhase::Fight) { GMark = 3; GClock = GTime; Shot(TEXT("arena_fight")); }
			if (GMark < 3 || GTime - GClock < 2.f) { return false; }
			int32 Fell = 0;
			for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It)
			{
				if (*It != Me() && It->Attributes && It->Attributes->GetHealth() > 0.f && FVector::Dist2D(It->GetActorLocation(), In->GetActorLocation()) < 3000.0) { It->Attributes->SetAttributeHealth(0.f); ++Fell; }
			}
			if (Fell) { GNote = FString::Printf(TEXT("%d Gegner"), Fell); }
			if (In->GetPhase() != EMMOArenaPhase::Over) { return false; }
			Shot(TEXT("arena_over"));
			GNote += FString::Printf(TEXT(", Sieger %d"), In->GetWinner());
			return In->GetWinner() == 0;
		});
		Add(TEXT("Arena: zurueck in die Stadt"), 25.f, []() { GNote = Me()->GetActorLocation().ToCompactString(); return !Me()->GetInstance() && Away(FVector::ZeroVector) < 8000.0; });
	}

	static void AddCamps()
	{
		Add(TEXT("Lager klein, einzelne Gegner"), 5.f, []()
		{
			int32 Single = 0, Camps = 0, Most = 0;
			for (TActorIterator<AMMOMobSpawner> It(GWorldPtr.Get()); It; ++It) { (It->MaxAlive == 1 ? Single : Camps)++; Most = FMath::Max(Most, It->MaxAlive); }
			GNote = FString::Printf(TEXT("%d einzelne, %d Lager, hoechstens %d"), Single, Camps, Most);
			return Single > 50 && Most <= 3;
		});
		Add(TEXT("einen aus dem Lager ziehen"), 40.f, []()
		{
			static TWeakObjectPtr<AMMOMobSpawner> Camp;
			static TArray<TWeakObjectPtr<AUnitBase>> Mobs;
			if (GMark == 0)
			{
				double Best = 1e12;
				for (TActorIterator<AMMOMobSpawner> It(GWorldPtr.Get()); It; ++It) { const double D = It->GetActorLocation().SizeSquared2D(); if (It->MaxAlive == 3 && D < Best) { Best = D; Camp = *It; } }
				GMark = 1; Me()->DashTo(Camp->GetActorLocation() * (1.0 - 2300.0 / Camp->GetActorLocation().Size2D()) + FVector(0.0, 0.0, 250.0));
				return false;
			}
			Look(Camp->GetActorLocation());
			if (GTime < 9.f) { return false; }
			if (GMark == 1)
			{
				Mobs.Reset();
				for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It) { if (It->TeamId == 2 && It->Attributes->GetHealth() > 0.f && FVector::Dist2D(It->GetActorLocation(), Camp->GetActorLocation()) < 1500.0) { Mobs.Add(*It); } }
				Mobs.Sort([](const TWeakObjectPtr<AUnitBase>& A, const TWeakObjectPtr<AUnitBase>& B) { return Away(A->GetActorLocation()) < Away(B->GetActorLocation()); });
				GNote = FString::Printf(TEXT("%d im Lager"), Mobs.Num());
				if (Mobs.Num() < 2) { return false; }
				GMark = 2; GClock = GTime; Shot(TEXT("camp"));
				for (const TWeakObjectPtr<AUnitBase>& Mob : Mobs) { GNote += FString::Printf(TEXT(" %.0f"), FVector::Dist2D(Mob->GetActorLocation(), Mobs[0]->GetActorLocation())); }
				Me()->Server_SetTarget(Mobs[0].Get());
				Me()->DashTo(Mobs[0]->GetActorLocation() + (Me()->GetActorLocation() - Mobs[0]->GetActorLocation()).GetSafeNormal2D() * 700.0 + FVector(0.0, 0.0, 60.0));
				return false;
			}
			if (GTime - GClock < 6.f) { return false; }
			int32 After = 0;
			for (const TWeakObjectPtr<AUnitBase>& Mob : Mobs) { After += Mob.IsValid() && Mob->UnitToChase == Me() ? 1 : 0; }
			Shot(TEXT("camp_pull"));
			GNote += FString::Printf(TEXT(", %d hinter mir her"), After);
			for (const TWeakObjectPtr<AUnitBase>& Mob : Mobs) { if (Mob.IsValid()) { GNote += FString::Printf(TEXT(" (%.0f)"), Away(Mob->GetActorLocation())); } }
			return After == 1;
		});
	}

	static void Build(const TArray<FString>& Args)
	{
		auto Wants = [&](const TCHAR* Part) { return Args.Contains(Part); };
		// RTSUnitTemplate registers the player in Mass some seconds after the start. Whoever moves before is put back.
		Add(TEXT("bereit"), 30.f, []()
		{
			UMassActorBindingComponent* Binding = Me()->MassActorBindingComponent;
			if (!Binding || !Binding->GetEntityHandle().IsSet()) { GClock = GTime; }
			return GTime > 5.f && GTime - GClock > 1.f;
		});
		if (Wants(TEXT("solid"))) { AddSolid(TEXT("Tree"), 60.f); AddSolid(TEXT("Pine"), 60.f); AddSolid(TEXT("Rock_A"), 140.f); AddSolid(TEXT("Rock_B"), 250.f); }
		if (Wants(TEXT("onto"))) { AddOnto(TEXT("Barrel")); AddOnto(TEXT("Crate")); }
		if (Wants(TEXT("mount"))) { AddMount(); }
		if (Wants(TEXT("ride"))) { AddRide(); }
		if (Wants(TEXT("map"))) { AddMap(); }
		if (Wants(TEXT("camps"))) { AddCamps(); }
		if (Wants(TEXT("inn"))) { AddInn(); }
		if (Wants(TEXT("guild"))) { AddGuild(); }
		if (Wants(TEXT("gear"))) { AddGear(); }
		if (Wants(TEXT("vr"))) { AddVR(); }
		if (Wants(TEXT("arena"))) { AddArena(); }
		if (Wants(TEXT("hospital"))) { AddHospital(); }
		for (const TCHAR* Kind : { TEXT("Dampfwerk"), TEXT("Krypta"), TEXT("Kristalllabor") }) { if (Wants(Kind)) { AddDungeon(Kind); } }
		if (Wants(TEXT("train"))) { AddTrain(); }
	}

	static bool Tick(float)
	{
		if (!GWorldPtr.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
		if (!Me()) { return true; }
		GTime += GWorldPtr->GetDeltaSeconds();
		const FStep& Step = GSteps[GStep];
		const bool bOk = Step.Run();
		if (!bOk && GTime < Step.Limit) { return true; }
		Walk(0.f);
		MMOTestRun::Check(bOk, Step.Name, GNote);
		GTime = GClock = GBefore = 0.f; GMark = 0; GNote.Reset(); GAt = FVector::ZeroVector;
		if (++GStep < GSteps.Num()) { return true; }
		MMOTestRun::End();
		return false;
	}

	static FAutoConsoleCommandWithWorldAndArgs GWorldTest(TEXT("MMO.Test.World"), TEXT("Visits the places of the big zone. Arguments: solid, onto, mount, ride, map, camps, inn, guild, gear, vr, arena, hospital, Dampfwerk, Krypta, Kristalllabor, train, shots"),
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
