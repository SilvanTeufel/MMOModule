// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Features plays the showcase zone like a person would: it steers the local pawn with real input and only
// uses the calls the keys use, so it proves the same things standalone, on a listen server and on a client of a
// dedicated server. One MMO_TEST line per feature, MMO_RUN_DONE at the end.

#include "CoreMinimal.h"
#include "Classes/MMOClassComponent.h"
#include "UI/MMOCastBarWidget.h"
#include "Settings/MMOModuleSettings.h"

#if !UE_BUILD_SHIPPING

#include "Actors/Pickup.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/WeaponComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Mass/MassActorBindingComponent.h"
#include "Mass/MassFragmentTraitsOverrides.h"
#include "Mass/UnitMassTag.h"
#include "MassActorSubsystem.h"
#include "MassEntityManager.h"
#include "MassEntitySubsystem.h"
#include "MassNavigationFragments.h"
#include "MassMovementFragments.h"
#include "MassCommonFragments.h"
#include "NavigationSystem.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Progression/MMOProgressionComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Store/MMOVendor.h"
#include "UI/MMOHUD.h"
#include "Visual/MMOCrowdSubsystem.h"
#include "World/MMOItemPickup.h"
#include "World/MMOMount.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Visual/MMOCrowdBodyComponent.h"
#include "Dungeon/MMODungeon.h"
#include "Spawning/MMOLeashComponent.h"

namespace MMOFeatureTest
{
	struct FStep
	{
		FString Name;
		/** True once it worked. Called every frame until then, or until Limit seconds have passed. */
		TFunction<bool()> Run;
		float Limit = 15.f;
	};

	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TArray<FStep> GSteps;
	static int32 GStep = 0;
	static float GTime = 0.f;       // in this step
	static float GClock = 0.f;
	static FString GNote;
	static bool GShots = false;
	static bool GRunning = false;
	static bool GWithPassenger = false;
	static FVector GLast = FVector::ZeroVector;
	static float GWorstJump = 0.f;
	static float GMark = 0.f;
	static FVector GMarkLocation;
	static TWeakObjectPtr<AUnitBase> GFoe;
	static FVector GAt;

	static APlayerController* PC() { return GWorldPtr.IsValid() ? GWorldPtr->GetFirstPlayerController() : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }

