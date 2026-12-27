// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Economy: wears the sets, learns the professions, picks, fells, mines, makes things and trades at the auction house.
// "sets" only shows the sets of every class. "shots" takes pictures.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "GAS/AttributeSetBase.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Economy/MMOAuctionComponent.h"
#include "Economy/MMOAuctionSubsystem.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "World/MMOItemPickup.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Professions/MMOProfessionComponent.h"
#include "Professions/MMOResourceNode.h"
#include "Progression/MMOProgressionComponent.h"
#include "UI/MMOHUD.h"
#include "Components/WeaponComponent.h"

namespace MMOEconomyTest
{
	using MMOTestRun::Check;

	struct FRun : TSharedFromThis<FRun>
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ACameraActor> Camera;
		TWeakObjectPtr<AMMOResourceNode> Node;
		TArray<TFunction<bool(float, bool)>> Steps;
		TSet<FString> Taken;
		bool bShots = false, bSets = false, bEntered = false;
		int32 Step = 0, Before = 0;
		float Time = 0.f, Waited = 0.f;
		double Angle = 0.0;

		APlayerController* PC() const { return World.IsValid() ? World->GetFirstPlayerController() : nullptr; }
		AMMOPlayerCharacter* Me() const { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
		UMMOProfessionComponent* Job() const { return Me()->GetProfessions(); }
		UMMOInventoryComponent* Bag() const { return Me()->GetInventory(); }
		AMMOHUD* Hud() const { return Cast<AMMOHUD>(PC()->GetHUD()); }

		void Shot(const FString& Name)
		{
			if (!bShots || Taken.Contains(Name)) { return; }
			Taken.Add(Name);
			UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), *Name);
			PC()->ConsoleCommand(TEXT("Shot showui"));
		}

		/** From the front right, looking at the middle of the body; or back to the own camera. */
		void Look(const FVector& At, const FVector& Eye)
		{
			if (!bShots) { return; }
			if (!Camera.IsValid()) { Camera = World->SpawnActor<ACameraActor>(); Camera->GetCameraComponent()->SetFieldOfView(45.f); Camera->GetCameraComponent()->SetConstraintAspectRatio(false); }
			Camera->SetActorLocationAndRotation(Eye, (At - Eye).Rotation());
			PC()->SetViewTarget(Camera.Get());
		}
		void LookAtMe(float Distance = 340.f, float Side = 0.45f)
		{
			const FVector At = Me()->GetActorLocation();
			Look(At - FVector(0, 0, 5), At + Me()->GetActorRotation().RotateVector(FVector(Distance, Distance * Side, 40.0)));
		}
		void OwnView() { if (bShots) { PC()->SetViewTarget(Me()); } }

		void Put(const FVector& Where, const FVector& Facing)
		{
			FHitResult Hit;
			World->LineTraceSingleByObjectType(Hit, Where + FVector(0, 0, 250), Where - FVector(0, 0, 600), FCollisionObjectQueryParams(ECC_WorldStatic));
			const FRotator Turn(0.0, (Facing - Where).Rotation().Yaw, 0.0);
			Me()->TeleportServer((Hit.bBlockingHit ? Hit.ImpactPoint : Where) + FVector(0, 0, Me()->GetSimpleCollisionHalfHeight() + 4.f));
			PC()->SetControlRotation(Turn);
		}
		bool ToPortal(EMMOPortalKind Kind)
		{
			for (TActorIterator<AMMOPortal> It(World.Get()); It; ++It)
			{
				if (It->Kind == Kind) { Put(It->GetActorLocation() + It->GetActorForwardVector() * 230.0, It->GetActorLocation()); return true; }
			}
			return false;
		}
		AMMOResourceNode* FindNode(FName Item) const
		{
			AMMOResourceNode* Best = nullptr;
			for (TActorIterator<AMMOResourceNode> It(World.Get()); It; ++It)
			{
				if (It->ItemId == Item && !It->IsGone() && (!Best || It->GetActorLocation().SizeSquared2D() < Best->GetActorLocation().SizeSquared2D())) { Best = *It; }
			}
			return Best;
		}
		int32 CountBag(FName Id) const { int32 N = 0; for (const FName Each : Bag()->GetBagItemIds()) { N += Each == Id; } return N; }

		bool Wear(FName Set)
		{
			for (int32 i = Bag()->GetBagCount() - 1; i >= 0; --i)
			{
				const TArray<FName> Ids = Bag()->GetBagItemIds();
				if (Ids.IsValidIndex(i) && Bag()->GetItemDef(Ids[i]).SetId == Set) { Bag()->EquipFromBag(i); i = FMath::Min(i, Bag()->GetBagCount()); }
			}
			return Bag()->CountWorn(Set) == 10;
		}

		bool Tick(float Dt)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) // the command may come before the map is there
			{
				if (!World.IsValid() && Context.World() && Context.World()->IsGameWorld() && Context.World()->GetFirstPlayerController()) { World = Context.World(); }
			}
			if (!World.IsValid()) { if ((Waited += Dt) < 90.f) { return true; } Check(false, TEXT("Start"), TEXT("kein Spieler")); MMOTestRun::End(); return false; }
			// The sets are given with the first load, which takes seconds on a busy computer.
			if (!Me() || !Hud() || (Me()->HasAuthority() && !Me()->GetPersistence()->HasLoaded())) { return true; }
			Time += Dt;
			if (Steps.IsEmpty()) { if (Time < 8.f) { return true; } if (bSets) { AddSets(); } else { AddAll(); } Time = 0.f; }
			const bool bFirst = !bEntered;
			bEntered = true;
			if (Steps[Step](Time, bFirst)) { ++Step; Time = 0.f; bEntered = false; }
			if (Step < Steps.Num()) { return true; }
			MMOTestRun::End();
			return false;
		}

		void AddSets()
		{
			static const FName Classes[] = { "Sword", "Shield", "Dagger", "Mage", "Healer", "Bow" };
			for (const FName Class : Classes)
			{
				for (int32 Tier = 1; Tier <= 3; ++Tier)
				{
					const FName Set(*FString::Printf(TEXT("%s_t%d"), *Class.ToString().ToLower(), Tier));
					Steps.Add([this, Class, Set](float T, bool bFirst)
					{
						if (bFirst)
						{
							Me()->GetProgression()->Level = 12;
							Me()->GetClasses()->ChooseClass(Class);
							for (const TCHAR* Piece : { TEXT("helmet"), TEXT("chest"), TEXT("gloves"), TEXT("belt"), TEXT("legs"), TEXT("feet"), TEXT("weapon"), TEXT("necklace"), TEXT("ring1"), TEXT("ring2") })
							{
								const FName Id(*FString::Printf(TEXT("%s_%s"), *Set.ToString(), Piece));
								if (!CountBag(Id)) { Bag()->EquipItemById(Id); }
							}
							Wear(Set);
							Check(Bag()->CountWorn(Set) == 10, FString::Printf(TEXT("Set %s"), *Set.ToString()), FString::Printf(TEXT("%d von 10 angelegt, Bonus %.0f %%"), Bag()->CountWorn(Set), Bag()->GetSetPower() * 100.f));
							if (bShots) { Hud()->bShowHUD = false; }
						}
						LookAtMe(330.f, 0.5f);
						if (T > 1.6f) { Shot(Set.ToString()); }
						return T > (bShots ? 2.1f : 0.3f);
					});
				}
			}
		}

		/** Walks up, works, waits for the end. */
		void AddGather(const FString& Name, FName Item, double Distance, int32 Skill, float MaxSeconds)
		{
			Steps.Add([this, Name, Item, Distance, Skill, MaxSeconds](float T, bool bFirst)
			{
				if (bFirst)
				{
					Node = FindNode(Item);
					if (!Node.IsValid()) { Check(false, Name, TEXT("nirgends zu finden")); return true; }
					Job()->Restore(Job()->GetProfession(), Skill, Job()->GetMaterials());
					Before = Job()->GetMaterialCount(Item);
					const FVector At = Node->GetActorLocation();
					Put(At + FVector(0, -Distance, 0), At);
				}
				if (!Node.IsValid()) { return true; }
				const FVector Mid = (Me()->GetActorLocation() + Node->GetActorLocation()) * 0.5;
				Look(Mid, Mid + FVector(330, -60, 70));
				if (T > 0.5f && T < 0.5f + 0.1f && !Job()->IsWorking() && !Node->IsGone()) { Job()->StartGather(Node.Get()); }
				if (T > 0.5f + 0.74f + 1.2f) { Shot(Name); }
				if (!Node->IsGone() && T < MaxSeconds) { return false; }
				const int32 Got = Job()->GetMaterialCount(Item) - Before;
				Check(Node->IsGone() && Got >= 1 && Got <= 3 && !Job()->IsWorking(), Name, FString::Printf(TEXT("%d Stueck nach %.1f s, Koennen %d"), Got, T, Job()->GetSkill()));
				return true;
			});
		}

		/** Item is empty for potions. */
		void AddCraft(const FString& Name, FName Recipe, int32 Skill)
		{
			Steps.Add([this, Name, Recipe, Skill](float T, bool bFirst)
			{
				const FMMORecipe* R = Job()->FindRecipe(Recipe);
				if (!R) { Check(false, Name, TEXT("Rezept fehlt")); return true; }
				if (bFirst)
				{
					Job()->Restore(Job()->GetProfession(), Skill, {});
					Check(!Job()->StartCraft(Recipe, 1), Name + TEXT(" ohne Material"), TEXT("wird abgelehnt"));
					for (const FMMOSupply& M : R->Materials) { Job()->AddMaterial(M.ItemId, M.Count); }
					Before = R->HealPotions ? Me()->GetWeaponComponent()->GetHealPotions() : CountBag(R->Result);
				}
				LookAtMe(300.f, 0.9f);
				if (T > 0.4f && T < 0.5f && !Job()->IsWorking() && Job()->CanMake(*R)) { Job()->StartCraft(Recipe, 1); }
				if (T > 0.5f + 0.75f + 1.2f) { Shot(Name); }
				if (T < 0.6f || (Job()->IsWorking() && T < 20.f)) { return false; }
				const int32 Got = (R->HealPotions ? Me()->GetWeaponComponent()->GetHealPotions() : CountBag(R->Result)) - Before;
				Check(Got == (R->HealPotions ? R->HealPotions : R->Count) && Job()->GetMaterials().IsEmpty(), Name, FString::Printf(TEXT("%d Stueck nach %.1f s, Koennen %d -> %d, %d Materialien uebrig"), Got, T, Skill, Job()->GetSkill(), Job()->GetMaterials().Num()));
				return true;
			});
		}

		void AddLearn(EMMOProfession Which)
		{
			Steps.Add([this, Which](float T, bool bFirst)
			{
				if (bFirst)
				{
					Put(FVector(-1300, 0, 0), FVector::ZeroVector);
					Job()->Server_Learn(Which);
					Check(Job()->GetProfession() != Which, TEXT("Lernen nur beim Meister"), FString());
					if (!ToPortal(EMMOPortalKind::Trainer)) { Check(false, TEXT("Handwerksmeister"), TEXT("steht nicht in der Karte")); return true; }
				}
				if (T < 0.6f) { return false; }
				const EMMOProfession Had = Job()->GetProfession();
				if (Had != EMMOProfession::None)
				{
					Job()->Server_Learn(Which);
					Check(Job()->GetProfession() == Had, TEXT("Nur ein Beruf"), TEXT("der zweite wird abgelehnt"));
					Job()->Server_Forget();
				}
				Job()->Server_Learn(Which);
				Check(Job()->GetProfession() == Which && Job()->GetSkill() <= 1, FString::Printf(TEXT("Beruf %s"), *MMOProfessions::Name(Which).ToString()), FString::Printf(TEXT("%d Rezepte"), Job()->GetRecipes(Which).Num()));
				return true;
			});
		}

		void AddAll()
		{
			// ---- The sets
			Steps.Add([this](float, bool)
			{
				int32 Own = 0, Others = 0, Wrong = 0, Blank = 0, Rows = 0;
				for (const FName Id : Bag()->GetBagItemIds()) { const FMMOItemDef Item = Bag()->GetItemDef(Id); if (!Item.SetId.IsNone()) { (Bag()->SuitsClass(Item) ? Own : Others)++; } }
				Bag()->ItemTable->ForeachRow<FMMOItemDef>(TEXT("Test"), [&](const FName&, const FMMOItemDef& Item)
				{
					if (Item.SetId.IsNone()) { return; }
					++Rows;
					Wrong += !Bag()->FindSet(Item.SetId) || !Item.bCrafted;
					Blank += !Item.Icon || Item.Parts.IsEmpty() || !Item.Parts[0].Mesh;
				});
				Check(Own == 30 && Others == 0, TEXT("Set-Teile im Beutel"), FString::Printf(TEXT("%d der eigenen Klasse, %d fremde"), Own, Others));
				Check(Rows == 180 && Wrong == 0 && Blank == 0, TEXT("Set-Teile in der Tabelle"), FString::Printf(TEXT("%d, %d ohne Set, %d ohne Bild oder Netz"), Rows, Wrong, Blank));
				int32 Bad = 0, Crafts = 0;
				for (uint8 P = 1; P < uint8(EMMOProfession::Count); ++P)
				{
					for (const FName Id : Job()->GetRecipes(EMMOProfession(P)))
					{
						const FMMORecipe* R = Job()->FindRecipe(Id);
						++Crafts;
						Bad += R->Materials.IsEmpty() || (!R->Result.IsNone() && !Bag()->GetItemDef(R->Result).IsValid());
						for (const FMMOSupply& M : R->Materials) { Bad += !Bag()->GetItemDef(M.ItemId).bMaterial; }
					}
				}
				Check(Crafts >= 150 && Bad == 0, TEXT("Rezepte"), FString::Printf(TEXT("%d, %d fehlerhaft"), Crafts, Bad));
				return true;
			});
			for (int32 Tier = 1; Tier <= 3; ++Tier)
			{
				Steps.Add([this, Tier](float T, bool bFirst)
				{
					if (bFirst)
					{
						const FName Class = Me()->GetClasses()->GetCurrentClass()->Id;
						const FName Set(*FString::Printf(TEXT("%s_t%d"), *Class.ToString().ToLower(), Tier));
						const float Was = Me()->Attributes->GetMaxHealth();
						Wear(Set);
						Check(Bag()->CountWorn(Set) == 10 && Me()->Attributes->GetMaxHealth() > Was && Bag()->GetSetPower() > 0.f, FString::Printf(TEXT("Set %s anlegen"), *Set.ToString()), FString::Printf(TEXT("%d von 10, Leben %.0f -> %.0f, Schaden +%.0f %%"), Bag()->CountWorn(Set), Was, Me()->Attributes->GetMaxHealth(), Bag()->GetSetPower() * 100.f));
					}
					return T > 0.3f;
				});
			}
			Steps.Add([this](float T, bool bFirst) { if (bFirst && bShots) { OwnView(); Hud()->ToggleInventory(); } if (T > 1.5f) { Shot(TEXT("beutel")); } if (T > 2.f) { if (bShots) { Hud()->ToggleInventory(); } return true; } return !bShots; });

			// ---- Alchemy
			AddLearn(EMMOProfession::Alchemist);
			Steps.Add([this](float T, bool bFirst) { if (bFirst && bShots) { OwnView(); Job()->AddMaterial("herb_sage", 6); Job()->AddMaterial("mat_vial", 4); Hud()->ToggleProfessions(); } if (T > 1.5f) { Shot(TEXT("berufe")); } if (T > 2.f) { if (bShots) { Hud()->ToggleProfessions(); } return true; } return !bShots; });
			AddGather(TEXT("Kraut"), "herb_sage", 70.0, 0, 8.f);
			AddCraft(TEXT("Heiltrank"), "healing_potion", 0);
			Steps.Add([this](float T, bool bFirst)
			{
				if (bFirst) { Node = FindNode("herb_moonbloom"); if (Node.IsValid()) { Job()->Restore(Job()->GetProfession(), 0, {}); Put(Node->GetActorLocation() + FVector(0, -70, 0), Node->GetActorLocation()); } }
				if (T < 0.5f) { return false; }
				Check(Node.IsValid() && !Job()->StartGather(Node.Get()), TEXT("Seltenes Kraut"), TEXT("ohne Koennen abgelehnt"));
				Job()->Restore(Job()->GetProfession(), 60, {});
				Check(Node.IsValid() && Job()->StartGather(Node.Get()), TEXT("Seltenes Kraut mit Koennen"), FString());
				Me()->GetWeaponComponent(); // walking away stops it
				Put(Node->GetActorLocation() + FVector(0, -400, 0), Node->GetActorLocation());
				return true;
			});
			Steps.Add([this](float T, bool) { if (T < 0.8f) { return false; } Check(!Job()->IsWorking() && Node.IsValid() && !Node->IsGone(), TEXT("Weglaufen bricht ab"), FString()); return true; });

			// ---- Wood, ore, armor
			AddLearn(EMMOProfession::Armorer);
			Steps.Add([this](float T, bool bFirst)
			{
				// A tree of the scenery, next to the plaza.
				static FTransform Where;
				static int32 Kind;
				if (bFirst)
				{
					Job()->Restore(Job()->GetProfession(), 40, {});
					if (!AMMOResourceNode::FindTree(*World, FVector(3600, -700, 0), 900.f, Where, Kind)) { Check(false, TEXT("Baum"), TEXT("keiner da")); return true; }
					Put(Where.GetLocation() + FVector(-95, 0, 0), Where.GetLocation());
					Node = nullptr;
				}
				const FVector Mid = Where.GetLocation() + FVector(-50, 0, 90);
				Look(Mid + FVector(0, 0, 100), Mid + FVector(-120, -760, 130));
				if (T > 0.5f && !Node.IsValid() && T < 1.f)
				{
					Job()->Server_Fell(Where.GetLocation());
					Node = Job()->GetWork().Node;
				}
				if (!Node.IsValid()) { if (T < 1.f) { return false; } Check(false, TEXT("Baum"), TEXT("laesst sich nicht faellen")); return true; }
				if (T > 0.5f + 0.75f + 1.2f) { Shot(TEXT("faellen")); }
				if (Node->GetFallAngle() > 28.f) { Shot(TEXT("baum_kippt")); }
				if (Node->GetFallAngle() < 80.f && T < 14.f) { return false; }
				Angle = Node->GetFallAngle();
				return T > 9.f;
			});
			Steps.Add([this](float T, bool)
			{
				if (!Node.IsValid()) { return true; }
				if (T > 1.6f) { Shot(TEXT("baum_liegt")); }
				AMMOItemPickup* Wood = nullptr;
				for (TActorIterator<AMMOItemPickup> It(World.Get()); It; ++It) { if (It->ItemId.ToString().StartsWith(TEXT("wood_"))) { Wood = *It; } }
				if ((!Wood && T < 6.f) || T < 2.2f) { return false; }
				const FName Item = Node->ItemId;
				if (Wood) { Put(Wood->GetActorLocation() + FVector(-60, 0, 0), Wood->GetActorLocation()); Wood->Collect(Me()); }
				Check(Wood && Angle > 80.0 && Job()->GetMaterialCount(Item) >= 1, TEXT("Baum faellt"), FString::Printf(TEXT("%.0f Grad, %d x %s aufgehoben"), Angle, Job()->GetMaterialCount(Item), *Item.ToString()));
				return true;
			});
			AddGather(TEXT("Erz"), "ore_iron", 105.0, 0, 10.f);
			AddCraft(TEXT("Schmieden"), "shield_t1_chest", 20);

			// ---- Auction house
			Steps.Add([this](float T, bool bFirst)
			{
				if (bFirst && !ToPortal(EMMOPortalKind::Auction)) { Check(false, TEXT("Auktionshaus"), TEXT("steht nicht in der Karte")); return true; }
				if (T < 0.6f) { return false; }
				UMMOAuctionSubsystem* House = UMMOAuctionSubsystem::Get(World.Get());
				UMMOAuctionComponent* Desk = Me()->GetAuction();
				UWeaponComponent* Wallet = Me()->GetWeaponComponent();
				Job()->AddMaterial("ore_iron", 20);
				const int32 Offers = House->GetBook().Offers.Num(), Ore = Job()->GetMaterialCount("ore_iron");
				const int32 Index = Bag()->GetBagItemIds().IndexOfByKey(FName("shield_t1_chest"));
				Desk->Server_Sell(EMMOAuctionSource::Bag, Index, "shield_t1_chest", 1, 500);
				Desk->Server_Sell(EMMOAuctionSource::Material, INDEX_NONE, "ore_iron", 12, 90);
				Check(House->GetBook().Offers.Num() == Offers + 2 && Job()->GetMaterialCount("ore_iron") == Ore - 12 && CountBag("shield_t1_chest") == 0, TEXT("Einstellen"), FString::Printf(TEXT("%d Angebote"), House->GetBook().Offers.Num()));
				Desk->Server_Sell(EMMOAuctionSource::Material, INDEX_NONE, "ore_iron", 999, 90);
				Desk->Server_Sell(EMMOAuctionSource::Material, INDEX_NONE, "ore_iron", 1, -5);
				Check(House->GetBook().Offers.Num() == Offers + 2, TEXT("Unsinn einstellen"), TEXT("mehr als vorhanden, Preis unter null: abgelehnt"));
				if (House->GetBook().Offers.Num() < Offers + 2) { return true; }
				const FMMOAuction Mine = House->GetBook().Offers.Last(), Armor = House->GetBook().Offers.Last(1);
				const int32 Gold = Wallet->GetGold();
				Desk->Server_Buy(Mine.Id, Mine.Price);
				Check(House->GetBook().Offers.Num() == Offers + 2 && Wallet->GetGold() == Gold, TEXT("Eigenes kaufen"), TEXT("abgelehnt"));
				Desk->Server_Withdraw(Mine.Id);
				Desk->Server_Collect();
				Check(Job()->GetMaterialCount("ore_iron") == Ore, TEXT("Zuruecknehmen"), FString::Printf(TEXT("%d Erz wieder da"), Job()->GetMaterialCount("ore_iron")));
				House->Expire(1000.f);
				Desk->Server_Collect();
				Check(CountBag("shield_t1_chest") == 1 && House->GetBook().Offers.Num() == 0, TEXT("Abgelaufen"), TEXT("Ruestung zurueck"));
				for (const FName Id : { FName("ore_iron"), FName("herb_sage"), FName("wood_ash"), FName("mat_gem") }) { Job()->AddMaterial(Id, 5); Desk->Server_Sell(EMMOAuctionSource::Material, INDEX_NONE, Id, 4, 60); }
				return true;
			});
			Steps.Add([this](float T, bool bFirst) { if (bFirst && bShots) { OwnView(); Hud()->ToggleAuction(); } if (T > 1.5f) { Shot(TEXT("auktion")); } if (T > 2.f) { if (bShots) { Hud()->ToggleAuction(); } return true; } return !bShots; });
		}
	};

	static FAutoConsoleCommandWithWorldAndArgs GEconomy(TEXT("MMO.Test.Economy"), TEXT("Sets, professions, resources and the auction house. Arguments: sets (only show the sets of every class), shots"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			TSharedRef<FRun> Run = MakeShared<FRun>();
			Run->bShots = Args.Contains(TEXT("shots"));
			Run->bSets = Args.Contains(TEXT("sets"));
			MMOTestRun::Begin();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
		}));

	/** Two players on a dedicated server; this runs there. */
	struct FTrade : TSharedFromThis<FTrade>
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AMMOPlayerCharacter> P[2];
		TWeakObjectPtr<AMMOResourceNode> Node;
		int32 Step = 0, Gold = 0;
		float Time = 0.f;

		static void Put(AMMOPlayerCharacter& Who, const FVector& Where) { Who.TeleportServer(Where + FVector(0, 0, 100)); }
		void Next() { ++Step; Time = 0.f; }

		bool Tick(float Dt)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (!World.IsValid() && Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); } }
			if (!World.IsValid()) { return true; }
			if (Step == 0)
			{
				int32 Num = 0;
				for (TActorIterator<AMMOPlayerCharacter> It(World.Get()); It && Num < 2; ++It) { if (It->GetController() && It->GetClasses() && It->GetClasses()->GetCurrentClass()) { P[Num++] = *It; } }
				if (Num < 2) { return true; }
				if ((Time += Dt) > 10.f) { Next(); }
				return true;
			}
			if (!P[0].IsValid() || !P[1].IsValid()) { Check(false, TEXT("Verbindung"), TEXT("ein Spieler ist weg")); MMOTestRun::End(); return false; }
			Time += Dt;
			AMMOPlayerCharacter& A = *P[0];
			AMMOPlayerCharacter& B = *P[1];
			UMMOAuctionSubsystem* House = UMMOAuctionSubsystem::Get(World.Get());
			FText Why;
			switch (Step)
			{
			case 1: // both want the same tree
			{
				FTransform Where;
				int32 Kind = 0;
				if (!AMMOResourceNode::FindTree(*World, FVector(3600, -700, 0), 900.f, Where, Kind)) { Check(false, TEXT("Baum"), TEXT("keiner da")); MMOTestRun::End(); return false; }
				if (Time < Dt * 1.5f)
				{
					for (AMMOPlayerCharacter* Each : { &A, &B }) { Each->GetProfessions()->Learn(EMMOProfession::Armorer); Each->GetProfessions()->Restore(EMMOProfession::Armorer, 60, {}); }
					Put(A, Where.GetLocation() + FVector(-95, 0, 0));
					Put(B, Where.GetLocation() + FVector(0, 100, 0));
				}
				if (Time < 2.f) { return true; }
				A.GetProfessions()->Server_Fell(Where.GetLocation());
				Node = A.GetProfessions()->GetWork().Node;
				if (Node.IsValid()) { B.GetProfessions()->StartGather(Node.Get()); }
				Check(Node.IsValid() && A.GetProfessions()->IsWorking() && !B.GetProfessions()->IsWorking(), TEXT("Nur einer je Baum"), FString());
				if (!Node.IsValid()) { MMOTestRun::End(); return false; }
				Next();
				return true;
			}
			case 2:
			{
				if (Time < 12.f) { return true; }
				AMMOItemPickup* Wood = nullptr;
				for (TActorIterator<AMMOItemPickup> It(World.Get()); It; ++It) { if (It->ItemId == Node->ItemId) { Wood = *It; } }
				if (!Wood) { Check(false, TEXT("Holz"), TEXT("liegt nicht da")); MMOTestRun::End(); return false; }
				Put(A, Wood->GetActorLocation() + FVector(-70, 0, -80));
				Put(B, Wood->GetActorLocation() + FVector(70, 0, -80));
				const bool bStolen = Wood->Collect(&B), bTaken = Wood->Collect(&A);
				Check(!bStolen && bTaken && A.GetProfessions()->GetMaterialCount(Node->ItemId) > 0 && B.GetProfessions()->GetMaterialCount(Node->ItemId) == 0, TEXT("Holz gehoert dem Faeller"), FString::Printf(TEXT("%d Stueck"), A.GetProfessions()->GetMaterialCount(Node->ItemId)));
				for (TActorIterator<AMMOPortal> It(World.Get()); It; ++It)
				{
					if (It->Kind == EMMOPortalKind::Auction) { Put(A, It->GetActorLocation() + It->GetActorForwardVector() * 230.0 + It->GetActorRightVector() * 70.0); Put(B, It->GetActorLocation() + It->GetActorForwardVector() * 230.0 - It->GetActorRightVector() * 70.0); }
				}
				Next();
				return true;
			}
			case 3:
			{
				if (Time < 1.5f) { return true; }
				A.GetProfessions()->AddMaterial("ore_iron", 10);
				B.GetWeaponComponent()->AddGold(1000);
				Gold = B.GetWeaponComponent()->GetGold();
				const int32 GoldA = A.GetWeaponComponent()->GetGold();
				const FName Piece = A.GetInventory()->GetBagItemIds().Last();
				A.GetAuction()->Server_Sell(EMMOAuctionSource::Material, INDEX_NONE, "ore_iron", 7, 200);
				A.GetAuction()->Server_Sell(EMMOAuctionSource::Bag, A.GetInventory()->GetBagCount() - 1, Piece, 1, 5000);
				const TArray<FMMOAuction>& Offers = House->GetBook().Offers;
				Check(Offers.Num() == 2, TEXT("Angebote"), FString::FromInt(Offers.Num()));
				if (Offers.Num() != 2) { MMOTestRun::End(); return false; }
				const FMMOAuction Ore = Offers[0], Dear = Offers[1];
				B.GetAuction()->Server_Buy(Ore.Id, Ore.Price);
				B.GetAuction()->Server_Buy(Ore.Id, Ore.Price);   // twice: only once there
				B.GetAuction()->Server_Buy(Dear.Id, Dear.Price); // too dear
				Check(B.GetProfessions()->GetMaterialCount("ore_iron") == 7 && B.GetWeaponComponent()->GetGold() == Gold - 200 && House->GetBook().Offers.Num() == 1, TEXT("Kaufen"), FString::Printf(TEXT("%d Erz, Gold %d -> %d"), B.GetProfessions()->GetMaterialCount("ore_iron"), Gold, B.GetWeaponComponent()->GetGold()));
				B.GetAuction()->Server_Withdraw(Dear.Id);
				Check(House->GetBook().Offers.Num() == 1, TEXT("Fremdes zuruecknehmen"), TEXT("abgelehnt"));
				A.GetAuction()->Server_Collect();
				Check(A.GetWeaponComponent()->GetGold() == GoldA + 190, TEXT("Erloes"), FString::Printf(TEXT("%d Gold bei 5 %% Gebuehr"), A.GetWeaponComponent()->GetGold() - GoldA));
				A.GetAuction()->Server_Read(EMMOAuctionPage::All, 0);
				B.GetAuction()->Server_Read(EMMOAuctionPage::All, 0);
				A.GetProfessions()->StartGather(nullptr);
				Next();
				return true;
			}
			default:
				if (Time < 6.f) { return true; }
				MMOTestRun::End();
				return false;
			}
		}
	};

	static FAutoConsoleCommand GTrade(TEXT("MMO.Test.Trade"), TEXT("On a dedicated server with two clients: fells a tree together, trades at the auction house."), FConsoleCommandDelegate::CreateLambda([]()
	{
		TSharedRef<FTrade> Run = MakeShared<FTrade>();
		MMOTestRun::Begin();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Run](float Dt) { return Run->Tick(Dt); }));
	}));

	static FAutoConsoleCommand GTradeWatch(TEXT("MMO.Test.TradeWatch"), TEXT("On a client: logs what it sees of MMO.Test.Trade."), FConsoleCommandDelegate::CreateLambda([]()
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				const AMMOPlayerCharacter* Me = World && World->IsGameWorld() && World->GetFirstPlayerController() ? Cast<AMMOPlayerCharacter>(World->GetFirstPlayerController()->GetPawn()) : nullptr;
				if (!Me || !Me->GetProfessions()) { continue; }
				FString Out;
				for (TActorIterator<AMMOPlayerCharacter> It(World); It; ++It) { Out += FString::Printf(TEXT(" %s Arbeit %d"), *It == Me ? TEXT("ich") : TEXT("er"), int32(It->GetProfessions()->GetWork().Kind)); }
				int32 Things = 0;
				for (TActorIterator<AMMOResourceNode> It(World); It; ++It) { if (It->GetFallAngle() > 1.f) { Out += FString::Printf(TEXT(" Baum %.0f Grad"), It->GetFallAngle()); } }
				for (const FMMOSupply& M : Me->GetProfessions()->GetMaterials()) { Out += FString::Printf(TEXT(" %s %d"), *M.ItemId.ToString(), M.Count); ++Things; }
				UE_LOG(LogMMO, Display, TEXT("MMO_TRADE%s, Koennen %d, Angebote %d, Post %d, Beutel %d"), *Out, Me->GetProfessions()->GetSkill(), Me->GetAuction()->GetOffers().Num(), Me->GetAuction()->GetMail().Num(), Me->GetInventory()->GetBagCount());
			}
			return true;
		}), 1.f);
	}));
}

#endif
