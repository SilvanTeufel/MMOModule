// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Trailer: plays the scenes of the video for the product page and hands every picture to ffmpeg, one film per scene.
// The clock runs with a fixed step, so that the film is smooth however long a picture takes.
// Arguments: ffmpeg=<exe> out=<folder> [fps=60] [only=<part of a name>]. Not part of the MMO Template package.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Actors/Pickup.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Characters/MMOAppearance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Classes/MMOClassComponent.h"
#include "Components/TextRenderComponent.h"
#include "Containers/Ticker.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformProcess.h"
#include "Instances/MMODungeonInstance.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Mass/MassActorBindingComponent.h"
#include "Misc/App.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Professions/MMOResourceNode.h"
#include "Progression/MMOProgressionComponent.h"
#include "Spawning/MMOMobSpawner.h"
#include "UI/MMOHUD.h"
#include "UnrealClient.h"
#include "World/MMOMount.h"
#include "MMOLog.h"
#include "MMOTestRun.h"

namespace MMOTrailer
{
	/** Ready is called until it returns true and is not filmed. Play gets the seconds since then. */
	struct FScene { FString Name; float Seconds; TFunction<bool(float)> Ready; TFunction<void(float, float)> Play; TFunction<void()> Done; };
	static TArray<FScene> GScenes;
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TWeakObjectPtr<ACameraActor> GCamera;
	static TArray<TWeakObjectPtr<AUnitBase>> GFoes;
	static FString GExe, GOut;
	static int32 GAt = 0, GFps = 60, GNext = 0, GFrames = 0;
	static float GTime = 0.f;
	static bool GPlaying = false;
	static FVector GHome;
	static void* GPipe = nullptr;
	static FProcHandle GFilm;
	static FDelegateHandle GPictures;