	static void Walk(float Forward)
	{
		if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("MMO.Test.CtrlForward")))
		{
			Var->Set(Forward, ECVF_SetByConsole);
		}
	}

	static void Shot(const TCHAR* Name)
	{
		if (GShots && PC())
		{
			PC()->ConsoleCommand(TEXT("MMO.Test.Bodies"));
			UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), Name);
			PC()->ConsoleCommand(TEXT("Shot showui"));
		}
	}

	/** The interact key is a toggle. True once a second, whatever the frame rate: two presses in a row get on and off again. */
	static bool PressDue()
	{
		static float Last = -10.f;
		if (FMath::Abs(GClock - Last) < 1.f) { return false; }
		Last = GClock;
		return true;
	}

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

	/** Steers towards a point. True on arrival, and then it stands still. */
	static bool GoTo(const FVector& Goal, float Near, bool bSprint = true)
	{
		const FVector To = Goal - Me()->GetActorLocation();
		if (To.Size2D() <= Near)
		{
			Walk(0.f);
			Me()->SetInputButton(EMMOInputButton::Sprint, false);
			return true;
		}
		PC()->SetControlRotation(FRotator(-12.f, To.Rotation().Yaw + Avoid(GClock), 0.f));
		Me()->SetInputButton(EMMOInputButton::Sprint, bSprint);
		Walk(1.f);
		return false;
	}

	static void Look(const AActor* At) { PC()->SetControlRotation(FRotator(-14.f, (At->GetActorLocation() - Me()->GetActorLocation()).Rotation().Yaw, 0.f)); }

	template <class T, class F>
	static T* Nearest(F&& Accept)
	{
		T* Best = nullptr;
		double BestDistance = TNumericLimits<double>::Max();
		for (TActorIterator<T> It(GWorldPtr.Get()); It; ++It)
		{
			const double D = FVector::DistSquared2D(It->GetActorLocation(), Me()->GetActorLocation());
			if (D < BestDistance && Accept(*It)) { Best = *It; BestDistance = D; }
		}
		return Best;
	}

	static AMMOMount* FindMount(const TCHAR* Part) { return Nearest<AMMOMount>([Part](AMMOMount* M) { return M->GetClass()->GetName().Contains(Part); }); }

	static AUnitBase* FindFoe()
	{
		return Nearest<AUnitBase>([](AUnitBase* U)
		{
			return !U->IsA<AMMOPlayerCharacter>() && U->TeamId != Me()->TeamId && U->Attributes && U->Attributes->GetHealth() > 0.f;
		});
	}

	static float Health(const AUnitBase* U) { return U && U->Attributes ? U->Attributes->GetHealth() : 0.f; }

	static void Add(const TCHAR* Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }

	static void AddPickUpAndWear(const TCHAR* Item)
	{
		const FName Id(Item);
		Add(*FString::Printf(TEXT("aufheben %s"), Item), 15.f, [Id]()
		{
			if (Me()->GetInventory()->CountInBag(Id) > 0) { Walk(0.f); return true; }
			AMMOItemPickup* P = Nearest<AMMOItemPickup>([Id](AMMOItemPickup* X) { return X->ItemId == Id; });
			if (!P) { GNote = TEXT("liegt nirgends"); return false; }
			if (GoTo(P->GetActorLocation(), 60.f) && FMath::Fmod(GTime, 0.5f) < 0.03f && Me()->FindInteractable() == P) { Me()->Server_Interact(P); }
			return false;
		});
		Add(*FString::Printf(TEXT("anlegen %s"), Item), 5.f, [Id]()
		{
			UMMOInventoryComponent* Inv = Me()->GetInventory();
			const EMMOEquipSlot Slot = Inv->GetItemDef(Id).Slot;
			const int32 Index = Inv->GetBagItemIds().IndexOfByKey(Id);
			// Still worn from an earlier saved game: off with it first.
			if (GMark <= 0.f && Inv->GetEquippedId(Slot) == Id) { if (PressDue()) { Inv->Server_UnequipSlot(Slot); } return false; }
			if (GMark <= 0.f && Index != INDEX_NONE) { GMark = Me()->Attributes->GetMaxHealth(); Inv->Server_EquipFromBag(Index); }
			GNote = FString::Printf(TEXT("max. Leben %.0f -> %.0f"), GMark, Me()->Attributes->GetMaxHealth());
			return Inv->GetEquippedId(Slot) == Id && Me()->Attributes->GetMaxHealth() > GMark;
		});
	}

	static void AddMountUp(const TCHAR* Part)
	{
		const FString Name(Part);
		Add(*FString::Printf(TEXT("aufsteigen %s"), Part), 20.f, [Name]()
		{
			if (Me()->GetMount()) { Walk(0.f); return true; }
			AMMOMount* M = FindMount(*Name);
			if (!M) { GNote = TEXT("nicht gefunden"); return false; }
			if (GoTo(M->GetActorLocation(), 220.f) && PressDue()) { Me()->Server_Interact(M); }
			return false;
		});
	}

	static void AddDismount()
	{
		Add(TEXT("absteigen"), 5.f, []()
		{
			Walk(0.f);
			if (!Me()->GetMount()) { return Me()->GetVelocity().Size() < 5.f; }
			if (PressDue()) { Me()->Server_Interact(Me()->GetMount()); }
			return false;
		});
	}

	static void AddShot(const TCHAR* Name, float Wait)
	{
		const FString Copy(Name);
		if (GShots) { Add(TEXT(""), Wait + 1.5f, [Copy, Wait]() { if (GMark == 0.f && GTime >= Wait) { GMark = 1.f; Shot(*Copy); } return GTime >= Wait + 0.4f; }); }
	}

	/** The weapon makes the class, and the class the abilities. All weapons used here are in the bag from the start. */
	static void AddScroll();

	static void AddHold(const TCHAR* Item)
	{
		const FName Id(Item);
		Add(*FString::Printf(TEXT("in die Hand: %s"), Item), 6.f, [Id]()
		{
			if (GMark == 0.f && Me()->HasAuthority())
			{
				// Settled when a character is made, and weapons of others are refused.
				GMark = 1.f;
				Me()->GetClasses()->ChooseClass(Id == TEXT("staff_oak") ? TEXT("Mage") : Id == TEXT("scepter_oak") ? TEXT("Healer") : TEXT("Sword"));
			}
			UMMOInventoryComponent* Inv = Me()->GetInventory();
			Walk(0.f);
			if (Inv->GetEquippedId(EMMOEquipSlot::Weapon) == Id) { return GTime > 0.5f; }
			const int32 Index = Inv->GetBagItemIds().IndexOfByKey(Id);
			if (Index != INDEX_NONE && PressDue()) { Inv->Server_EquipFromBag(Index); }
			return false;
		});
	}

	static void WeakenAll(UWorld& World, float Share, float Mana)
	{
		for (TActorIterator<AMMOPlayerCharacter> P(&World); P; ++P)
		{
			if (!P->Attributes) { continue; }
			if (Share >= 0.f) { P->Attributes->SetAttributeHealth(P->Attributes->GetMaxHealth() * Share); }
			if (Mana >= 0.f) { P->Attributes->SetAttributeMana(Mana); }
		}
	}

	/** Leaves the player a share of the health and some points of mana. Asks the server, a value set here would only be a wish. */
	static void Weaken(float Share, float Mana)
	{
		if (GWorldPtr->GetNetMode() == NM_Client) { PC()->ServerExec(FString::Printf(TEXT("MMO.Test.Weaken %.2f %.1f"), Share, Mana)); return; }
		WeakenAll(*GWorldPtr, Share, Mana);
	}

	static void BuildSteps()
	{
		Add(TEXT("Spieler bereit"), 40.f, []() { return Me()->Attributes && Me()->Attributes->GetMaxHealth() > 0.f && Me()->GetVelocity().Size() < 5.f && GTime > 8.f; });
		AddShot(TEXT("start"), 1.f);
		Add(TEXT("laufen"), 6.f, []()
		{
			if (GMark == 0.f) { GMark = 1.f; GMarkLocation = Me()->GetActorLocation(); PC()->ConsoleCommand(TEXT("MMO.Test.Bodies")); }
			PC()->SetControlRotation(FRotator(-10.f, 0.f, 0.f)); Walk(1.f);
			const float Way = FVector::Dist2D(GMarkLocation, Me()->GetActorLocation());
			GNote = FString::Printf(TEXT("%.0f cm in %.1f s"), Way, GTime);
			return Way > 350.f && Way / GTime > 200.f;
		});
		Add(TEXT("Castbar unsichtbar ohne Zauber"), 3.f, []()
		{
			const AMMOHUD* H = Cast<AMMOHUD>(PC()->GetHUD());
			return !FApp::CanEverRender() || (H && H->GetCastBar() && H->GetCastBar()->IsAllHidden());
		});
		Add(TEXT("springen"), 4.f, []()
		{
			Walk(0.f);
			if (GMark == 0.f) { GMark = 1.f; GMarkLocation = Me()->GetActorLocation(); }
			Me()->SetInputButton(EMMOInputButton::Jump, GTime < 0.15f);
			GMark = FMath::Max(GMark, float(Me()->GetActorLocation().Z - GMarkLocation.Z));
			GNote = FString::Printf(TEXT("%.0f cm hoch"), GMark);
			return GMark > 60.f && Me()->GetActorLocation().Z - GMarkLocation.Z < 3.f;
		});
		AddPickUpAndWear(TEXT("helmet_rune"));
		AddPickUpAndWear(TEXT("chest_rune"));
		AddPickUpAndWear(TEXT("gloves_rune"));
		Add(TEXT(""), 1.f, []() { PC()->SetControlRotation(FRotator(-8.f, Me()->GetActorRotation().Yaw + 160.f, 0.f)); return GTime > 0.3f; });
		AddShot(TEXT("ausruestung"), 1.2f);

		AddMountUp(TEXT("Pferd"));
		Add(TEXT("reiten"), 20.f, []()
		{
			AUnitBase* Foe = GFoe.IsValid() && Health(GFoe.Get()) > 0.f ? GFoe.Get() : FindFoe();
			GFoe = Foe;
			const FVector Goal = Foe && GMark >= 1.f ? Foe->GetActorLocation() : FVector(4200.f, -900.f, 0.f);
			if (GMark == 0.f) { GMark = 0.1f; GMarkLocation = Me()->GetActorLocation(); }
			const float Way = FVector::Dist2D(GMarkLocation, Me()->GetActorLocation());
			if (GMark < 1.f && Way > 1200.f) { GMark = 1.f; GNote = FString::Printf(TEXT("%.0f cm/s"), Way / GTime); Shot(TEXT("pferd")); }
			return GoTo(Goal, 1300.f) && GMark >= 1.f;
		});
		Add(TEXT("Ziel waehlen"), 8.f, []()
		{
			GFoe = FindFoe();
			if (!GFoe.IsValid()) { return false; }
			Look(GFoe.Get());
			if (FMath::Fmod(GTime, 0.5f) < 0.03f) { Me()->Server_SetTarget(GFoe.Get()); }
			GNote = GFoe->GetName();
			return Me()->GetCurrentTarget() == GFoe.Get();
		});
		AddShot(TEXT("ziel"), 0.2f);
		Add(TEXT("vom Pferd aus keine Faehigkeit"), 5.f, []()
		{
			if (GMark == 0.f) { GMark = 1.f; Me()->ActivateAbilitySlot(4); }
			GNote = FString::Printf(TEXT("zaubert=%d, beritten=%d"), Me()->IsCasting() ? 1 : 0, Me()->GetMount() ? 1 : 0);
			return GTime > 1.f && !Me()->IsCasting() && Me()->GetMount();
		});
		AddDismount();
		AddHold(TEXT("staff_oak"));
		Add(TEXT("Zauberzeit"), 5.f, []()
		{
			if (GMark == 0.f) { GMark = 1.f; Me()->ActivateAbilitySlot(4); }
			if (GMark == 1.f && Me()->GetCastProgress() > 0.5f) { GMark = 2.f; Shot(TEXT("zauber")); }
			GNote = Me()->GetCastAbilityName().ToString();
			return GMark == 2.f;
		});
		Add(TEXT("Geschoss trifft Ziel"), 30.f, []()
		{
			const AUnitBase* Foe = Cast<AUnitBase>(Me()->GetCurrentTarget());
			if (Foe && GMark == 0.f && !GoTo(Foe->GetActorLocation(), 1500.f)) { return false; } // the nearest one may be out of reach
			if (GMark == 0.f) { GMark = FMath::Max(1.f, Health(Foe)); }
			if (FMath::Fmod(GTime, 1.2f) < 0.03f) { Me()->ActivateAbilitySlot(0); }
			if (GTime > 0.35f && GTime - 0.03f <= 0.35f) { Shot(TEXT("geschoss")); }
			GNote = FString::Printf(TEXT("Leben %.0f -> %.0f, %.0f cm weit"), GMark, Health(Foe), Foe ? FVector::Dist2D(Foe->GetActorLocation(), Me()->GetActorLocation()) : -1.f);
			return Health(Foe) < GMark;
		});
		Add(TEXT("Nahkampf"), 40.f, []()
		{
			AUnitBase* Foe = Cast<AUnitBase>(Me()->GetCurrentTarget());
			if (!Foe || Health(Foe) <= 0.f)
			{
				Foe = FindFoe(); GMark = 0.f;
				if (Foe && FMath::Fmod(GTime, 0.5f) < 0.03f) { Me()->Server_SetTarget(Foe); }
				return false;
			}
			if (!GoTo(Foe->GetActorLocation(), 160.f)) { return false; }
			Look(Foe);
			if (Me()->GetAbilityCooldownRemaining(1) <= 0.f && Me()->GetGCDRemaining() <= 0.f && FMath::Fmod(GTime, 0.3f) < 0.03f) { GMark = Health(Foe); Me()->ActivateAbilitySlot(1); }
			GNote = FString::Printf(TEXT("Leben %.0f -> %.0f"), GMark, Health(Foe));
			if (GMark > 0.f && Health(Foe) < GMark && Me()->GetAbilityCooldownRemaining(1) > 0.f) { Shot(TEXT("nahkampf")); return true; }
			return false;
		});
		Add(TEXT("toeten gibt Erfahrung"), 60.f, []()
		{
			UMMOProgressionComponent* P = Me()->GetProgression();
			const float Total = P->Level * 100000.f + P->CurrentXP;
			// Three of the pack may come along, and dying is a step of its own.
			if (Health(Me()) < 0.5f * Me()->Attributes->GetMaxHealth()) { Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth()); }
			if (GMark == 0.f) { GMark = Total; }
			AUnitBase* Foe = Cast<AUnitBase>(Me()->GetCurrentTarget());
			if (!Foe || Health(Foe) <= 0.f) { Foe = FindFoe(); if (Foe && FMath::Fmod(GTime, 0.5f) < 0.03f) { Me()->Server_SetTarget(Foe); } }
			else if (GoTo(Foe->GetActorLocation(), 160.f))
			{
				Look(Foe);
				if (FMath::Fmod(GTime, 0.4f) < 0.03f) { Me()->ActivateAbilitySlot(int32(GTime * 2.5f) % 3); }
			}
			GNote = FString::Printf(TEXT("Stufe %d, EP %d"), P->Level, P->CurrentXP);
			return Total > GMark;
		});
		if (MMOCrowd::AreMobsBaked())
		{
			Add(TEXT("gefallener Mob bleibt liegen"), 6.f, []()
			{
				Walk(0.f);
				int32 Bodies = 0;
				for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It)
				{
					const UMMOCrowdBodyComponent* Body = It->FindComponentByClass<UMMOCrowdBodyComponent>();
					Bodies += Body && Body->IsDead() ? 1 : 0;
				}
				if (GMark == 0.f && GTime > 0.5f) { GMark = 1.f; Shot(TEXT("mobfaellt")); }
				if (GMark == 1.f && GTime > 1.6f) { GMark = 2.f; Shot(TEXT("mobliegt")); }
				GNote = FString::Printf(TEXT("%d nach %.1f s"), Bodies, GTime);
				return GTime > 1.8f && Bodies > 0;
			});
		}
		if (Me() && Me()->HasAuthority())
		{
			Add(TEXT("sterben: hinfallen und liegen"), 4.f, []()
			{
				Walk(0.f);
				if (GMark == 0.f) { GMark = 1.f; GAt = Me()->GetActorLocation(); Me()->MMO_DebugApplyDamage(5000.f); }
				const float Head = Me()->GetMesh()->GetBoneLocation(TEXT("head")).Z - Me()->GetMesh()->GetComponentLocation().Z;
				GNote = FString::Printf(TEXT("tot=%d, Kopf %.0f cm ueber dem Boden, %.0f cm versetzt"), Me()->IsMMODead(), Head, FVector::Dist(GAt, Me()->GetActorLocation()));
				if (GTime < 2.2f) { return false; }
				Shot(TEXT("tot"));
				return Me()->IsMMODead() && Head < 60.f && FVector::Dist2D(GAt, Me()->GetActorLocation()) < 60.f;
			});
			Add(TEXT("wieder aufstehen"), 6.f, []()
			{
				const float Head = Me()->GetMesh()->GetBoneLocation(TEXT("head")).Z - Me()->GetMesh()->GetComponentLocation().Z;
				GNote = FString::Printf(TEXT("Kopf %.0f cm, %.0f cm entfernt"), Head, FVector::Dist2D(GAt, Me()->GetActorLocation()));
				return !Me()->IsMMODead() && Head > 130.f && FVector::Dist2D(GAt, Me()->GetActorLocation()) > 300.f;
			});
		}
		AddHold(TEXT("scepter_oak"));
		Add(TEXT("heilen"), 12.f, []()
		{
			Walk(0.f);
			if (Me()->IsMMODead()) { GMark = 0.f; return false; }
			if (FMath::Fmod(GTime, 1.f) < 0.03f && !Me()->IsCasting()) { Me()->ActivateAbilitySlot(0); }
			if (Me()->IsCasting()) { GMark = 1.f; }
			return GMark == 1.f && !Me()->IsCasting();
		});

		AddMountUp(TEXT("Drache"));
		Add(TEXT("fliegen"), 10.f, []()
		{
			if (GMark == 0.f) { GMark = 1.f; GMarkLocation = Me()->GetActorLocation(); }
			PC()->SetControlRotation(FRotator(-12.f, 60.f, 0.f)); Walk(1.f);
			Me()->SetInputButton(EMMOInputButton::Jump, true);
			const float Up = Me()->GetActorLocation().Z - GMarkLocation.Z;
			GNote = FString::Printf(TEXT("%.0f cm hoch"), Up);
			if (GMark == 1.f && Up > 700.f) { GMark = 2.f; Shot(TEXT("drache")); }
			return Up > 1000.f;
		});
		Add(TEXT("schweben"), 6.f, []()
		{
			Me()->SetInputButton(EMMOInputButton::Jump, false);
			if (GMark == 0.f && GTime > 1.f) { GMark = 1.f; GMarkLocation = Me()->GetActorLocation(); }
			const float Drift = GMark > 0.f ? FMath::Abs(Me()->GetActorLocation().Z - GMarkLocation.Z) : 0.f;
			GNote = FString::Printf(TEXT("Hoehe aendert sich um %.1f cm"), Drift);
			return GTime > 2.5f && Drift < 5.f;
		});
		Add(TEXT("landen"), 12.f, []()
		{
			Walk(0.f);
			Me()->SetInputButton(EMMOInputButton::Crouch, true);
			if (Me()->GetActorLocation().Z > 200.f) { return false; }
			Me()->SetInputButton(EMMOInputButton::Crouch, false);
			return true;
		});
		AddDismount();

		AddMountUp(TEXT("Buggy"));
		if (GWithPassenger)
		{
			Add(TEXT("Mitfahrer steigt ein"), 25.f, []() { const AMMOMount* M = Me()->GetMount(); return M && M->GetRider(1) != nullptr; });
		}
		Add(TEXT("fahren"), 12.f, []()
		{
			if (GMark == 0.f) { GMark = 0.1f; GMarkLocation = Me()->GetActorLocation(); }
			const float Way = FVector::Dist2D(GMarkLocation, Me()->GetActorLocation());
			if (GMark < 1.f && Way > 1800.f) { GMark = 1.f; GNote = FString::Printf(TEXT("%.0f cm/s"), Way / GTime); Shot(TEXT("buggy")); }
			return GoTo(FVector(300.f, 900.f, 0.f), 150.f) && GMark >= 1.f;
		});
		AddDismount();

		Add(TEXT("Haendler"), 15.f, []() { Walk(0.f); return GoTo(FVector(300.f, 1420.f, 0.f), 60.f) && Me()->GetCurrentVendor() != nullptr; });
		Add(TEXT("kaufen"), 6.f, []()
		{
			UMMOInventoryComponent* Inv = Me()->GetInventory();
			const AMMOVendor* V = Me()->GetCurrentVendor();
			if (!V) { return false; }
			const int32 Gold = Me()->GetWeaponComponent()->GetGold();
			if (GMark == 0.f)
			{
				FName Cheapest; int32 Price = MAX_int32;
				for (const FName Id : V->GetItemsForSale()) { const int32 P = Inv->GetItemDef(Id).Price; if (!Inv->GetItemDef(Id).Consumable.IsValid() && !Inv->GetItemDef(Id).bMaterial && P < Price) { Price = P; Cheapest = Id; } }
				GMark = Inv->GetBagCount() + 1; GMarkLocation.X = Gold; Inv->Server_BuyItem(Cheapest);
			}
			GNote = FString::Printf(TEXT("Gold %.0f -> %d, Tasche %d"), GMarkLocation.X, Gold, Inv->GetBagCount());
			return Inv->GetBagCount() == int32(GMark) && Gold < GMarkLocation.X;
		});
		Add(TEXT("Traenke kaufen"), 5.f, []()
		{
			UWeaponComponent* W = Me()->GetWeaponComponent();
			if (GMark == 0.f) { GMark = 1.f; W->AddHealPotions(-W->GetHealPotions()); W->AddManaPotions(-W->GetManaPotions()); W->AddGold(200); Me()->GetInventory()->Server_BuyPotion(true); Me()->GetInventory()->Server_BuyPotion(false); }
			GNote = FString::Printf(TEXT("%s: Heil %d, Mana %d"), *GetNameSafe(Me()->GetCurrentVendor()), W->GetHealPotions(), W->GetManaPotions());
			return W->GetHealPotions() == 1 && W->GetManaPotions() == 1;
		});
		Add(TEXT("Heiltrank"), 10.f, []()
		{
			// Gold picked up on the way flies after the player and heals on arrival.
			for (TActorIterator<APickup> It(GWorldPtr.Get()); It && GMark == 0.f; ++It) { if (It->FollowTarget && GTime < 5.f) { return false; } }
			if (GMark == 0.f) { GMark = 1.f; GClock = 0.f; Weaken(0.3f, -1.f); return false; }
			if (GMark == 1.f) { if (GClock < 0.7f) { return false; } GMark = 2.f; GMarkLocation.X = Health(Me()); Me()->ActivateAbilitySlot(UMMOSupplyComponent::FirstSlot); return false; }
			FMMOSlotInfo Info; Me()->GetSlotInfo(UMMOSupplyComponent::FirstSlot, Info);
			GNote = FString::Printf(TEXT("Leben %.0f -> %.0f, noch %d, wieder in %.0f s"), GMarkLocation.X, Health(Me()), Info.Count, Me()->GetAbilityCooldownRemaining(UMMOSupplyComponent::FirstSlot));
			return Health(Me()) > GMarkLocation.X * 2.f && Info.Count == 0 && Me()->GetAbilityCooldownRemaining(UMMOSupplyComponent::FirstSlot) > 15.f;
		});
		Add(TEXT("Manatrank wartet auf die Abklingzeit"), 26.f, []()
		{
			const int32 Slot = UMMOSupplyComponent::FirstSlot + 1;
			UWeaponComponent* W = Me()->GetWeaponComponent();
			if (GMark == 0.f) { GMark = 1.f; Me()->GetSupplies()->PotionCooldown = 1.f; Me()->ActivateAbilitySlot(Slot); return false; }
			if (GTime < 1.f && W->GetManaPotions() != 1) { GNote = TEXT("zu frueh getrunken"); GMark = 3.f; }
			if (GMark == 1.f && Me()->GetAbilityCooldownRemaining(Slot) <= 0.f) { GMark = 1.5f; GMarkLocation.X = GTime; Weaken(-1.f, 5.f); return false; }
			if (GMark == 1.5f) { if (GTime - GMarkLocation.X < 0.7) { return false; } GMark = 2.f; Me()->ActivateAbilitySlot(Slot); return false; }
			if (GMark == 2.f) { GNote = FString::Printf(TEXT("Mana %.0f, noch %d"), Me()->Attributes->GetMana(), W->GetManaPotions()); }
			return GMark == 2.f && W->GetManaPotions() == 0 && Me()->Attributes->GetMana() > 0.35f * Me()->Attributes->GetMaxMana();
		});
		Add(TEXT("Teleportrolle kaufen"), 6.f, []()
		{
			const FName Scroll = UMMOModuleSettings::Get()->TeleportScroll;
			UMMOSupplyComponent* Has = Me()->GetSupplies();
			if (GMark == 0.f) { GMark = 1.f; GClock = 0.f; GMarkLocation.X = Has->GetCount(Scroll); Me()->GetWeaponComponent()->AddGold(100); Me()->GetInventory()->Server_BuyItem(Scroll); }
			FMMOSlotInfo Info;
			Me()->GetSlotInfo(Has->FindSlot(Scroll), Info);
			GNote = FString::Printf(TEXT("%.0f -> %d, auf dem Symbol %d, Platz %d"), GMarkLocation.X, Has->GetCount(Scroll), Info.Count, Has->FindSlot(Scroll) - UMMOSupplyComponent::FirstSlot + 1);
			return Has->GetCount(Scroll) == int32(GMarkLocation.X) + 1 && Info.Count == Has->GetCount(Scroll) && Has->FindSlot(Scroll) == UMMOSupplyComponent::FirstSlot + UMMOSupplyComponent::NumPotions;
		});
		AddScroll();
		Add(TEXT("verkaufen"), 5.f, []()
		{
			UMMOInventoryComponent* Inv = Me()->GetInventory();
			if (GMark == 0.f) { GMark = Inv->GetBagCount(); Inv->Server_SellBagItem(Inv->GetBagCount() - 1); }
			return Inv->GetBagCount() < int32(GMark);
		});
		Add(TEXT("Quest annehmen"), 5.f, []()
		{
			const AMMOVendor* V = Me()->GetCurrentVendor();
			if (!V || V->GetQuestsForOffer().Num() == 0) { return false; }
			const FName Id = V->GetQuestsForOffer()[0];
			if (GMark == 0.f) { GMark = 1.f; Me()->GetQuests()->Server_AcceptQuest(Id); }
			GNote = Id.ToString();
			return Me()->GetQuests()->GetActiveQuestsSnapshot().ContainsByPredicate([Id](const FMMOActiveQuest& Q) { return Q.QuestId == Id; });
		});
		if (GShots)
		{
			Add(TEXT(""), 1.f, []() { if (AMMOHUD* H = Cast<AMMOHUD>(PC()->GetHUD())) { H->ToggleInventory(); H->ToggleQuestLog(); } return true; });
			AddShot(TEXT("inventar"), 0.5f);
		}
	}

	/** Reading a teleport scroll: moving interrupts it and keeps the scroll; otherwise it ends at home. */
	static void AddScroll()
	{
		static int32 Had = 0;
		static float Shown = 0.f, Took = 0.f;
		static FVector Back;
		static auto Slot = []() { return Me()->GetSupplies()->FindSlot(UMMOModuleSettings::Get()->TeleportScroll); };
		static auto Count = []() { return Me()->GetSupplies()->GetCount(UMMOModuleSettings::Get()->TeleportScroll); };
		static auto CastBar = []() -> const UMMOCastBarWidget* { const AMMOHUD* H = Cast<AMMOHUD>(PC()->GetHUD()); return H ? H->GetCastBar() : nullptr; };
		Add(TEXT("Teleportrolle: Bewegung bricht ab"), 14.f, []()
		{
			if (GMark == 0.f) { Had = Count(); Back = Me()->GetActorLocation(); Walk(0.f); if (GTime < 5.f) { return false; } GMark = 1.f; GClock = 0.f; Me()->ActivateAbilitySlot(Slot()); return false; } // lost health counts as a fight
			if (GMark == 1.f && GClock > 1.5f) { if (!Me()->IsCasting()) { GNote = TEXT("zaubert nicht"); return false; } GMark = 2.f; GClock = 0.f; Walk(1.f); }
			if (GMark == 2.f && GClock > 0.6f) { Walk(0.f); GMark = 3.f; }
			if (GMark < 3.f || GClock < 0.8f) { return false; }
			GNote = FString::Printf(TEXT("zaubert %d, Rollen %d -> %d"), Me()->IsCasting(), Had, Count());
			return !Me()->IsCasting() && Count() == Had && FVector::Dist2D(Back, Me()->GetActorLocation()) < 600.0;
		});
		Add(TEXT("Teleportrolle: nach Hause"), 16.f, []()
		{
			if (GMark == 0.f) { if (GTime < 1.f) { return false; } GMark = 1.f; GClock = 0.f; Shown = 0.f; Had = Count(); Back = Me()->GetActorLocation(); Me()->ActivateAbilitySlot(Slot()); return false; }
			if (GMark == 1.f)
			{
				const UMMOCastBarWidget* Bar = CastBar();
				if (Me()->IsCasting() && Bar && Bar->IsBarShown()) { Shown = FMath::Max(Shown, Bar->GetShownProgress()); }
				if (GClock > 2.5f && GClock < 2.6f) { Shot(TEXT("teleport")); }
				if (FVector::Dist2D(Back, Me()->GetActorLocation()) < 300.0) { return false; }
				GMark = 2.f; Took = GClock;
			}
			float Near = 1e9f;
			for (TActorIterator<APlayerStart> It(GWorldPtr.Get()); It; ++It) { Near = FMath::Min(Near, float(FVector::Dist2D(It->GetActorLocation(), Me()->GetActorLocation()))); }
			GNote = FString::Printf(TEXT("nach %.1f s, %.0f m weit, %.0f cm vom Startpunkt, Rollen %d -> %d, Castbar bis %.0f %%"), Took, FVector::Dist2D(Back, Me()->GetActorLocation()) / 100.0, Near, Had, Count(), Shown * 100.f);
			return GClock > Took + 0.5f && Near < 300.f && Count() == Had - 1 && Took > 4.f && (Shown > 0.85f || !FApp::CanEverRender());
		});
		Add(TEXT("zurueck zum Haendler"), 60.f, []() { return GoTo(Back, 150.f); });
	}

	/** Fights through all waves and the boss of the nearest dungeon. */
	static void BuildDungeonSteps()
	{
		Add(TEXT("Spieler bereit"), 40.f, []() { return Me()->Attributes && Me()->Attributes->GetMaxHealth() > 0.f && Me()->GetVelocity().Size() < 5.f && GTime > 8.f; });
		AddPickUpAndWear(TEXT("helmet_rune"));
		AddPickUpAndWear(TEXT("chest_rune"));
		AddPickUpAndWear(TEXT("gloves_rune"));
		Add(TEXT("Dungeon startet"), 30.f, []()
		{
			const AMMODungeon* D = Nearest<AMMODungeon>([](AMMODungeon*) { return true; });
			return D && (GoTo(D->GetActorLocation(), 100.f) || D->IsActive()) && D->IsActive();
		});
		Add(TEXT("Dungeon geschafft"), 330.f, []()
		{
			const AMMODungeon* D = Nearest<AMMODungeon>([](AMMODungeon*) { return true; });
			if (GMark == 0.f) { GMark = 1.f; GMarkLocation.X = Me()->GetWeaponComponent()->GetGold(); }
			GNote = FString::Printf(TEXT("Welle %d, Boss %d, Gold %.0f -> %d, Leben %.0f"), D->GetCurrentWave(), D->IsBossPhase(), GMarkLocation.X, Me()->GetWeaponComponent()->GetGold(), Health(Me()));
			if (D->IsBossPhase()) { GMark = 2.f; }
			if (FMath::Floor(GTime / 3.f) != FMath::Floor((GTime - GWorldPtr->GetDeltaSeconds()) / 3.f))
			{
				const AUnitBase* T = Cast<AUnitBase>(Me()->GetCurrentTarget()); const AUnitBase* N = FindFoe();
				UE_LOG(LogMMO, Display, TEXT("MMO_DUNGEON %.0f s %s | tot=%d pos %s Ziel %s %.0f in %.0f cm, naechster %s %.0f in %.0f cm"), GTime, *GNote, Me()->IsMMODead(), *Me()->GetActorLocation().ToCompactString(),
					*GetNameSafe(T), Health(T), T ? T->GetDistanceTo(Me()) : 0.f, *GetNameSafe(N), Health(N), N ? N->GetDistanceTo(Me()) : 0.f);
			}
			if (!D->IsActive()) { Walk(0.f); return GMark == 2.f && Me()->GetWeaponComponent()->GetGold() >= GMarkLocation.X + D->RewardGold; }
			if (Me()->IsCasting()) { Walk(0.f); return false; }
			if (Health(Me()) < 0.4f * Me()->Attributes->GetMaxHealth() && Me()->GetAbilityCooldownRemaining(3) <= 0.f) { Walk(0.f); if (FMath::Fmod(GTime, 0.4f) < 0.03f) { Me()->ActivateAbilitySlot(3); } return false; }
			auto IsHere = [D](const AUnitBase* U) { return U && Health(U) > 0.f && FVector::Dist2D(U->GetActorLocation(), D->GetActorLocation()) < 2200.f; };
			AUnitBase* Foe = Cast<AUnitBase>(Me()->GetCurrentTarget());
			if (!IsHere(Foe))
			{
				Foe = FindFoe();
				if (!IsHere(Foe)) { GoTo(D->GetActorLocation(), 300.f); }
				else if (FMath::Fmod(GTime, 0.5f) < 0.03f) { Me()->Server_SetTarget(Foe); }
			}
			else if (GoTo(Foe->GetActorLocation(), 160.f)) { Look(Foe); if (FMath::Fmod(GTime, 0.4f) < 0.03f) { Me()->ActivateAbilitySlot(int32(GTime * 2.5f) % 3); } }
			return false;
		});
	}

	/** Needs MMO.Test.Kill on the server: afterwards client and server have to agree on the place again. */
	static void BuildDeathSteps()
	{
		Add(TEXT("Spieler bereit"), 40.f, []() { return Me()->Attributes && Me()->Attributes->GetMaxHealth() > 0.f && Me()->GetVelocity().Size() < 5.f && GTime > 8.f; });
		Add(TEXT("sterben"), 40.f, []()
		{
			if (Me()->IsMMODead()) { Walk(0.f); GMarkLocation = Me()->GetActorLocation(); return true; }
			PC()->SetControlRotation(FRotator(-12.f, 180.f, 0.f));
			Walk(1.f);
			return false;
		});
		Add(TEXT("am Startpunkt wiederbelebt"), 10.f, []()
		{
			const FVector At = Me()->GetActorLocation();
			float Gap = 1e6f;
			for (TActorIterator<APlayerStart> It(GWorldPtr.Get()); It; ++It) { Gap = FMath::Min(Gap, float(FVector::Dist2D(It->GetActorLocation(), At))); }
			if (Me()->IsMMODead()) { GMark = GTime; }
			GNote = FString::Printf(TEXT("%.0f cm vom Startpunkt, %.0f cm vom Sterbeort"), Gap, FVector::Dist2D(GMarkLocation, At));
			return !Me()->IsMMODead() && GTime > GMark + 1.f && Gap < 50.f && FVector::Dist2D(GMarkLocation, At) > 500.0;
		});
		AddMountUp(TEXT("Pferd")); // the server only allows this if it sees the player here as well
		AddDismount();
	}

	/** Second client: gets into the buggy once somebody drives it, and rides along. */
	static void BuildPassengerSteps()
	{
		Add(TEXT("Mitfahrer bereit"), 40.f, []() { return Me()->Attributes && Me()->Attributes->GetMaxHealth() > 0.f && GTime > 8.f; });
		Add(TEXT("einsteigen"), 170.f, []()
		{
			AMMOMount* M = FindMount(TEXT("Buggy"));
			if (!M) { return false; }
			if (Me()->IsPassenger()) { Walk(0.f); GMarkLocation = Me()->GetActorLocation(); return true; }
			if (GoTo(M->GetActorLocation(), 260.f) && M->GetRider(0) && PressDue()) { Me()->Server_Interact(M); } // a second press gets off again
			return false;
		});
		Add(TEXT("mitfahren"), 15.f, []()
		{
			const float Way = FVector::Dist2D(GMarkLocation, Me()->GetActorLocation());
			const float Gap = Me()->GetMount() ? FVector::Dist2D(Me()->GetMount()->GetActorLocation(), Me()->GetActorLocation()) : -1.f;
			GNote = FString::Printf(TEXT("%.0f cm weit, %.0f cm neben der Fahrzeugmitte"), Way, Gap);
			return Way > 1200.f && Gap >= 0.f && Gap < 120.f;
		});
		AddDismount();
	}

	/** Standalone, with MMO.Load.Start running: the same crowd as instances and as skeletal meshes. */
	static void BuildCrowdSteps()
	{
		Add(TEXT("Menge ankleiden"), 30.f, []()
		{
			if (GTime < 12.f) { return false; }
			static const TCHAR* Sets[][3] = { { TEXT("helmet_leather"), TEXT("chest_leather"), TEXT("belt_travel") }, { TEXT("helmet_chain"), TEXT("chest_chain"), TEXT("gloves_chain") },
				{ TEXT("helmet_iron"), TEXT("gloves_iron"), TEXT("belt_pouches") }, { TEXT("helmet_rune"), TEXT("chest_rune"), TEXT("gloves_rune") } };
			int32 Num = 0;
			for (TActorIterator<AMMOPlayerCharacter> It(GWorldPtr.Get()); It; ++It)
			{
				if (*It == Me() || !It->GetInventory()) { continue; }
				for (const TCHAR* Item : Sets[Num % 4])
				{
					It->GetInventory()->EquipItemById(Item);
				}
				++Num;
			}
			GNote = FString::Printf(TEXT("%d Spieler"), Num);
			PC()->SetControlRotation(FRotator(-14.f, 0.f, 0.f));
			return Num > 0;
		});
		const bool bNoSkeletons = MMOCrowd::IsWithoutSkeletons();
		for (const int32 Mode : { bNoSkeletons ? 3 : 1, 0 })
		{
			if (bNoSkeletons && Mode == 0) { continue; }
			Add(Mode == 3 ? TEXT("ganz ohne Skeletal Meshes") : Mode == 1 ? TEXT("nahe Skeletal, ferne Instanzen") : TEXT("Skeletal Meshes"), 12.f, [Mode]()
			{
				static int32 Frames = 0;
				static float From = 0.f;
				IConsoleManager::Get().FindConsoleVariable(TEXT("MMO.Crowd.Mode"))->Set(Mode, ECVF_SetByConsole);
				if (GTime < 3.f) { Frames = 0; From = GTime; return false; }
				++Frames;
				const UMMOCrowdSubsystem* Crowd = GWorldPtr->GetSubsystem<UMMOCrowdSubsystem>();
				GNote = FString::Printf(TEXT("%.1f ms je Bild, %d als Instanz"), 1000.f * (GTime - From) / FMath::Max(1, Frames), Crowd ? Crowd->GetNumInstanced() : -1);
				if (GTime >= 8.f && GMark == 0.f) { GMark = 1.f; Shot(TEXT("menge")); }
				return GTime >= 9.f;
			});
		}
	}

	static bool Tick(float Dt)
	{
		if (!GWorldPtr.IsValid()) { GRunning = false; MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
		if (!Me() || !Me()->GetInventory()) { return true; }
		GTime += Dt;
		GClock += Dt;

		// The pawn must never jump on its owner's screen, apart from getting on and off.
		const FVector Here = Me()->GetActorLocation();
		if (GStep > 0 && !GLast.IsZero())
		{
			const float Extra = FVector::Dist2D(Here, GLast) - FMath::Max(700.f, Me()->GetMount() ? Me()->GetMount()->SprintSpeed : 0.f) * (Dt + 0.017f);
			static float LastDead = -10.f; // coming back to life moves the body to the start
			if (Me()->IsMMODead() || GClock < LastDead) { LastDead = GClock; }
			const bool bSwitching = GClock - LastDead < 1.f || GSteps[GStep].Name.Contains(TEXT("steig")) || GSteps[GStep].Name.Contains(TEXT("aufstehen"));
			if (!bSwitching && Extra > 60.f) { UE_LOG(LogMMO, Display, TEXT("MMO_JUMP %.0f cm in '%s' at %.1f s"), Extra, *GSteps[GStep].Name, GClock); }
			if (!bSwitching) { GWorstJump = FMath::Max(GWorstJump, Extra); }
		}
		GLast = Here;

		// Other players must glide too.
		static TMap<TWeakObjectPtr<AMMOPlayerCharacter>, FVector> Seen;
		for (TActorIterator<AMMOPlayerCharacter> It(GWorldPtr.Get()); It; ++It)
		{
			if (*It == Me()) { continue; }
			const FVector Now = It->GetActorLocation();
			if (const FVector* Old = Seen.Find(*It); Old && FVector::Dist2D(*Old, Now) > 250.f)
			{
				UE_LOG(LogMMO, Display, TEXT("MMO_REMOTE_JUMP %.0f cm, dt %.3f, %s, mounted=%d, own mount=%d, %.0f cm away"), FVector::Dist2D(*Old, Now), Dt, *It->GetName(),
					It->GetMount() != nullptr, Me()->GetMount() != nullptr, FVector::Dist2D(Now, Here));
			}
			Seen.Add(*It, Now);
		}

		FStep& Step = GSteps[GStep];
		const bool bOk = Step.Run();
		if (!bOk && GTime < Step.Limit) { return true; }

		if (!Step.Name.IsEmpty())
		{
			MMOTestRun::Check(bOk, Step.Name, FString::Printf(TEXT("%.1f s, %s, pos %s"), GTime, *GNote, *Here.ToCompactString()));
		}
		GTime = GMark = 0.f;
		GNote.Reset();
		Walk(0.f);
		for (EMMOInputButton B : { EMMOInputButton::Jump, EMMOInputButton::Crouch, EMMOInputButton::Sprint }) { Me()->SetInputButton(B, false); }
		if (++GStep < GSteps.Num()) { return true; }

		MMOTestRun::End(FString::Printf(TEXT("worst jump=%.0f cm, %.0f s"), FMath::Max(0.f, GWorstJump), GClock));
		GRunning = false;
		return false;
	}

	static void Start(const TArray<FString>& Args, UWorld* World, bool bPassenger, bool bCrowd = false)
	{
		if (GRunning || !World) { return; }
		GRunning = true;
		MMOTestRun::Begin();
		GWorldPtr = World;
		GShots = Args.Contains(TEXT("shots"));
		GWithPassenger = Args.Contains(TEXT("passenger"));
		GSteps.Reset();
		GStep = 0;
		GTime = GClock = GWorstJump = GMark = 0.f;
		GLast = FVector::ZeroVector;
		if (bCrowd) { GShots = true; BuildCrowdSteps(); } else if (bPassenger) { BuildPassengerSteps(); } else if (Args.Contains(TEXT("dungeon"))) { BuildDungeonSteps(); } else if (Args.Contains(TEXT("death"))) { BuildDeathSteps(); } else { BuildSteps(); }
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float Dt)
		{
			// A client starts in an empty world and travels; follow it.
			if (!GWorldPtr.IsValid() || !GWorldPtr->GetFirstPlayerController())
			{
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					if (Context.World() && Context.World()->IsGameWorld()) { GWorldPtr = Context.World(); }
				}
				if (!GWorldPtr.IsValid()) { return true; }
			}
			return Tick(Dt);
		}));
	}

	/** Only the server can take health and mana away for good. */
	static FAutoConsoleCommandWithWorldAndArgs GWeaken(TEXT("MMO.Test.Weaken"), TEXT("Server: share of health and points of mana every player is left with; negative = as it is."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			if (Args.Num() < 2 || !World || World->GetNetMode() == NM_Client) { return; }
			WeakenAll(*World, FCString::Atof(*Args[0]), FCString::Atof(*Args[1]));
		}));

	/** What does the server think of the players' health, and who stands next to them? */
	static FAutoConsoleCommandWithWorld GVitals(TEXT("MMO.Test.Vitals"), TEXT("Server: logs every player's health, position and nearby foes once a second."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak = TWeakObjectPtr<UWorld>(World)](float)
			{
				if (!Weak.IsValid()) { return false; }
				for (TActorIterator<AMMOPlayerCharacter> P(Weak.Get()); P; ++P)
				{
					FString Near;
					for (TActorIterator<AUnitBase> U(Weak.Get()); U; ++U)
					{
						const float D = U->GetDistanceTo(*P);
						if (*U != *P && U->TeamId != P->TeamId && D < 1500.f) { Near += FString::Printf(TEXT(" %s %.0f@%.0f"), *U->GetName(), Health(*U), D); }
					}
					UE_LOG(LogMMO, Display, TEXT("MMO_VITALS %s dead=%d %.0f/%.0f at %s:%s"), *P->GetName(), P->IsMMODead(), Health(*P), P->Attributes ? P->Attributes->GetMaxHealth() : 0.f, *P->GetActorLocation().ToCompactString(), *Near);
				}
				return true;
			}), 1.f);
		}));

	/** Farthest any spawner mob strays from home, once every five seconds. */
	static FAutoConsoleCommandWithWorldAndArgs GKill(TEXT("MMO.Test.Kill"), TEXT("Server: kills every player once, the given seconds after it moved for the first time."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const float Delay = Args.Num() ? FCString::Atof(*Args[0]) : 5.f;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Delay, WeakWorld = TWeakObjectPtr<UWorld>(World), Since = TMap<TWeakObjectPtr<AMMOPlayerCharacter>, double>()](float) mutable
		{
			if (!WeakWorld.IsValid()) { return false; }
			const double Now = WeakWorld->GetTimeSeconds();
			for (TActorIterator<AMMOPlayerCharacter> It(WeakWorld.Get()); It; ++It)
			{
				double* Start = Since.Find(*It);
				if (!Start) { if (It->Attributes && It->GetVelocity().Size2D() > 100.0) { Since.Add(*It, Now); } }
				else if (*Start > 0.0 && Now - *Start > Delay) { *Start = -1.0; It->Attributes->SetAttributeHealth(0.f); }
			}
			return true;
		}));
	}));
	static FAutoConsoleCommandWithWorld GStray(TEXT("MMO.Test.Stray"), TEXT("Server: logs how far mobs are from home."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak = TWeakObjectPtr<UWorld>(World)](float)
			{
				if (!Weak.IsValid()) { return false; }
				float Far = 0.f; int32 Mobs = 0, Returning = 0; const AUnitBase* Who = nullptr;
				if (const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Weak.Get()))
				{
					FString Row; FNavLocation Hit; int32 Have = 0;
					for (int32 X = -11; X <= 11; ++X)
					{
						const bool b = Nav->ProjectPointToNavigation(FVector(X * 1000.f + 50.f, 850.f, 50.f), Hit, FVector(150.f, 150.f, 500.f));
						Row += b ? TEXT("#") : TEXT("."); Have += b;
					}
					UE_LOG(LogMMO, Display, TEXT("MMO_NAV %s %d of 23, builds remaining %d"), *Row, Have, Nav->GetNumRemainingBuildTasks());
				}
				for (TActorIterator<AUnitBase> U(Weak.Get()); U; ++U)
				{
					const UMMOLeashComponent* L = U->FindComponentByClass<UMMOLeashComponent>();
					if (!L || Health(*U) <= 0.f) { continue; }
					++Mobs; Returning += L->IsReturning();
					const float D = FVector::Dist2D(U->GetActorLocation(), L->Home);
					if (D > Far) { Far = D; Who = *U; }
					if (D > 900.f)
					{
						FMassEntityManager& EM = Weak->GetSubsystem<UMassEntitySubsystem>()->GetMutableEntityManager();
						const FMassEntityHandle E = U->MassActorBindingComponent->GetEntityHandle();
						if (!EM.IsEntityActive(E)) { continue; }
						const FMassAITargetFragment* T = EM.GetFragmentDataPtr<FMassAITargetFragment>(E);
						const FMassMoveTargetFragment* M = EM.GetFragmentDataPtr<FMassMoveTargetFragment>(E);
						const FMassAIStateFragment* A = EM.GetFragmentDataPtr<FMassAIStateFragment>(E);
						const FMassActorFragment* TA = T && EM.IsEntityActive(T->TargetEntity) ? EM.GetFragmentDataPtr<FMassActorFragment>(T->TargetEntity) : nullptr;
						FString Tags;
						const auto& Has = EM.GetArchetypeComposition(EM.GetArchetypeForEntity(E)).GetTags();
						if (Has.Contains<FMassStateRunTag>()) { Tags += TEXT(" Run"); } if (Has.Contains<FMassStateChaseTag>()) { Tags += TEXT(" Chase"); } if (Has.Contains<FMassStateDetectTag>()) { Tags += TEXT(" Detect"); }
						if (Has.Contains<FMassStateIdleTag>()) { Tags += TEXT(" Idle"); } if (Has.Contains<FMassStateAttackTag>()) { Tags += TEXT(" Attack"); } if (Has.Contains<FMassStatePauseTag>()) { Tags += TEXT(" Pause"); }
						const FMassVelocityFragment* V = EM.GetFragmentDataPtr<FMassVelocityFragment>(E);
						const FMassDesiredMovementFragment* DM = EM.GetFragmentDataPtr<FMassDesiredMovementFragment>(E);
						const FMassForceFragment* F = EM.GetFragmentDataPtr<FMassForceFragment>(E);
						const FTransformFragment* X = EM.GetFragmentDataPtr<FTransformFragment>(E);
						const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Weak.Get());
						FNavLocation Hit;
						const bool bHere = Nav && Nav->ProjectPointToNavigation(U->GetActorLocation(), Hit, FVector(100.f, 100.f, 500.f));
						const bool bHome = Nav && Nav->ProjectPointToNavigation(L->Home, Hit, FVector(100.f, 100.f, 500.f));
						Tags += FString::Printf(TEXT(" | velocity %s desired %s force %s mass at %s, nav here %d home %d, attached to %s, CMC %s mode %d"), V ? *V->Value.ToCompactString() : TEXT("-"), DM ? *DM->DesiredVelocity.ToCompactString() : TEXT("-"), F ? *F->Value.ToCompactString() : TEXT("-"),
							X ? *X->GetTransform().GetLocation().ToCompactString() : TEXT("-"), bHere, bHome, *GetNameSafe(U->GetAttachParentActor()), *U->GetVelocity().ToCompactString(), U->GetCharacterMovement() ? int32(U->GetCharacterMovement()->MovementMode) : -1);
						UE_LOG(LogMMO, Display, TEXT("MMO_AWAY %s %.0f cm at %s, target %s valid %d focused %d last %s, goes to %s speed %.0f, stored %s, bonus %.0f, placeholder %s, returning %d%s"), *U->GetName(), D, *U->GetActorLocation().ToCompactString(),
							*GetNameSafe(TA ? TA->Get() : nullptr), T && T->bHasValidTarget, T && T->IsFocusedOnTarget, T ? *T->LastKnownLocation.ToCompactString() : TEXT(""), M ? *M->Center.ToCompactString() : TEXT(""), M ? M->DesiredSpeed.Get() : 0.f,
							A ? *A->StoredLocation.ToCompactString() : TEXT(""), A ? A->DetectionBonusRadius : 0.f, A ? *A->PlaceholderSignal.ToString() : TEXT(""), L->IsReturning(), *Tags);
					}
				}
				UE_LOG(LogMMO, Display, TEXT("MMO_STRAY %d mobs, %d returning, farthest %.0f cm (%s, state %d, speed %.0f, run speed %.0f, sight %.0f, ability %s, moves while attacking %d)"), Mobs, Returning, Far, *GetNameSafe(Who),
					Who ? int32(Who->GetUnitState()) : -1, Who ? Who->GetVelocity().Size2D() : 0.f, Who ? Who->Attributes->GetRunSpeed() : 0.f, Who && Who->MassActorBindingComponent ? Who->MassActorBindingComponent->SightRadius : 0.f,
					Who ? *GetNameSafe(Who->CurrentSnapshot.AbilityClass) : TEXT(""), Who && Who->MassActorBindingComponent && Who->MassActorBindingComponent->CanMoveWhileAttacking);
				return true;
			}), 1.f);
		}));

	/** Why is a body not on screen? */
	static FAutoConsoleCommandWithWorld GBodies(TEXT("MMO.Test.Bodies"), TEXT("Logs what each unit's skeletal mesh looks like to the renderer."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			for (TActorIterator<AUnitBase> It(World); It; ++It)
			{
				const USkeletalMeshComponent* M = It->GetMesh();
				if (!M) { continue; }
				UE_LOG(LogMMO, Display, TEXT("MMO_BODY %s asset=%s visible=%d hiddenInGame=%d actorHidden=%d proxy=%d registered=%d ownerNoSee=%d scale=%s at %s actor %s onViewport=%d skm=%d init=%d fog=%d visEnemy=%d myTeam=%d invis=%d team=%d role=%d entity=%d"),
					*It->GetName(), *GetNameSafe(M->GetSkeletalMeshAsset()), M->IsVisible(), M->bHiddenInGame, It->IsHidden(), M->GetSceneProxy() != nullptr, M->IsRegistered(), M->bOwnerNoSee,
					*M->GetComponentScale().ToCompactString(), *M->GetComponentLocation().ToCompactString(), *It->GetActorLocation().ToCompactString(), It->IsOnViewport, It->bUseSkeletalMovement,
					It->IsInitialized, It->EnableFog, It->IsVisibleEnemy, It->IsMyTeam, It->bIsInvisible, It->TeamId, int32(It->GetLocalRole()),
					It->MassActorBindingComponent && It->MassActorBindingComponent->GetEntityHandle().IsSet());
			}
		}));

	/** MMO.Test.Features changes the class and empties the potions itself; as a client it may not, so the server does it here. */
	static FAutoConsoleCommandWithWorld GServe(TEXT("MMO.Test.Serve"), TEXT("Server: makes players mages without potions, and healers after their first kill, as MMO.Test.Features on a client needs it."),
		FConsoleCommandWithWorldDelegate::CreateLambda([](UWorld* World)
		{
			// 0 new, 1 mage, 2 healer
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Weak = TWeakObjectPtr<UWorld>(World), Steps = TMap<TWeakObjectPtr<AMMOPlayerCharacter>, int32>()](float) mutable
			{
				if (!Weak.IsValid()) { return false; }
				for (TActorIterator<AMMOPlayerCharacter> P(Weak.Get()); P; ++P)
				{
					int32& Step = Steps.FindOrAdd(*P);
					if (Step == 0 && P->GetVelocity().Size2D() > 100.0) // everything saved is in place by then
					{
						Step = 1;
						P->GetClasses()->ChooseClass(TEXT("Mage"));
						UWeaponComponent* W = P->GetWeaponComponent();
						W->AddHealPotions(-W->GetHealPotions());
						W->AddManaPotions(-W->GetManaPotions());
					}
					else if (Step == 1 && P->GetProgression()->CurrentXP > 0) { Step = 2; P->GetClasses()->ChooseClass(TEXT("Healer")); }
				}
				return true;
			}), 0.25f);
		}));

	static FAutoConsoleCommandWithWorldAndArgs GFeatures(TEXT("MMO.Test.Features"),
		TEXT("Plays through the showcase zone and logs MMO_TEST PASS/FAIL. Arguments: 'shots' takes screenshots, 'passenger' waits for a second client in the buggy, 'dungeon' plays the dungeon instead, 'death' waits to be killed by MMO.Test.Kill on the server."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { Start(Args, World, false); }));
	static FAutoConsoleCommandWithWorldAndArgs GCrowd(TEXT("MMO.Test.Crowd"),
		TEXT("After MMO.Load.Start in a standalone game: dresses the crowd, then shows and times it as instances and as skeletal meshes."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { Start(Args, World, false, true); }));
	static FAutoConsoleCommandWithWorldAndArgs GPassenger(TEXT("MMO.Test.Passenger"),
		TEXT("For a second client: rides along in the buggy while the first runs MMO.Test.Features."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { Start(Args, World, true); }));
}

#endif // !UE_BUILD_SHIPPING
