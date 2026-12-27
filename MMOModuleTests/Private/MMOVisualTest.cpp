// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Visuals looks at what a player gets to see: every ability with every weapon has its own montage and effects,
// equipment puts meshes on the body and into the inventory window, walls stop the pawn, and walking and riding are even.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Abilities/MMOGameplayAbility.h"
#include "Animation/AnimMontage.h"
#include "Animation/MMOAnimInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Classes/MMOClassComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Progression/MMOProgressionComponent.h"
#include "UI/MMOHUD.h"
#include "UI/MMOPreviewStage.h"
#include "Store/MMOVendor.h"
#include "Visual/MMOEffects.h"
#include "Visual/MMOSoundSet.h"
#include "World/MMOMount.h"

namespace MMOVisualTest
{
	struct FStep { FString Name; TFunction<bool()> Run; float Limit; };
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TArray<FStep> GSteps;
	static int32 GStep = 0, GMark = 0;
	static float GTime = 0.f, GDelta = 0.f, GClock = 0.f;
	static FString GNote;
	static bool GShots = false;
	static FVector GPoint, GNormal, GFrom;
	static int32 GStartedBefore[5];
	static TArray<double> GSpeeds; static TArray<double> GFrames; static TArray<FVector> GPlaces; static double GLastWorld = 0.0;
	static FVector GLast;

