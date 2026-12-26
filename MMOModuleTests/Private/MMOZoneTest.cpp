// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Zone, standalone or on a listen server: are camps nobody is near switched off, do they come back in time, and
// do their mobs stand on the ground? 'shots' also photographs the zone.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Containers/Ticker.h"
#include "Dungeon/MMODungeon.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Components/WeaponComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/CapsuleComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Settings/MMOModuleSettings.h"
#include "Spawning/MMOMobSpawner.h"
#include "Store/MMOVendor.h"

namespace MMOZoneTest
{
	struct FView { const TCHAR* Name; FVector Eye; FVector At; bool bGo; };

	struct FRun
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ACameraActor> Camera;
		TArray<FView> Views;
		TWeakObjectPtr<AMMOMobSpawner> Camp;
		int32 Phase = 0;
		int32 View = -1;
		float Time = 0.f;
		float Worst = 0.f;
		FVector Home;
		TArray<TWeakObjectPtr<AMMOVendor>> Vendors;
		TArray<FString> Closed;
		int32 Vendor = 0;
		int32 Bag = -1;
		bool bSold = false;
	};

	static float GroundUnder(const UWorld* World, const FVector& At)
	{
		FHitResult Hit;
		return World->LineTraceSingleByObjectType(Hit, FVector(At.X, At.Y, At.Z + 300.0), FVector(At.X, At.Y, At.Z - 20000.0), FCollisionObjectQueryParams(ECC_WorldStatic)) ? Hit.ImpactPoint.Z : At.Z;
	}

	static bool Tick(FRun& R, float Dt)
	{
		UWorld* World = R.World.Get();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		AMMOPlayerCharacter* Me = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
		if (!World) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
		if (!Me) { return true; }
		R.Time += Dt;
		const float Radius = UMMOModuleSettings::Get()->MobSleepRadius;
		const auto Next = [&R]() { ++R.Phase; R.Time = 0.f; R.Worst = 0.f; };

		switch (R.Phase)
		{
		case 0: // settle
			if (R.Time > 9.f)
			{
				R.Home = Me->GetActorLocation();
				int32 Camps = 0, Awake = 0, Wrong = 0, Mobs = 0;
				double Farthest = 0.0;
				for (TActorIterator<AMMOMobSpawner> It(World); It; ++It)
				{
					const double Way = FVector::Dist2D(It->GetActorLocation(), R.Home);
					++Camps; Awake += It->IsAwake(); Mobs += It->GetNumAlive();
					Wrong += It->IsAwake() != (Radius <= 0.f || Way < Radius) || (!It->IsAwake() && It->GetNumAlive() > 0);
					if (Way > Farthest) { Farthest = Way; R.Camp = *It; }
				}
				MMOTestRun::Check(Camps > 0 && Wrong == 0, TEXT("nur Lager in der Naehe sind wach"), FString::Printf(TEXT("%d von %d wach, %d Mobs"), Awake, Camps, Mobs));
				if (Farthest < Radius + 3000.f) { R.Camp = nullptr; }
				if (R.Camp.IsValid()) { Me->TeleportServer(R.Camp->GetActorLocation() + FVector(Radius * 0.8f, 0.f, 0.f).RotateAngleAxis((R.Home - R.Camp->GetActorLocation()).Rotation().Yaw, FVector::UpVector)); }
				Next();
				if (!R.Camp.IsValid()) { R.Phase = 3; }
			}
			return true;
		case 1: // approaching: the camp must be complete long before it comes into sight at RelevancyRadius
			R.Worst = FMath::Max(R.Worst, R.Time > 0.3f ? Dt * 1000.f : 0.f);
			if (R.Camp->GetNumAlive() >= R.Camp->MaxAlive || R.Time > 6.f)
			{
				MMOTestRun::Check(R.Time < 2.5f, TEXT("Lager wacht rechtzeitig auf"), FString::Printf(TEXT("%d von %d Mobs nach %.1f s, laengstes Bild %.0f ms"), R.Camp->GetNumAlive(), R.Camp->MaxAlive, R.Time, R.Worst));
				Next();
			}
			return true;
		case 2:
			if (R.Time > 8.f)
			{
				int32 Mobs = 0, Off = 0, Away = 0;
				for (const TWeakObjectPtr<AUnitBase>& It : R.Camp->GetMobs()) // neighbouring camps may be awake too
				{
					if (!It.IsValid()) { continue; }
					++Mobs;
					const double Feet = It->GetActorLocation().Z - It->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - GroundUnder(World, It->GetActorLocation());
					Off += FMath::Abs(Feet) > 60.0;
					Away += FVector::Dist2D(It->GetActorLocation(), R.Camp->GetActorLocation()) > R.Camp->SpawnRadius * 1.5f + 1500.f + R.Camp->GetPatrolRadius();
				}
				MMOTestRun::Check(Mobs > 0 && Off == 0 && Away == 0, TEXT("Mobs am Boden und in ihrem Gebiet"), FString::Printf(TEXT("%d Mobs, %d nicht am Boden, %d ausserhalb"), Mobs, Off, Away));
				Me->TeleportServer(R.Home);
				Next();
			}
			return true;
		case 3:
			if (R.Camp.IsValid() && R.Time < 8.f) { return true; }
			if (R.Camp.IsValid())
			{
				MMOTestRun::Check(!R.Camp->IsAwake() && R.Camp->GetNumAlive() == 0, TEXT("verlassenes Lager schaltet sich ab"), FString::Printf(TEXT("%d Mobs uebrig"), R.Camp->GetNumAlive()));
			}
			for (TActorIterator<AMMOVendor> It(World); It; ++It) { if (It->GetItemsForSale().Num() > 0) { R.Vendors.Add(*It); } }
			Me->GetWeaponComponent()->AddGold(100000);
			Next();
			return true;
		case 4: // buy and sell at every vendor
		{
			if (R.Vendor >= R.Vendors.Num())
			{
				if (R.Vendors.Num() > 0)
				{
					MMOTestRun::Check(R.Closed.IsEmpty(), TEXT("bei jedem Haendler kaufen und verkaufen"), FString::Printf(TEXT("%d Haendler, Fehler: %s"), R.Vendors.Num(), *FString::Join(R.Closed, TEXT("; "))));
				}
				Me->TeleportServer(R.Home);
				Next();
				return true;
			}
			AMMOVendor* Vendor = R.Vendors[R.Vendor].Get();
			UMMOInventoryComponent* Inv = Me->GetInventory();
			const auto Leave = [&R]() { ++R.Vendor; R.Bag = -1; R.bSold = false; R.Time = 0.f; };
			if (R.Bag < 0)
			{
				if (R.Time <= Dt * 1.5f) { Me->TeleportServer(Vendor->GetActorLocation() + Vendor->GetActorForwardVector() * 150.f + FVector(0, 0, 60)); }
				if (R.Time > 1.f && Me->GetCurrentVendor())
				{
					FName Cheapest;
					int32 Price = MAX_int32;
					for (const FName Id : Me->GetCurrentVendor()->GetItemsForSale()) { const int32 P = Inv->GetItemDef(Id).Price; if (!Inv->GetItemDef(Id).Consumable.IsValid() && !Inv->GetItemDef(Id).bMaterial && P < Price) { Price = P; Cheapest = Id; } }
					if (Cheapest.IsNone()) // an innkeeper: what one eats goes to the supplies
					{
						const FName Food = Me->GetCurrentVendor()->GetItemsForSale()[0];
						Inv->Server_BuyItem(Food);
						if (Me->GetSupplies()->GetCount(Food) <= 0) { R.Closed.Add(GetNameSafe(Vendor) + TEXT(" verkauft nicht")); }
						Leave();
						return true;
					}
					R.Bag = Inv->GetBagCount();
					Inv->Server_BuyItem(Cheapest);
				}
				else if (R.Time > 5.f) { R.Closed.Add(GetNameSafe(Vendor) + TEXT(" nicht erreichbar")); Leave(); }
			}
			else if (!R.bSold && Inv->GetBagCount() > R.Bag) { R.bSold = true; Inv->Server_SellBagItem(Inv->GetBagCount() - 1); }
			else if (R.bSold && Inv->GetBagCount() == R.Bag) { Leave(); }
			else if (R.Time > 5.f) { R.Closed.Add(GetNameSafe(Vendor) + (R.bSold ? TEXT(" kauft nicht") : TEXT(" verkauft nicht"))); Leave(); }
			return true;
		}
		default:
			if (R.Views.IsEmpty()) { MMOTestRun::End(); return false; }
			if (R.View < 0 || R.Time > (R.Views[R.View].bGo ? 7.f : 2.5f))
			{
				if (R.View >= 0)
				{
					UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), R.Views[R.View].Name);
					PC->ConsoleCommand(TEXT("Shot"));
				}
				++R.View; R.Time = 0.f;
				if (R.View >= R.Views.Num()) { R.Views.Reset(); return true; }
			}
			else if (R.Time <= Dt * 3.f) // one or two frames after the last picture
			{
				const FView& V = R.Views[R.View];
				if (!R.Camera.IsValid()) { R.Camera = World->SpawnActor<ACameraActor>(); R.Camera->GetCameraComponent()->SetConstraintAspectRatio(false); }
				if (V.bGo) { Me->TeleportServer(FVector(V.Eye.X, V.Eye.Y, GroundUnder(World, V.Eye) + 100.0)); }
				R.Camera->SetActorLocationAndRotation(V.Eye, (V.At - V.Eye).Rotation());
				PC->SetViewTarget(R.Camera.Get());
			}
			return true;
		}
	}

	static FAutoConsoleCommandWithWorldAndArgs GZone(TEXT("MMO.Test.Zone"), TEXT("Checks that camps nobody is near are switched off and come back in time. 'shots' also photographs the zone."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (!World || World->GetNetMode() == NM_Client) { return; }
			TSharedRef<FRun> R = MakeShared<FRun>();
			R->World = World;
			MMOTestRun::Begin();
			if (Args.Contains(TEXT("shots")))
			{
				R->Views = { { TEXT("ueberblick"), FVector(-14000, -9000, 9500), FVector(0, 0, 0), false }, { TEXT("markt"), FVector(2300, -700, 420), FVector(-600, 200, 220), false },
					{ TEXT("haendler"), FVector(-900, -300, 230), FVector(-2000, 350, 150), false }, { TEXT("strasse"), FVector(6800, 150, 260), FVector(0, 0, 300), false }, { TEXT("tor"), FVector(11500, 900, 420), FVector(7000, -300, 500), false } };
				TSet<UClass*> Seen;
				for (TActorIterator<AMMOMobSpawner> It(World); It; ++It)
				{
					bool bKnown = false;
					Seen.Add(It->GetClass(), &bKnown);
					const FVector At = It->GetActorLocation();
					if (!bKnown) { R->Views.Add({ TEXT("lager"), At + FVector(-1900, -1500, 750), At, true }); }
				}
				for (TActorIterator<AMMODungeon> It(World); It; ++It) { const FVector At = It->GetActorLocation(); R->Views.Add({ TEXT("dungeon"), At + FVector(3800, 2400, 1300), At, false }); break; }
			}
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([R](float Dt) { return Tick(*R, Dt); }));
		}));
}

#endif