	static AMMOPlayerController* PC() { return GWorldPtr.IsValid() ? Cast<AMMOPlayerController>(GWorldPtr->GetFirstPlayerController()) : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static AMMOHUD* Hud() { return PC() ? Cast<AMMOHUD>(PC()->GetHUD()) : nullptr; }
	static void ShowHud(bool bShow) { if (Hud()) { Hud()->bShowHUD = bShow; } }

	static void Look(const FVector& Eye, const FVector& At, float Fov = 60.f)
	{
		if (!GCamera.IsValid()) { GCamera = GWorldPtr->SpawnActor<ACameraActor>(); GCamera->GetCameraComponent()->SetConstraintAspectRatio(false); }
		GCamera->GetCameraComponent()->SetFieldOfView(Fov);
		GCamera->SetActorLocationAndRotation(Eye, (At - Eye).Rotation());
		if (PC()->GetViewTarget() != GCamera.Get()) { PC()->SetViewTarget(GCamera.Get()); }
		for (TObjectIterator<UTextRenderComponent> It; It; ++It) // signs seen from behind would be mirrored
		{
			if (It->GetWorld() == GWorldPtr.Get()) { It->SetVisibility(((Eye - It->GetComponentLocation()) | It->GetForwardVector()) > 0.0); }
		}
	}
	static void OwnView() { PC()->SetViewTarget(Me()); }

	static double Ground(double X, double Y)
	{
		FHitResult Hit;
		return GWorldPtr->LineTraceSingleByObjectType(Hit, FVector(X, Y, 20000.0), FVector(X, Y, -20000.0), FCollisionObjectQueryParams(ECC_WorldStatic)) ? Hit.ImpactPoint.Z : 0.0;
	}
	/** The spot of the town square with the most free space around it. */
	static FVector FreeSpot()
	{
		FVector Best = Me()->GetActorLocation();
		double Most = 0.0;
		FCollisionQueryParams Params; Params.AddIgnoredActor(Me());
		for (int32 X = -2400; X <= 2400; X += 150) for (int32 Y = -2400; Y <= 2400; Y += 150)
		{
			const double Z = Ground(X, Y);
			if (FMath::Abs(Z - Ground(-1025, -1025)) > 40.0) { continue; }
			double Free = 200.0;
			while (Free < 1200.0 && !GWorldPtr->OverlapAnyTestByObjectType(FVector(X, Y, Z + Free + 80.0), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(float(Free)), Params)) { Free += 50.0; }
			if (Free > Most) { Most = Free; Best = FVector(X, Y, Z + Me()->GetSimpleCollisionHalfHeight() + 5.0); }
		}
		UE_LOG(LogMMO, Display, TEXT("MMO_SPOT %s free %.0f"), *Best.ToString(), Most);
		return Best;
	}
	static void Walk(float Forward) { if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("MMO.Test.CtrlForward"))) { Var->Set(Forward, ECVF_SetByConsole); } }
	static bool InMass(const AUnitBase* Unit) { return Unit && Unit->MassActorBindingComponent && Unit->MassActorBindingComponent->GetEntityHandle().IsSet(); }

	// ---- Film

	static void OpenFilm(int32 W, int32 H, const FString& Name)
	{
		void* Read = nullptr;
		FPlatformProcess::CreatePipe(Read, GPipe, true);
		const FString Args = FString::Printf(TEXT("-y -loglevel error -f rawvideo -pix_fmt bgra -s %dx%d -r %d -i - -c:v libx264 -preset veryfast -crf 12 -pix_fmt yuv420p \"%s/%s.mp4\""), W, H, GFps, *GOut, *Name);
		GFilm = FPlatformProcess::CreateProc(*GExe, *Args, false, true, true, nullptr, 0, nullptr, nullptr, Read);
		FPlatformProcess::ClosePipe(Read, nullptr);
		GFrames = 0;
	}
	static void CloseFilm()
	{
		if (!GPipe) { return; }
		FPlatformProcess::ClosePipe(nullptr, GPipe);
		GPipe = nullptr;
		FPlatformProcess::WaitForProc(GFilm);
		MMOTestRun::Check(GFrames > 0, GScenes[GAt].Name, FString::Printf(TEXT("%d Bilder"), GFrames));
	}
	static void OnPicture(int32 W, int32 H, const TArray<FColor>& Colors)
	{
		if (!GPlaying) { return; }
		if (!GPipe) { OpenFilm(W, H, GScenes[GAt].Name); }
		const uint8* Data = reinterpret_cast<const uint8*>(Colors.GetData());
		for (int64 Left = int64(W) * H * 4; Left > 0;)
		{
			int32 Written = 0;
			if (!FPlatformProcess::WritePipe(GPipe, Data, int32(FMath::Min<int64>(Left, 1 << 22)), &Written) || Written <= 0) { break; }
			Data += Written; Left -= Written;
		}
		++GFrames;
	}

	// ---- Scenes

	static void Add(const TCHAR* Name, float Seconds, TFunction<bool(float)> Ready, TFunction<void(float, float)> Play, TFunction<void()> Done = nullptr)
	{
		GScenes.Add({ FString::Printf(TEXT("%02d_%s"), GScenes.Num() + 1, Name), Seconds, MoveTemp(Ready), MoveTemp(Play), MoveTemp(Done) });
	}

	/** What fell in the scene before is not to lie around in the next one. */
	static void Tidy()
	{
		for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It) { if (!It->IsA<AMMOPlayerCharacter>() && It->Attributes && It->Attributes->GetHealth() <= 0.f) { It->Destroy(); } }
		for (TActorIterator<APickup> It(GWorldPtr.Get()); It; ++It) { It->Destroy(); }
	}

	static void Clear()
	{
		for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It) { if (!It->IsA<AMMOPlayerCharacter>() && It->TeamId == 2 && It->Attributes && FVector::Dist2D(It->GetActorLocation(), Me()->GetActorLocation()) < 4000.0) { It->Attributes->SetAttributeHealth(0.f); } }
		GFoes.Reset();
	}

	/** Places are X, Y and the height above the ground. */
	static void AddFlight(const TCHAR* Name, float Seconds, FVector From, FVector To, FVector At)
	{
		static double FromZ, ToZ, AtZ;
		Add(Name, Seconds, [=](float T)
		{
			ShowHud(false);
			FromZ = Ground(From.X, From.Y); ToZ = Ground(To.X, To.Y); AtZ = Ground(At.X, At.Y);
			if (T < 0.1f) { Clear(); }
			if (T > 4.f) { Tidy(); }
			Look(From + FVector(0, 0, FromZ), At + FVector(0, 0, AtZ));
			return T > 5.f; // what is far away loads
		}, [=](float T, float)
		{
			Look(FMath::Lerp(From + FVector(0, 0, FromZ), To + FVector(0, 0, ToZ), double(FMath::SmoothStep(-0.2f, 1.2f, T / Seconds))), At + FVector(0, 0, AtZ));
		});
	}

	static void Dress(FName Class, const TCHAR* Set)
	{
		Me()->GetProgression()->Level = 12;
		Me()->GetClasses()->StartPoints = 60;
		Me()->GetClasses()->ChooseClass(Class);
		for (const TCHAR* Piece : { TEXT("helmet"), TEXT("chest"), TEXT("gloves"), TEXT("belt"), TEXT("legs"), TEXT("feet"), TEXT("weapon"), TEXT("necklace"), TEXT("ring1"), TEXT("ring2") })
		{
			const FName Id(*FString::Printf(TEXT("%s_%s"), Set, Piece));
			UMMOInventoryComponent* Bag = Me()->GetInventory();
			const int32 Index = Bag->GetBagItemIds().IndexOfByKey(Id);
			if (Index != INDEX_NONE) { Bag->EquipFromBag(Index); }
			else if (Bag->GetEquippedId(Bag->GetItemDef(Id).Slot) != Id) { Bag->EquipItemById(Id); }
		}
	}

	/** One class in front of a few foes: its abilities one after the other, with a camera that circles. */
	static void AddFight(FName Class, const TCHAR* Set, FName Race, int32 Body, TArray<int32> Slots, const TCHAR* Mob, int32 NumMobs, double Distance, float Seconds, double Angle)
	{
		Add(*(TEXT("class_") + Class.ToString()), Seconds, [=](float T)
		{
			ShowHud(true);
			if (GNext == 0)
			{
				GNext = 1;
				Clear();
				Me()->TeleportServer(GHome);
				PC()->SetControlRotation(FRotator(-10.0, 90.0, 0.0));
				Me()->SetRace(Race);
				if (const UMMOAppearanceSet* Looks = UMMOAppearanceSet::Get())
				{
					FMMOAppearance Person = Looks->Roll(GetTypeHash(Class.ToString()) + Body * 31, Me()->GetRace());
					Person.Body = uint8(Body + 1);
					Me()->SetAppearance(Person);
				}
				Dress(Class, Set);
				return false;
			}
			if (GNext == 1 && T > 1.5f)
			{
				GNext = 2;
				UClass* Kind = LoadClass<AUnitBase>(nullptr, *FString::Printf(TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_%s.BP_MMOMob_%s_C"), Mob, Mob));
				for (int32 i = 0; i < NumMobs; ++i) { GFoes.Add(AMMOMobSpawner::SpawnMob(GWorldPtr.Get(), Kind, GHome + FVector((i - (NumMobs - 1) * 0.5) * 190.0, Distance + (i % 2) * 90.0, 0.0), 2)); }
			}
			if (T > 4.f) { Tidy(); }
			if (GNext != 2 || T < 4.5f) { return false; }
			for (const auto& Foe : GFoes)
			{
				if (!InMass(Foe.Get())) { return T > 12.f; }
				Foe->Attributes->SetAttributeMaxHealth(1400.f); Foe->Attributes->SetAttributeHealth(1400.f); Foe->Attributes->SetAttributeAttackDamage(2.f);
			}
			if (!GFoes.Num() || !GFoes[0].IsValid()) { return false; }
			Me()->Server_SetTarget(GFoes[0].Get());
			GNext = 0;
			return true;
		}, [=](float T, float)
		{
			Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth());
			Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
			FVector Mid = Me()->GetActorLocation();
			AUnitBase* Foe = nullptr;
			for (const auto& One : GFoes) { if (One.IsValid() && One->Attributes && One->Attributes->GetHealth() > 0.f) { Foe = One.Get(); break; } }
			if (Foe)
			{
				if (Me()->GetCurrentTarget() != Foe) { Me()->Server_SetTarget(Foe); }
				Mid = FMath::Lerp(Mid, Foe->GetActorLocation(), 0.4);
				PC()->SetControlRotation(FRotator(-10.0, (Foe->GetActorLocation() - Me()->GetActorLocation()).Rotation().Yaw, 0.0));
			}
			static FVector Smooth;
			Smooth = T < 0.05f ? Mid : FMath::Lerp(Smooth, Mid, 0.05);
			const double Turn = FMath::DegreesToRadians(Angle + T / Seconds * 55.0);
			const double Away = Distance == 300.0 ? 900.0 : 620.0 * FMath::Clamp(Me()->GetSimpleCollisionHalfHeight() / 88.0, 0.65, 1.2); // the big one needs room
			Look(Smooth + FVector(FMath::Cos(Turn) * Away, FMath::Sin(Turn) * Away, Away * 0.31), Smooth + FVector(0, 0, 10.0));
			if (T > 0.4f && Slots.Num() && Me()->GetGCDRemaining() <= 0.f && !Me()->IsCasting())
			{
				for (int32 i = 0; i < Slots.Num(); ++i)
				{
					const int32 Slot = Slots[(GNext + i) % Slots.Num()];
					if (Me()->GetAbilityCooldownRemaining(Slot) > 0.f) { continue; }
					Me()->ActivateAbilitySlot(Slot);
					GNext += i + 1;
					break;
				}
			}
		});
	}

	static void AddCreator()
	{
		Add(TEXT("creator"), 17.f, [](float T)
		{
			ShowHud(true); OwnView();
			if (T < 2.f) { return false; }
			Hud()->ToggleCharacters(); Hud()->NotifyHitBoxClick(TEXT("chars_new"));
			return true;
		}, [](float T, float)
		{
			// What is clicked when.
			static const TPair<float, const TCHAR*> Clicks[] = { { 0.9f, TEXT("chars_race_1") }, { 1.7f, TEXT("chars_race_2") }, { 2.5f, TEXT("chars_race_3") }, { 3.3f, TEXT("chars_race_4") }, { 4.1f, TEXT("chars_race_5") }, { 4.9f, TEXT("chars_race_6") },
				{ 5.7f, TEXT("chars_race_2") }, { 5.8f, TEXT("chars_body_1") }, { 6.6f, TEXT("chars_step_01") }, { 7.2f, TEXT("chars_look_hair_1") }, { 7.7f, TEXT("chars_look_hair_4") }, { 8.2f, TEXT("chars_look_beard_4") }, { 8.7f, TEXT("chars_look_beard_2") },
				{ 9.2f, TEXT("chars_look_horns_3") }, { 9.7f, TEXT("chars_look_tattoo_3") }, { 10.2f, TEXT("chars_look_tattoo_6") }, { 10.8f, TEXT("chars_look_face_2") }, { 11.6f, TEXT("chars_step_02") }, { 12.3f, TEXT("chars_class_1") }, { 13.1f, TEXT("chars_class_2") },
				{ 13.9f, TEXT("chars_class_3") }, { 14.7f, TEXT("chars_class_4") }, { 15.5f, TEXT("chars_class_5") } };
			if (T < 0.1f) { GNext = 0; }
			while (GNext < UE_ARRAY_COUNT(Clicks) && T >= Clicks[GNext].Key) { Hud()->NotifyHitBoxClick(Clicks[GNext].Value); ++GNext; }
		}, []() { Hud()->NotifyHitBoxClick(TEXT("chars_cancel")); Hud()->ToggleCharacters(); });
	}

	static void AddTalents(FName Class, const TCHAR* Set, int32 Branch)
	{
		Add(*(TEXT("talents_") + Class.ToString()), 5.f, [=](float T)
		{
			ShowHud(true); OwnView();
			if (GNext == 0) { GNext = 1; Clear(); Dress(Class, Set); Me()->GetClasses()->ResetClass(Me()->GetClasses()->GetCurrentIndex()); Hud()->ToggleTalents(); }
			Tidy();
			return T > 2.5f;
		}, [=](float T, float)
		{
			static float Last = 0.f;
			if (T < 0.05f) { Last = 0.f; }
			if (T - Last < 0.14f || T < 0.5f) { return; }
			Last = T;
			UMMOClassComponent* C = Me()->GetClasses();
			// Down one arm of the tree to its end, then the next one.
			const int32 Index = C->GetCurrentIndex();
			int32 Best = INDEX_NONE, Row = -1;
			for (int32 t = Branch * 15; t < Branch * 15 + 15; ++t)
			{
				if (C->CanInvest(Index, t) && C->GetCurrentClass()->GetTalent(t)->Place.Y > Row) { Best = t; Row = C->GetCurrentClass()->GetTalent(t)->Place.Y; }
			}
			if (Best != INDEX_NONE) { C->Invest(Index, Best); }
		}, []() { Hud()->ToggleTalents(); });
	}

	static void AddGather(const TCHAR* Name, FName Item, EMMOProfession Job, double Distance, float Seconds)
	{
		static TWeakObjectPtr<AMMOResourceNode> Node;
		Add(Name, Seconds, [=](float T)
		{
			ShowHud(true);
			if (GNext == 0)
			{
				GNext = 1;
				Clear();
				Me()->GetProfessions()->Restore(Job, 80, {});
				double Best = TNumericLimits<double>::Max();
				for (TActorIterator<AMMOResourceNode> It(GWorldPtr.Get()); It; ++It) { if (It->ItemId == Item && !It->IsGone() && It->GetActorLocation().SizeSquared2D() < Best) { Best = It->GetActorLocation().SizeSquared2D(); Node = *It; } }
				if (!Node.IsValid()) { return false; }
				const FVector At = Node->GetActorLocation() - FVector(0, Distance, 0);
				Me()->TeleportServer(FVector(At.X, At.Y, Node->GetActorLocation().Z + Me()->GetSimpleCollisionHalfHeight() + 20.0));
				PC()->SetControlRotation(FRotator(0, 90, 0));
			}
			Tidy();
			return T > 4.f && Node.IsValid();
		}, [=](float T, float)
		{
			if (!Node.IsValid()) { return; }
			const FVector Mid = (Me()->GetActorLocation() + Node->GetActorLocation()) * 0.5 + FVector(0, 0, 40);
			const double Turn = FMath::DegreesToRadians(-25.0 + T * 7.0);
			Look(Mid + FVector(FMath::Cos(Turn), FMath::Sin(Turn), 0.28) * 430.0, Mid);
			if (T > 0.3f && !Me()->GetProfessions()->IsWorking() && !Node->IsGone()) { Me()->GetProfessions()->StartGather(Node.Get()); }
		});
	}

	static void AddWindows()
	{
		Add(TEXT("professions"), 6.f, [](float T)
		{
			ShowHud(true); OwnView();
			if (GNext == 0)
			{
				GNext = 1;
				UMMOProfessionComponent* Job = Me()->GetProfessions();
				Job->Restore(EMMOProfession::Alchemist, 70, {});
				for (const FName Id : Job->GetRecipes(EMMOProfession::Alchemist)) { const FMMORecipe* R = Job->FindRecipe(Id); for (const FMMOSupply& M : R->Materials) { Job->AddMaterial(M.ItemId, 4); } }
				Me()->TeleportServer(GHome);
			}
			if (T < 2.5f) { return false; }
			Hud()->ToggleProfessions();
			return true;
		}, [](float T, float)
		{
			if (T > 1.2f && !Me()->GetProfessions()->IsWorking()) { Me()->GetProfessions()->StartCraft("healing_potion", 2); }
		}, []() { Hud()->ToggleProfessions(); });
		Add(TEXT("equipment"), 4.f, [](float T)
		{
			ShowHud(true); OwnView();
			if (GNext == 0) { GNext = 1; Dress("Sword", TEXT("sword_t3")); }
			if (T < 2.f) { return false; }
			Hud()->ToggleInventory();
			return true;
		}, [](float, float) {}, []() { Hud()->ToggleInventory(); });
	}

	static void AddRide(const TCHAR* Name, const TCHAR* Kind, FVector Start, double Heading, bool bFly, float Seconds)
	{
		static TWeakObjectPtr<AMMOMount> Mount;
		static FVector From;
		static double Yaw;
		Add(Name, Seconds, [=](float T)
		{
			ShowHud(false);
			if (GNext == 0)
			{
				From = Start; Yaw = Heading;
				if (!bFly) // on the ground: from the square to where the way is free the longest
				{
					From = GHome;
					double Best = 0.0;
					FCollisionQueryParams Params; Params.AddIgnoredActor(Me());
					for (int32 i = 0; i < 36; ++i)
					{
						FHitResult Hit;
						const FVector Eye = GHome + FVector(0, 0, 60);
						const bool bHit = GWorldPtr->SweepSingleByObjectType(Hit, Eye, Eye + FRotator(0, i * 10.0, 0).Vector() * 6000.0, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(100.f), Params);
						const double Free = bHit ? Hit.Distance : 6000.0;
						if (Free > Best) { Best = Free; Yaw = i * 10.0; }
					}
				}
			}
			const FVector At(From.X, From.Y, Ground(From.X, From.Y));
			if (GNext == 0)
			{
				GNext = 1;
				UClass* Class = LoadClass<AMMOMount>(nullptr, *FString::Printf(TEXT("/MMOModule/MMOModule/Mounts/BP_MMOMount_%s.BP_MMOMount_%s_C"), Kind, Kind));
				FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				Mount = GWorldPtr->SpawnActor<AMMOMount>(Class, At + FVector(0, 0, 10), FRotator(0, Yaw, 0), Params);
				Me()->TeleportServer(At + FRotator(0, Yaw, 0).RotateVector(FVector(0, 190, 0)) + FVector(0, 0, 110));
			}
			PC()->SetControlRotation(FRotator(-6, Yaw, 0));
			Look(At + FRotator(0, Yaw, 0).RotateVector(FVector(-600, 350, 260)), At + FVector(0, 0, 120));
			if (T > 2.f && !Me()->GetMount() && FMath::Fmod(T, 1.f) < 0.02f) { Me()->Server_Interact(Mount.Get()); }
			if (T > 5.f && Me()->GetMount() && !Me()->IsClimbing()) { Me()->SetInputButton(EMMOInputButton::Sprint, true); Walk(1.f); return true; }
			return T > 20.f;
		}, [=](float T, float)
		{
			if (bFly) { Me()->SetInputButton(EMMOInputButton::Jump, T < Seconds * 0.7f); }
			const FVector At = Me()->GetActorLocation();
			PC()->SetControlRotation(FRotator(-4, Yaw + (bFly ? T * 6.0 : 0.0), 0));
			Look(At + FRotator(0, Me()->GetActorRotation().Yaw + 205.0 - T * 14.0, 0).RotateVector(FVector(bFly ? 1150 : 640, 0, bFly ? 260 : 130)), At + FVector(0, 0, 40), 65.f);
			if (T > Seconds - 0.05f) { Walk(0.f); Me()->SetInputButton(EMMOInputButton::Sprint, false); Me()->SetInputButton(EMMOInputButton::Jump, false); Me()->Server_Interact(Me()->GetMount()); }
		});
	}

	static void AddDungeon(FName Kind, FName Class, const TCHAR* Set, TArray<int32> Slots, int32 Group, float Seconds)
	{
		Add(*(TEXT("dungeon_") + Kind.ToString()), Seconds, [=](float T)
		{
			ShowHud(true); OwnView();
			AMMODungeonInstance* In = Cast<AMMODungeonInstance>(Me()->GetInstance());
			if (GNext == 0)
			{
				GNext = 1;
				Dress(Class, Set);
				for (TActorIterator<AMMOPortal> It(GWorldPtr.Get()); It; ++It) { if (It->Kind == EMMOPortalKind::Dungeon && It->Target == Kind) { Me()->DashTo(It->GetActorLocation() + It->GetActorForwardVector() * 250.0 + FVector(0, 0, 130)); PC()->SetControlRotation((-It->GetActorForwardVector()).Rotation()); } }
			}
			if (GNext == 1 && T > 3.f && !In && FMath::Fmod(T, 1.f) < 0.02f) { Me()->Server_Interact(Me()->FindInteractable()); }
			if (GNext == 1 && In && In->Groups.Num())
			{
				GNext = 2; GTime = 6.f;
				const FVector At = In->GetActorTransform().TransformPosition(In->Groups[FMath::Min(Group, In->Groups.Num() - 1)].Location);
				Me()->DashTo(At + (In->GetActorLocation() - At).GetSafeNormal2D() * 650.0 + FVector(0, 0, 110));
				PC()->SetControlRotation(FRotator(-10, (At - In->GetActorLocation()).Rotation().Yaw, 0));
			}
			return GNext == 2 && T > 7.5f;
		}, [=](float T, float)
		{
			Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth());
			Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
			AUnitBase* Foe = Cast<AUnitBase>(Me()->GetCurrentTarget());
			if (Foe && (!Foe->Attributes || Foe->Attributes->GetHealth() <= 0.f)) { Foe = nullptr; }
			double Best = Foe ? 0.0 : 1800.0;
			for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It)
			{
				if (It->TeamId != 2 || !It->Attributes || It->Attributes->GetHealth() <= 0.f) { continue; }
				const double Away = FVector::Dist(It->GetActorLocation(), Me()->GetActorLocation());
				if (Away < Best) { Best = Away; Foe = *It; }
			}
			if (!Foe) { return; }
			if (Me()->GetCurrentTarget() != Foe) { Me()->Server_SetTarget(Foe); }
			const FRotator Now = PC()->GetControlRotation();
			PC()->SetControlRotation(FMath::RInterpTo(Now, FRotator(-12.0, (Foe->GetActorLocation() - Me()->GetActorLocation()).Rotation().Yaw, 0.0), 1.f / GFps, 1.6f));
			if (T > 0.4f && Me()->GetGCDRemaining() <= 0.f && !Me()->IsCasting()) { Me()->ActivateAbilitySlot(Slots[GNext++ % Slots.Num()]); }
		});
	}

	static void Build()
	{
		GScenes.Reset();
		AddFlight(TEXT("city"), 6.f, FVector(-2900, -5600, 1700), FVector(-1500, -3900, 900), FVector(0, 600, 350));
		AddFlight(TEXT("guild"), 4.f, FVector(-1025, -1025, 260), FVector(-1500, -1500, 230), FVector(-2700, -2700, -420));
		AddFlight(TEXT("country"), 5.f, FVector(-15600, 8000, 1500), FVector(-13000, 8600, 900), FVector(-7000, 7600, 200));
		AddCreator();
		AddFight("Mage", TEXT("mage_t3"), "Elf", 1, { 0, 1, 2, 3, 4, 5 }, TEXT("Wolf"), 4, 560.0, 11.f, 215.0);
		AddTalents("Mage", TEXT("mage_t3"), 0);
		AddFight("Sword", TEXT("sword_t3"), "Dragonborn", 0, { 0, 1, 2, 3, 4 }, TEXT("Waldschrecken"), 1, 300.0, 9.f, 200.0);
		AddFight("Bow", TEXT("bow_t3"), "Human", 1, { 0, 1, 2, 3, 4 }, TEXT("Wolf"), 4, 700.0, 9.f, 225.0);
		AddTalents("Bow", TEXT("bow_t3"), 1);
		AddFight("Shield", TEXT("shield_t3"), "Dwarf", 0, { 0, 1, 2, 3, 4 }, TEXT("Wolf"), 4, 260.0, 9.f, 205.0);
		AddFight("Dagger", TEXT("dagger_t3"), "Halfling", 1, { 0, 1, 2, 3, 4 }, TEXT("Waldschrecken"), 1, 300.0, 9.f, 195.0);
		AddFight("Healer", TEXT("healer_t3"), "Human", 0, { 0, 1, 2, 3, 4 }, TEXT("Wolf"), 3, 480.0, 9.f, 215.0);
		AddTalents("Healer", TEXT("healer_t3"), 2);
		AddGather(TEXT("herbs"), "herb_sage", EMMOProfession::Alchemist, 70.0, 4.f);
		AddGather(TEXT("ore"), "ore_iron", EMMOProfession::Weaponsmith, 130.0, 5.f);
		AddWindows();
		AddRide(TEXT("horse"), TEXT("Pferd"), FVector(-2400, -900, 0), 40.0, false, 6.f);
		AddRide(TEXT("dragon"), TEXT("Drache"), FVector(-1800, -900, 0), 40.0, true, 8.f);
		AddDungeon("Krypta", "Mage", TEXT("mage_t3"), { 3, 0, 1, 2, 4 }, 1, 8.f);
		AddFlight(TEXT("end"), 6.f, FVector(1500, 1500, 250), FVector(2050, 1870, 560), FVector(0, 0, 120));
	}

	static bool Tick(float Dt)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (Context.World() && Context.World()->IsGameWorld()) { GWorldPtr = Context.World(); } }
		if (!Me() || !Hud() || !Me()->Attributes || (Me()->HasAuthority() && !Me()->GetPersistence()->HasLoaded()) || !InMass(Me())) { return true; }
		GTime += Dt;
		if (GHome.IsZero())
		{
			if (GTime < 4.f) { return true; }
			GHome = FreeSpot();
			GTime = 0.f;
			PC()->ConsoleCommand(TEXT("r.MotionBlur.Amount 0.2"));
			FApp::SetFixedDeltaTime(1.0 / GFps);
			FApp::SetUseFixedTimeStep(true);
			GPictures = UGameViewportClient::OnScreenshotCaptured().AddStatic(&OnPicture);
		}
		if (GAt >= GScenes.Num())
		{
			UGameViewportClient::OnScreenshotCaptured().Remove(GPictures);
			FApp::SetUseFixedTimeStep(false);
			MMOTestRun::End();
			return false;
		}
		FScene& Scene = GScenes[GAt];
		if (!GPlaying)
		{
			if (GTime > 60.f) { MMOTestRun::Check(false, Scene.Name, TEXT("nicht bereit")); ++GAt; GTime = 0.f; GNext = 0; return true; }
			if (!Scene.Ready(GTime)) { return true; }
			GPlaying = true; GTime = 0.f; GNext = 0;
			UE_LOG(LogMMO, Display, TEXT("MMO_SCENE %s"), *Scene.Name);
		}
		Scene.Play(GTime, Dt);
		if (GTime >= Scene.Seconds) { CloseFilm(); if (Scene.Done) { Scene.Done(); } GPlaying = false; ++GAt; GTime = 0.f; GNext = 0; return true; }
		FScreenshotRequest::RequestScreenshot(TEXT("Trailer"), true, false);
		return true;
	}

	static FAutoConsoleCommandWithWorldAndArgs GTrailer(TEXT("MMO.Test.Trailer"), TEXT("Films the scenes for the product page. Arguments: ffmpeg=<exe> out=<folder> [fps=60] [only=<part of a name>]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			FString Only;
			for (const FString& Arg : Args) { FParse::Value(*Arg, TEXT("ffmpeg="), GExe); FParse::Value(*Arg, TEXT("out="), GOut); FParse::Value(*Arg, TEXT("fps="), GFps); FParse::Value(*Arg, TEXT("only="), Only); }
			if (GExe.IsEmpty() || GOut.IsEmpty()) { UE_LOG(LogMMO, Warning, TEXT("MMO.Test.Trailer needs ffmpeg= and out=.")); return; }
			MMOTestRun::Begin();
			GAt = GNext = 0; GTime = 0.f; GHome = FVector::ZeroVector; GPlaying = false;
			Build();
			TArray<FString> Wanted;
			Only.ParseIntoArray(Wanted, TEXT("+"));
			if (Wanted.Num()) { GScenes.RemoveAll([&](const FScene& S) { return !Wanted.ContainsByPredicate([&](const FString& W) { return S.Name.Contains(W); }); }); }
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
		}));
}

#endif