	static APlayerController* PC() { return GWorldPtr.IsValid() ? GWorldPtr->GetFirstPlayerController() : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static AMMOHUD* Hud() { return Cast<AMMOHUD>(PC()->GetHUD()); }
	static UMMOInventoryComponent* Bag() { return Me()->GetInventory(); }
	static UMMOEffectSubsystem* Effects() { return GWorldPtr->GetSubsystem<UMMOEffectSubsystem>(); }
	static void Walk(float Forward) { IConsoleManager::Get().FindConsoleVariable(TEXT("MMO.Test.CtrlForward"))->Set(Forward, ECVF_SetByConsole); }
	static void Look(const FVector& At, float Pitch = -14.f) { PC()->SetControlRotation(FRotator(Pitch, (At - Me()->GetActorLocation()).Rotation().Yaw, 0.f)); }
	static bool Every(float Seconds) { return FMath::Fmod(GTime, Seconds) < GDelta; }
	static void Shot(const FString& Name)
	{
		if (GShots) { UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), *Name); PC()->ConsoleCommand(TEXT("Shot showui")); }
	}
	static void Add(const FString& Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }

	/** Walls stop the pawn, so a straight way needs a step aside now and then. Degrees to add to the direction. */
	static float Avoid(float Now)
	{
		static FVector Last = FVector::ZeroVector;
		static float Checked = 0.f, Until = 0.f, Side = 1.f;
		if (Now < Checked) { Checked = Until = 0.f; }
		if (Now - Checked > 0.4f)
		{
			if (Now - Checked < 0.6f && Until < Now && FVector::Dist2D(Last, Me()->GetActorLocation()) < 40.0) { Side = -Side; Until = Now + 1.2f; }
			Checked = Now; Last = Me()->GetActorLocation();
		}
		return Now < Until ? Side * 80.f : 0.f;
	}

	static bool GoTo(const FVector& Goal, float Near)
	{
		if (FVector::Dist2D(Goal, Me()->GetActorLocation()) <= Near) { Walk(0.f); return true; }
		PC()->SetControlRotation(FRotator(-14.f, (Goal - Me()->GetActorLocation()).Rotation().Yaw + Avoid(GTime), 0.f));
		Walk(1.f);
		return false;
	}

	static float Health(const AUnitBase* U) { return U && U->Attributes ? U->Attributes->GetHealth() : 0.f; }
	static AUnitBase* Foe()
	{
		AUnitBase* Best = Cast<AUnitBase>(Me()->GetCurrentTarget());
		if (UMMOGameplayAbility::IsHostile(Me(), Best) && Health(Best) > 0.f) { return Best; }
		Best = nullptr;
		for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It)
		{
			if (UMMOGameplayAbility::IsHostile(Me(), *It) && Health(*It) > 0.f && (!Best || Me()->GetDistanceTo(*It) < Me()->GetDistanceTo(Best))) { Best = *It; }
		}
		if (Best && Every(0.4f)) { Me()->Server_SetTarget(Best); }
		return nullptr;
	}

	/** Meshes hanging on the body. */
	static int32 NumPieces()
	{
		int32 Num = 0;
		for (const USceneComponent* Child : Me()->GetMesh()->GetAttachChildren())
		{
			const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Child);
			Num += Mesh && Mesh->GetStaticMesh() && Mesh->GetStaticMesh()->GetPathName().Contains(TEXT("/Items/Gear/")) ? 1 : 0;
		}
		return Num;
	}

	static void AddWear(const TArray<FName>& Ids, int32 Pieces, const TCHAR* Name)
	{
		Add(FString::Printf(TEXT("anlegen: %s"), Name), 14.f, [Ids, Pieces]()
		{
			bool bAll = true;
			for (const FName Id : Ids)
			{
				const EMMOEquipSlot Slot = Bag()->GetItemDef(Id).Slot;
				if (Bag()->GetEquippedId(Slot) == Id) { continue; }
				bAll = false;
				if (Every(0.5f))
				{
					const int32 Index = Bag()->GetBagItemIds().IndexOfByKey(Id);
					if (Index != INDEX_NONE) { Bag()->Server_EquipFromBag(Index); } else if (Me()->HasAuthority()) { Bag()->AddToBagById(Id); }
					break;
				}
			}
			GNote = FString::Printf(TEXT("%d Teile am Koerper"), NumPieces());
			return bAll && NumPieces() >= Pieces;
		});
	}

	static void AddWindowShot(const FString& Name)
	{
		if (!GShots) { return; }
		Add(TEXT(""), 3.f, [Name]()
		{
			if (GMark == 0) { GMark = 1; if (!Hud()->IsInventoryOpen()) { Hud()->ToggleInventory(); } PC()->SetControlRotation(FRotator(-6.f, Me()->GetActorRotation().Yaw + 150.f, 0.f)); }
			if (GMark == 1 && GTime > 1.1f) { GMark = 2; Shot(Name); }
			if (GTime > 1.6f && Hud()->IsInventoryOpen()) { Hud()->ToggleInventory(); }
			return GTime > 1.7f;
		});
	}

	static void AddAbility(int32 Slot, const TCHAR* Style, bool bTarget)
	{
		static const TCHAR* Names[] = { TEXT("Projectile"), TEXT("Melee"), TEXT("Aoe"), TEXT("Heal"), TEXT("Heavy") };
		const FString Expected = FString::Printf(TEXT("AM_MMO_%s_%s"), Names[Slot], Style);
		Add(FString::Printf(TEXT("%s mit %s"), Names[Slot], Style), 25.f, [Slot, Expected, bTarget]()
		{
			AUnitBase* Target = Foe();
			if (GMark == 0)
			{
				if (bTarget && !Target) { return false; }
				if (bTarget && !GoTo(Target->GetActorLocation(), Slot == 1 ? 170.f : Slot == 2 ? 500.f : 1150.f)) { return false; }
				Walk(0.f);
				if (Target) { Look(Target->GetActorLocation()); }
				if (Me()->GetAbilityCooldownRemaining(Slot) > 0.f || Me()->GetGCDRemaining() > 0.f || Me()->GetVelocity().Size() > 5.f || Me()->IsCasting()) { return false; }
				Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana()); // all abilities one after the other are more than anybody can pay
				for (int32 i = 0; i < 5; ++i) { GStartedBefore[i] = Effects()->GetNumStarted(EMMOEffectPhase(i)); }
				Me()->ActivateAbilitySlot(Slot);
				GMark = 1; GClock = GTime;
				return false;
			}
			const UAnimMontage* Montage = Me()->GetMesh()->GetAnimInstance() ? Me()->GetMesh()->GetAnimInstance()->GetCurrentActiveMontage() : nullptr;
			if (GMark == 1 && Me()->IsCasting() && Me()->GetCastProgress() > 0.6f) { GMark = 2; Shot(Expected + TEXT("_cast")); }
			if (GMark < 3 && Montage && Montage->GetName() == Expected) { GMark = 3; GClock = GTime; }
			if (GMark == 3 && GTime - GClock > (Slot == 2 ? 0.5f : 0.3f)) { GMark = 4; Shot(Expected); }
			FString Counts;
			bool bSeen = true;
			for (int32 i = 0; i < 5; ++i)
			{
				const int32 Num = Effects()->GetNumStarted(EMMOEffectPhase(i)) - GStartedBefore[i];
				Counts += FString::Printf(TEXT(" %d"), Num);
				const bool bCast = Slot == 3 || Slot == 4, bFlies = Slot == 0 || Slot == 4;
				if ((i == 0 && bCast) || (i == 2 && bFlies) || (i == 3 && Slot != 2) || (i == 4 && Slot != 1)) { bSeen &= Num > 0; }
			}
			GNote = FString::Printf(TEXT("Montage %s, Effekte%s"), GMark >= 3 ? *Expected : *GetNameSafe(Montage), *Counts);
			if (GMark < 3 && GTime - GClock > 4.f) { GMark = 0; } // interrupted, e.g. the target died
			return GMark == 4 && bSeen && GTime - GClock > 0.6f;
		});
	}

	/** Speed from frame to frame of what is on screen. */
	/** What only the server may do. */
	static void OnServer(const FString& Command)
	{
		if (GWorldPtr->GetNetMode() == NM_Client) { PC()->ServerExec(Command); } else { PC()->ConsoleCommand(Command); }
	}

	static FAutoConsoleCommandWithWorldAndArgs GPut(TEXT("MMO.Test.Put"), TEXT("Server: puts every player at X= Y= Z=."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			FVector To;
			if (!World || World->GetNetMode() == NM_Client || !To.InitFromString(FString::Join(Args, TEXT(" ")))) { return; }
			for (TActorIterator<AMMOPlayerCharacter> P(World); P; ++P) { P->TeleportServer(To); }
		}));

	static FAutoConsoleCommandWithWorld GNoClasses(TEXT("MMO.Test.NoClasses"), TEXT("Server: characters without classes, with the abilities of their weapon."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			if (!World || World->GetNetMode() == NM_Client) { return; }
			for (TActorIterator<AMMOPlayerCharacter> P(World); P; ++P) { if (P->GetClasses()) { P->GetClasses()->ClassSet = nullptr; } }
		}));

	static FVector GFirst = FVector::ZeroVector; // where the player came into the world

	static float GFree = 0.f;

	static void AddEven(const TCHAR* Name, double Allowed)
	{
		Add(Name, 9.f, [Allowed]()
		{
			if (Me()->IsClimbing()) { GTime = 0.f; return false; } // getting into the saddle takes its time
			if (GMark == 0)
			{
				// Away from walls: the longest free way.
				float Best = -1.f, Yaw = 0.f;
				for (int32 i = 0; i < 24; ++i)
				{
					FHitResult Hit;
					const FVector At = Me()->GetActorLocation(), Dir = FRotator(0.f, i * 15.f, 0.f).Vector();
					FCollisionQueryParams Params(NAME_None, false, Me());
					if (Me()->GetMount()) { Params.AddIgnoredActor(Me()->GetMount()); }
					const float Free = GWorldPtr->SweepSingleByObjectType(Hit, At, At + Dir * 6000.0, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(70.f), Params) ? Hit.Distance : 6000.f;
					// Kerbs and platforms count too: going up one is no even movement.
					const FVector Low = At - FVector(0.0, 0.0, Me()->GetMount() ? At.Z - Me()->GetMount()->GetActorLocation().Z - 14.0 : Me()->GetSimpleCollisionHalfHeight() - 14.0);
					const float FreeLow = GWorldPtr->SweepSingleByObjectType(Hit, Low, Low + Dir * 6000.0, Dir.ToOrientationQuat(), FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeBox(FVector(10.0, 75.0, 6.0)), Params) ? Hit.Distance : 6000.f;
					if (FMath::Min(Free, FreeLow) > Best) { Best = FMath::Min(Free, FreeLow); Yaw = i * 15.f; }
				}
				PC()->SetControlRotation(FRotator(-10.f, Yaw, 0.f));
				Walk(1.f); GMark = 1; GSpeeds.Reset(); GFrames.Reset(); GPlaces.Reset(); GFree = Best;
			}
			// In the saddle the rider sways with the horse, on purpose. There the way of the horse counts.
			const FVector Now = Me()->GetMount() ? Me()->GetMount()->GetActorLocation() : Me()->GetMesh()->GetComponentLocation();
			if (GTime > 1.2f && GDelta > 0.f && GWorldPtr->GetTimeSeconds() != GLastWorld) { GSpeeds.Add(FVector::Dist(Now, GLast) / GDelta); GFrames.Add(GDelta); GPlaces.Add(Now); }
			GLast = Now; GLastWorld = GWorldPtr->GetTimeSeconds(); // the editor now and then leaves the world out for a frame: that is no standing still
			if (GTime < 3.2f) { return false; }
			Walk(0.f);
			double Mean = 0.0, Square = 0.0;
			for (double V : GSpeeds) { Mean += V / GSpeeds.Num(); }
			for (double V : GSpeeds) { Square += FMath::Square(V - Mean) / GSpeeds.Num(); }
			const double Uneven = Mean > 1.0 ? FMath::Sqrt(Square) / Mean : 1.0;
			// One long frame of the computer is not the same as uneven movement: say how many frames are off, and how long the worst one was.
			int32 Off = 0, Worst = 0;
			for (int32 i = 0; i < GSpeeds.Num(); ++i)
			{
				Off += FMath::Abs(GSpeeds[i] - Mean) > Mean * 0.1;
				if (FMath::Abs(GSpeeds[i] - Mean) > FMath::Abs(GSpeeds[Worst] - Mean)) { Worst = i; }
			}
			GNote = FString::Printf(TEXT("%.0f cm/s, schwankt um %.1f %%, %d Bilder in 2 s, %.0f m freie Bahn, %d daneben, schlimmstes Nr. %d mit %.0f cm/s in %.1f ms (davor %.1f ms)"), Mean, Uneven * 100.0, GSpeeds.Num(), GFree / 100.f,
				Off, Worst, GSpeeds.Num() ? GSpeeds[Worst] : 0.0, GSpeeds.Num() ? GFrames[Worst] * 1000.0 : 0.0, Worst > 0 ? GFrames[Worst - 1] * 1000.0 : 0.0);
			if (GPlaces.IsValidIndex(Worst - 1)) { GNote += FString::Printf(TEXT(", bei %s, Schritt %s"), *GPlaces[Worst].ToCompactString(), *(GPlaces[Worst] - GPlaces[Worst - 1]).ToCompactString()); }
			if (Uneven >= Allowed) { GTime = 1e6f; } // measured is measured: going on would only add the standing still
			return Uneven < Allowed;
		});
	}

	static int32 GInside = 0;
	static double GWay = 0.0;
	static FString GInsideOf;

	/** Counts the frames in which the body sticks in something solid. */
	static void CheckInside()
	{
		TArray<FOverlapResult> Hits;
		FCollisionQueryParams Params(NAME_None, false, Me());
		GWorldPtr->OverlapMultiByObjectType(Hits, Me()->GetActorLocation() + FVector(0.0, 0.0, 10.0), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeCapsule(25.f, 40.f), Params);
		for (const FOverlapResult& Hit : Hits)
		{
			if (Hit.GetComponent() && Hit.GetComponent()->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block) 
			{
				++GInside;
				const UStaticMeshComponent* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent());
				GInsideOf = FString::Printf(TEXT("%s (%s Nr. %d) bei %s"), *GetNameSafe(Hit.GetActor()), Mesh ? *GetNameSafe(Mesh->GetStaticMesh()) : *GetNameSafe(Hit.GetComponent()), Hit.ItemIndex, *Me()->GetActorLocation().ToCompactString());
				return;
			}
		}
	}

	static void AddWall()
	{
		Add(TEXT("Wand haelt auf"), 14.f, []()
		{
			if (GMark == 0)
			{
				float Best = 1e9f;
				const FVector At = Me()->GetActorLocation();
				for (int32 i = 0; i < 72; ++i)
				{
					const FVector Dir = FRotator(0.f, i * 5.f, 0.f).Vector();
					FHitResult Hit;
					FCollisionQueryParams Params(NAME_None, false, Me());
					if (GWorldPtr->LineTraceSingleByObjectType(Hit, At, At + Dir * 4000.0, FCollisionObjectQueryParams(ECC_WorldStatic), Params) && Hit.GetComponent()->IsA<UStaticMeshComponent>()
						&& Hit.GetComponent()->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block && FMath::Abs(Hit.Normal.Z) < 0.1 && FVector::DotProduct(Hit.Normal, Dir) < -0.75 && Hit.Distance > 200.f && Hit.Distance < Best)
					{
						// Something low in between, a bench say, would stop the body before the wall does.
						FHitResult First;
						const FVector Aside = FVector(-Dir.Y, Dir.X, 0.0) * 80.0;
						bool bWide = FVector::DotProduct(Hit.Normal, Dir) < -0.97; // head on, else sliding along it past the end is right
						for (const double Side : { -1.0, 1.0 })
						{
							FHitResult Edge;
							bWide &= GWorldPtr->LineTraceSingleByObjectType(Edge, At + Aside * Side, At + Aside * Side + Dir * (Hit.Distance + 60.f), FCollisionObjectQueryParams(ECC_WorldStatic), Params) && Edge.GetComponent() == Hit.GetComponent();
						}
						if (!bWide) { continue; }
						if (!GWorldPtr->SweepSingleByObjectType(First, At, At + Dir * (Hit.Distance + 100.f), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeCapsule(34.f, 45.f), Params)
							|| First.GetComponent() != Hit.GetComponent()) { continue; }
						Best = Hit.Distance; GPoint = Hit.ImpactPoint; GNormal = Hit.Normal.GetSafeNormal2D();
						GNote = GetNameSafe(Hit.GetActor());
					}
				}
				GInside = 0; GInsideOf.Reset();
				if (Best > 1e8f) { GNote = TEXT("keine Wand gefunden"); return false; }
				GMark = 1; GClock = GTime + Best / 300.f + 1.5f;
				Look(GPoint);
				Walk(1.f);
				return false;
			}
			CheckInside();
			if (GTime < GClock) { return false; }
			if (GMark == 1) { GMark = 2; Shot(TEXT("wand")); Walk(0.f); GFrom = Me()->GetActorLocation(); }
			if (GTime < GClock + 1.2f) { return false; }
			const double Gap = FVector::DotProduct(Me()->GetActorLocation() - GPoint, GNormal), Moved = FVector::Dist2D(GFrom, Me()->GetActorLocation());
			GNote += FString::Printf(TEXT(": %.0f cm davor, danach %.0f cm verschoben, %d Bilder in etwas Festem %s"), Gap, Moved, GInside, *GInsideOf);
			GMark = 3;
			if (!(Gap > 25.0 && Gap < 90.0 && Moved < 15.0 && GInside == 0)) { GTime = 1e6f; return false; }
			return true;
		});
		Add(TEXT("nie in einer Wand"), 25.f, []()
		{
			if (GMark == 0) { GMark = 1; GClock = 0.f; GInside = 0; GInsideOf.Reset(); GWay = 0.0; GLast = Me()->GetActorLocation(); Me()->SetInputButton(EMMOInputButton::Sprint, true); }
			// Criss-cross through the town, always on into whatever is there.
			if (GTime >= GClock) { GClock = GTime + 1.5f; PC()->SetControlRotation(FRotator(-10.f, FMath::FRandRange(-180.f, 180.f), 0.f)); Walk(1.f); }
			CheckInside();
			GWay += FVector::Dist2D(GLast, Me()->GetActorLocation()); GLast = Me()->GetActorLocation();
			if (GTime < 20.f) { return false; }
			Me()->SetInputButton(EMMOInputButton::Sprint, false);
			Walk(0.f);
			GNote = FString::Printf(TEXT("%.0f m gelaufen, %d Bilder in etwas Festem %s"), GWay / 100.0, GInside, *GInsideOf);
			if (GInside > 0 || GWay < 2000.0) { GTime = 1e6f; return false; }
			return true;
		});
	}

	static void Build(const TArray<FString>& Args)
	{
		const bool bAll = !Args.ContainsByPredicate([](const FString& A) { return A == TEXT("walls") || A == TEXT("gear") || A == TEXT("abilities") || A == TEXT("windows"); });
		Add(TEXT("Spieler bereit"), 60.f, []() { GFirst = Me()->GetActorLocation(); return Me()->Attributes && Me()->Attributes->GetMaxHealth() > 0.f && Me()->GetVelocity().Size() < 5.f && GTime > 8.f; });
		if (UMMOSoundSet::Get())
		{
			// Tests run without sound; that a recording is picked can be told all the same.
			Add(TEXT("Aufnahmen statt einfacher Klaenge"), 5.f, []()
			{
				int32 Simple = 0, Takes = 0;
				for (const TPair<TObjectPtr<USoundBase>, FMMOSoundTakes>& One : UMMOSoundSet::Get()->Sounds)
				{
					float Pitch = 1.f;
					USoundBase* Heard = UMMOSoundSet::Pick(One.Key, &Pitch);
					Simple += !Heard || Heard == One.Key || Pitch < 0.8f || Pitch > 1.25f;
					Takes += One.Value.Takes.Num();
				}
				GNote = FString::Printf(TEXT("%d Klaenge, %d Aufnahmen, %d ohne"), UMMOSoundSet::Get()->Sounds.Num(), Takes, Simple);
				return Simple == 0 && Takes > 0;
			});
		}
		if (bAll || Args.Contains(TEXT("walls")))
		{
			AddEven(TEXT("gleichmaessig laufen"), 0.06);
			AddWall();
			// Always the same horse, and right beside it: after the walk before, houses may stand in between.
			Add(TEXT(""), 25.f, []()
			{
				AMMOMount* Best = nullptr;
				for (TActorIterator<AMMOMount> It(GWorldPtr.Get()); It; ++It) { if (!It->bCanFly && !It->GetRider(0) && (!Best || It->GetDistanceTo(GFirst) < Best->GetDistanceTo(GFirst))) { Best = *It; } }
				if (Me()->GetMount() || !Best) { Walk(0.f); return true; }
				if (GMark == 0) { GMark = 1; Walk(0.f); OnServer(FString::Printf(TEXT("MMO.Test.Put %s"), *(Best->GetActorLocation() - Best->GetActorRightVector() * 230.0 + FVector(0.0, 0.0, 110.0)).ToString())); }
				if (GTime > 1.5f && Every(1.f)) { Me()->Server_Interact(Best); }
				return false;
			});
			Add(TEXT("aufsteigen mit eigener Bewegung"), 3.f, []()
			{
				const UAnimMontage* Montage = Me()->GetMesh()->GetAnimInstance()->GetCurrentActiveMontage();
				GNote = GetNameSafe(Montage);
				if (GMark == 0 && GTime > 0.2f) { GMark = 1; Shot(TEXT("aufsteigen")); }
				return Me()->GetMount() && Montage && Montage->GetName() == TEXT("AM_MMO_MountUp") && GTime > 0.25f;
			});
			AddEven(TEXT("gleichmaessig reiten"), 0.06);
			Add(TEXT("vom Reittier aus keine Faehigkeit"), 4.f, []()
			{
				if (Every(0.3f)) { Me()->ActivateAbilitySlot(3); }
				if (GMark == 0 && GTime > 0.8f) { GMark = 1; Shot(TEXT("beritten")); }
				return GTime > 1.2f && Me()->GetMount() && !Me()->IsCasting();
			});
			Add(TEXT(""), 5.f, []() { if (Me()->GetMount() && Every(1.f)) { Me()->Server_Interact(Me()->GetMount()); } return !Me()->GetMount(); });
		}
		if (bAll || Args.Contains(TEXT("abilities")))
		{
			// The abilities of a character without classes. MMO.Test.Classes looks at those with.
			Add(TEXT(""), 2.f, []() { if (GMark == 0) { GMark = 1; OnServer(TEXT("MMO.Test.NoClasses")); } if (Me()->GetClasses()) { Me()->GetClasses()->ClassSet = nullptr; } return GTime > 1.f; });
			Add(TEXT("Tasche hat 30 Plaetze, Waffe in der Hand"), 5.f, []()
			{
				GNote = FString::Printf(TEXT("%d Plaetze, %d belegt, Waffe %s"), Bag()->GetBagCapacity(), Bag()->GetBagCount(), *Bag()->GetEquippedId(EMMOEquipSlot::Weapon).ToString());
				return Bag()->GetBagCapacity() >= 30 && Bag()->IsSlotEquipped(EMMOEquipSlot::Weapon);
			});
			const TPair<FName, const TCHAR*> Weapons[] = { { TEXT("sword_iron"), TEXT("Sword") }, { TEXT("staff_oak"), TEXT("Staff") }, { TEXT("bow_hunter"), TEXT("Bow") } };
			for (const auto& W : Weapons)
			{
				AddWear({ W.Key }, 1, W.Value);
				for (const int32 Slot : { 0, 4, 1, 2, 3 }) { AddAbility(Slot, W.Value, Slot != 3); }
			}
			Add(TEXT("ohne Waffe"), 5.f, []()
			{
				if (Every(0.6f) && Bag()->IsSlotEquipped(EMMOEquipSlot::Weapon)) { Hud()->NotifyHitBoxClick(*FString::Printf(TEXT("equip_%d"), int32(EMMOEquipSlot::Weapon))); }
				return !Bag()->IsSlotEquipped(EMMOEquipSlot::Weapon);
			});
			for (const int32 Slot : { 0, 1 }) { AddAbility(Slot, TEXT("Unarmed"), true); }
		}
		if (GShots && Args.Contains(TEXT("windows")))
		{
			const TPair<const TCHAR*, void (AMMOHUD::*)()> Pages[] = { { TEXT("quests"), &AMMOHUD::ToggleQuestLog }, { TEXT("talente"), &AMMOHUD::ToggleTalents }, { TEXT("erfolge"), &AMMOHUD::ToggleAchievements }, { TEXT("gilde"), &AMMOHUD::ToggleGuild } };
			for (const auto& Page : Pages)
			{
				Add(TEXT(""), 2.f, [Page]() { if (GMark == 0) { GMark = 1; (Hud()->*Page.Value)(); } if (GMark == 1 && GTime > 0.4f) { GMark = 2; Shot(Page.Key); } if (GTime > 0.8f) { (Hud()->*Page.Value)(); return true; } return false; });
			}
			Add(TEXT(""), 2.f, []() { if (GMark == 0) { GMark = 1; Hud()->OnEscape(); } if (GMark == 1 && GTime > 0.4f) { GMark = 2; Shot(TEXT("menue")); } return GTime > 0.8f; });
			Add(TEXT(""), 2.f, []() { if (GMark == 0) { GMark = 1; Hud()->NotifyHitBoxClick(TEXT("menu_controls")); } if (GMark == 1 && GTime > 0.4f) { GMark = 2; Shot(TEXT("steuerung")); } if (GTime > 0.8f) { Hud()->OnEscape(); Hud()->OnEscape(); return true; } return false; });
			Add(TEXT("zum Schmied"), 30.f, []()
			{
				if (Me()->GetCurrentVendor() && GTime > 0.5f) { Walk(0.f); return true; }
				AMMOVendor* Best = nullptr;
				for (TActorIterator<AMMOVendor> It(GWorldPtr.Get()); It; ++It) { if (!Best || It->GetName().Contains(TEXT("Schmied"))) { Best = *It; } }
				return Best && GoTo(Best->GetActorLocation(), 60.f) && Me()->GetCurrentVendor();
			});
			Add(TEXT(""), 3.f, []() { if (GMark == 0) { GMark = 1; Hud()->ToggleStore(); Hud()->ToggleInventory(); } if (GTime > 0.5f) { Hud()->NotifyHitBoxBeginCursorOver(TEXT("buy_5")); } if (GMark == 1 && GTime > 1.f) { GMark = 2; Shot(TEXT("laden")); } if (GTime > 1.4f) { Hud()->ToggleStore(); Hud()->ToggleQuestLog(); return true; } return false; });
			Add(TEXT(""), 3.f, []() { if (GTime > 0.5f) { Hud()->NotifyHitBoxBeginCursorOver(TEXT("ability_2")); } if (GMark == 0 && GTime > 0.7f) { GMark = 1; Shot(TEXT("quests am haendler")); } return GTime > 1.2f; });
		}
		if ((bAll || Args.Contains(TEXT("gear"))) && Me() && Me()->HasAuthority())
		{
			Add(TEXT(""), 2.f, []() { Me()->GetProgression()->RestoreState(12, 0); return GTime > 0.5f; });
			AddWear({ TEXT("sword_iron"), TEXT("helmet_leather"), TEXT("chest_leather"), TEXT("gloves_cloth"), TEXT("belt_travel"), TEXT("legs_leather"), TEXT("feet_leather") }, 12, TEXT("Leder"));
			AddWindowShot(TEXT("leder"));
			AddWear({ TEXT("sword_iron"), TEXT("helmet_iron"), TEXT("chest_iron"), TEXT("gloves_iron"), TEXT("belt_pouches"), TEXT("legs_iron"), TEXT("feet_iron") }, 12, TEXT("Eisen"));
			AddWindowShot(TEXT("eisen"));
			Add(TEXT("Figur im Inventar traegt dasselbe"), 3.f, []()
			{
				if (!Hud()->IsInventoryOpen()) { Hud()->ToggleInventory(); }
				const int32 Shown = Hud()->GetPreview() ? Hud()->GetPreview()->GetNumPieces() : 0;
				GNote = FString::Printf(TEXT("%d von %d Teilen"), Shown, NumPieces());
				if (GTime < 0.5f || Shown == 0 || Shown != NumPieces()) { return false; }
				Hud()->ToggleInventory();
				return true;
			});
			AddWear({ TEXT("bow_hunter"), TEXT("helmet_chain"), TEXT("chest_chain"), TEXT("gloves_chain"), TEXT("legs_chain"), TEXT("feet_chain") }, 10, TEXT("Kette"));
			AddWindowShot(TEXT("kette"));
			AddWear({ TEXT("staff_rune"), TEXT("helmet_rune"), TEXT("chest_rune"), TEXT("gloves_rune"), TEXT("belt_rune"), TEXT("legs_rune"), TEXT("feet_rune") }, 12, TEXT("Runen"));
			AddWindowShot(TEXT("runen"));
			AddWear({ TEXT("sword_dragon"), TEXT("helmet_dragon"), TEXT("chest_dragon"), TEXT("gloves_dragon"), TEXT("belt_giant"), TEXT("legs_dragon"), TEXT("feet_dragon") }, 12, TEXT("Drache"));
			AddWindowShot(TEXT("drache"));
		}
	}

	static bool Tick(float Dt)
	{
		if (!GWorldPtr.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
		if (!Me() || !Hud()) { return true; }
		if (GSteps.IsEmpty()) { return true; }
		GDelta = GWorldPtr->GetDeltaSeconds();
		GTime += GDelta;
		const FStep& Step = GSteps[GStep];
		const bool bOk = Step.Run();
		if (!bOk && GTime < Step.Limit) { return true; }
		if (!Step.Name.IsEmpty()) { MMOTestRun::Check(bOk, Step.Name, GNote); }
		Walk(0.f);
		GTime = 0.f; GMark = 0; GNote.Reset();
		if (++GStep < GSteps.Num()) { return true; }
		MMOTestRun::End();
		return false;
	}

	static FAutoConsoleCommandWithWorldAndArgs GVisuals(TEXT("MMO.Test.Visuals"), TEXT("Checks effects, montages, equipment meshes, walls and smoothness. Arguments: walls, abilities, gear, windows, shots"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			MMOTestRun::Begin();
			GSteps.Reset(); GStep = 0; GTime = 0.f; GMark = 0;
			GShots = Args.Contains(TEXT("shots"));
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Args, Waited = 0.f](float Dt) mutable
			{
				if (GSteps.IsEmpty())
				{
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
				}
				return Tick(Dt);
			}));
		}));
}

#endif
