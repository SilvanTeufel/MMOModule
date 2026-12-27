// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Threat: whom do mobs run after? One player from afar, two players, taunt, healing, helpers and the way home.
// Also the flask while drinking and the wheel that moves the camera.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Abilities/MMOGameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/MMOCharacterRigComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Components/WeaponComponent.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GAS/AttributeSetBase.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Mass/MassActorBindingComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Spawning/MMOMobSpawner.h"
#include "Spawning/MMOThreatComponent.h"
#include "Status/MMOStatusComponent.h"

namespace MMOThreatTest
{
	struct FStep { FString Name; TFunction<bool()> Run; float Limit; };
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TArray<FStep> GSteps;
	static int32 GStep = 0, GMark = 0;
	static float GTime = 0.f, GValue = 0.f, GClock = 0.f;
	static bool GShots = false;
	static FString GNote;
	static FVector GHome, GWay;
	static TWeakObjectPtr<AUnitBase> GFoe, GFriend, GStranger;
	static TWeakObjectPtr<AMMOPlayerCharacter> GMate;

	static APlayerController* PC() { return GWorldPtr.IsValid() ? GWorldPtr->GetFirstPlayerController() : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static bool InMass(const AUnitBase* U) { return U && U->MassActorBindingComponent && U->MassActorBindingComponent->GetEntityHandle().IsSet(); }
	static UMMOThreatComponent* Anger() { return UMMOThreatComponent::Find(GFoe.Get()); }
	static void Add(const TCHAR* Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }
	static void Hit(AUnitBase* Foe, AMMOPlayerCharacter* By, float Damage) { UMMOGameplayAbility::ApplyEffectDamage(Foe, -Damage, By); }
	static double Far(const AActor* A, const AActor* B) { return A && B ? FVector::Dist2D(A->GetActorLocation(), B->GetActorLocation()) : 1e6; }
	static void Shot(const TCHAR* Name)
	{
		if (!GShots) { return; }
		UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), Name);
		PC()->ConsoleCommand(TEXT("Shot showui"));
	}
	static AUnitBase* Spawn(const TCHAR* Kind, const FVector& At, float Leash = 0.f)
	{
		UClass* Mob = LoadClass<AUnitBase>(nullptr, *FString::Printf(TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_%s.BP_MMOMob_%s_C"), Kind, Kind));
		AUnitBase* Unit = AMMOMobSpawner::SpawnMob(GWorldPtr.Get(), Mob, At + FVector(0, 0, 40), 2, UnitData::Idle, Leash, At);
		return Unit;
	}
	/** It has to live long enough and must not kill anybody. */
	static void Toughen(AUnitBase* Foe)
	{
		Foe->Attributes->SetAttributeMaxHealth(5000.f);
		Foe->Attributes->SetAttributeHealth(5000.f);
		Foe->Attributes->SetAttributeAttackDamage(1.f);
	}
	static void Clean() { for (TWeakObjectPtr<AUnitBase>* One : { &GFoe, &GFriend, &GStranger }) { if (One->IsValid()) { (*One)->Destroy(); } *One = nullptr; } }

	static void Build()
	{
		Add(TEXT("bereit"), 40.f, []()
		{
			if (GTime < 6.f || !Me()->Attributes || !InMass(Me())) { return false; }
			GHome = Me()->GetActorLocation();
			GWay = Me()->GetActorForwardVector().GetSafeNormal2D();
			for (TActorIterator<AMMOMobSpawner> It(GWorldPtr.Get()); It; ++It) { It->SetActorTickEnabled(false); }
			for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It) { if (!It->IsA<AMMOPlayerCharacter>() && It->Attributes) { It->Attributes->SetAttributeHealth(0.f); } }
			const FMMOAppearance& Look = Me()->GetAppearance();
			GNote = FString::Printf(TEXT("Aussehen: Haar %d, Haarfarbe %d, Koerper %d"), Look.Hair, Look.HairColor, Look.Body);
			return true;
		});

		Add(TEXT("von weitem getroffen: kommt angelaufen"), 25.f, []()
		{
			AUnitBase* Foe = GFoe.Get();
			if (GMark == 0) { GFoe = Spawn(TEXT("Wolf"), GHome + GWay * 2600.0); GMark = 1; return false; }
			if (GMark == 1)
			{
				if (!InMass(Foe) || GTime < 2.5f) { return false; }
				Toughen(Foe);
				GValue = Far(Foe, Me());
				Hit(Foe, Me(), 20.f);
				GMark = 2;
				return false;
			}
			GNote = FString::Printf(TEXT("%.0f -> %.0f cm, Aggro %.0f"), GValue, Far(Foe, Me()), Anger() ? Anger()->GetThreat(Me()) : -1.f);
			if (GMark == 2 && Far(Foe, Me()) < 1300.0) { GMark = 3; PC()->SetControlRotation(FRotator(-10.f, (Foe->GetActorLocation() - Me()->GetActorLocation()).Rotation().Yaw, 0.f)); Shot(TEXT("wolf kommt")); }
			const bool bThere = GValue > 1800.f && Far(Foe, Me()) < 260.0 && Anger()->GetVictim() == Me();
			if (bThere && GMark < 4)
			{
				GMark = 4; GClock = GTime;
				Me()->GetRig()->AddCameraDistance(420.f - Me()->GetRig()->ThirdPersonDistance);
				PC()->SetControlRotation(FRotator(-12.f, (Foe->GetActorLocation() - Me()->GetActorLocation()).Rotation().Yaw + 75.f, 0.f));
			}
			if (GMark >= 4 && GMark < 8 && GTime > GClock + 0.6f + 0.35f * (GMark - 4)) { ++GMark; Shot(TEXT("wolf beisst")); }
			return bThere && GMark == 8;
		});

		Add(TEXT("zweiter Spieler"), 15.f, []()
		{
			if (GMark == 0)
			{
				FActorSpawnParameters Params;
				Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				AGameModeBase* Mode = GWorldPtr->GetAuthGameMode();
				APlayerController* Other = GWorldPtr->SpawnActor<APlayerController>(Mode->PlayerControllerClass, FTransform::Identity, Params);
				const FVector Side(-GWay.Y, GWay.X, 0.0);
				GMate = GWorldPtr->SpawnActor<AMMOPlayerCharacter>(Mode->DefaultPawnClass, FTransform(GHome + Side * 900.0), Params);
				if (!Other || !GMate.IsValid()) { return false; }
				GMate->TeamId = Me()->TeamId;
				Other->Possess(GMate.Get());
				GMark = 1;
			}
			return InMass(GMate.Get()) && GMate->Attributes && GMate->Attributes->GetHealth() > 0.f && GTime > 2.f;
		});

		Add(TEXT("etwas mehr Schaden reicht nicht zum Wechsel"), 6.f, []()
		{
			if (GMark == 0) { GMark = 1; Hit(GFoe.Get(), GMate.Get(), Anger()->GetThreat(Me()) * 1.04f); }
			GNote = FString::Printf(TEXT("ich %.0f, Gefaehrte %.0f"), Anger()->GetThreat(Me()), Anger()->GetThreat(GMate.Get()));
			return GTime > 1.5f && Anger()->GetThreat(GMate.Get()) > Anger()->GetThreat(Me()) && Anger()->GetVictim() == Me();
		});

		Add(TEXT("viel mehr Schaden: greift den Gefaehrten an"), 12.f, []()
		{
			if (GMark == 0) { GMark = 1; Hit(GFoe.Get(), GMate.Get(), Anger()->GetThreat(Me()) * 3.f + 50.f); Me()->Server_SetTarget(GFoe.Get()); }
			GNote = FString::Printf(TEXT("ich %.0f, Gefaehrte %.0f, Abstand %.0f, Zeilen im Zielrahmen %d"), Anger()->GetThreat(Me()), Anger()->GetThreat(GMate.Get()), Far(GFoe.Get(), GMate.Get()), Me()->GetTargetThreat().Num());
			const bool bDone = Anger()->GetVictim() == GMate.Get() && Far(GFoe.Get(), GMate.Get()) < 260.0 && Me()->GetTargetThreat().Num() == 2;
			if (bDone && GMark == 1) { GMark = 2; GValue = GTime; Shot(TEXT("aggroliste")); }
			return GMark == 2 && GTime > GValue + 0.5f;
		});

		Add(TEXT("Spott holt ihn zurueck"), 12.f, []()
		{
			if (GMark == 0)
			{
				GMark = 1;
				FMMOStatusApply Taunt; Taunt.Type = EMMOStatus::Taunt; Taunt.Seconds = 3.f;
				UMMOStatusComponent::Apply(GFoe.Get(), Taunt, Me());
			}
			GNote = FString::Printf(TEXT("ich %.0f, Gefaehrte %.0f, Abstand %.0f"), Anger()->GetThreat(Me()), Anger()->GetThreat(GMate.Get()), Far(GFoe.Get(), Me()));
			// Later than the taunt lasts: he stays.
			return GTime > 5.f && Anger()->GetVictim() == Me() && Far(GFoe.Get(), Me()) < 260.0;
		});

		Add(TEXT("Heilen macht wuetend"), 6.f, []()
		{
			if (GMark == 0)
			{
				GMark = 1;
				GValue = Anger()->GetThreat(GMate.Get());
				Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth() * 0.4f);
				UMMOGameplayAbility::ApplyEffectDamage(Me(), 30.f, GMate.Get());
			}
			GNote = FString::Printf(TEXT("Gefaehrte %.0f -> %.0f"), GValue, Anger()->GetThreat(GMate.Get()));
			return Anger()->GetThreat(GMate.Get()) > GValue + 5.f;
		});

		Add(TEXT("Nachbarn helfen, Entfernte nicht"), 25.f, []()
		{
			if (GMark == 0)
			{
				Clean();
				GFoe = Spawn(TEXT("Wolf"), GHome + GWay * 2600.0);
				GFriend = Spawn(TEXT("Wolf"), GHome + GWay * 2900.0);
				GStranger = Spawn(TEXT("Wolf"), GHome + GWay * 4600.0);
				GMark = 1;
				return false;
			}
			if (GMark == 1)
			{
				if (!InMass(GFoe.Get()) || !InMass(GFriend.Get()) || !InMass(GStranger.Get()) || GTime < 2.5f) { return false; }
				Toughen(GFoe.Get()); Toughen(GFriend.Get()); Toughen(GStranger.Get());
				Hit(GFoe.Get(), Me(), 20.f);
				GMark = 2;
				return false;
			}
			const UMMOThreatComponent* Other = UMMOThreatComponent::Find(GStranger.Get());
			GNote = FString::Printf(TEXT("Abstaende %.0f, %.0f und %.0f cm"), Far(GFoe.Get(), Me()), Far(GFriend.Get(), Me()), Far(GStranger.Get(), Me()));
			return Far(GFoe.Get(), Me()) < 350.0 && Far(GFriend.Get(), Me()) < 350.0 && Far(GStranger.Get(), Me()) > 3000.0 && Other && Other->IsEmpty();
		});

		Add(TEXT("zu weit weg gelockt: vergisst und laeuft heim"), 40.f, []()
		{
			const FVector Den = GHome + GWay * 2600.0;
			if (GMark == 0) { Clean(); GFoe = Spawn(TEXT("Wolf"), Den, 900.f); GMark = 1; return false; }
			if (GMark == 1)
			{
				if (!InMass(GFoe.Get()) || GTime < 2.5f) { return false; }
				Toughen(GFoe.Get());
				Hit(GFoe.Get(), Me(), 20.f);
				GMark = 2; GValue = 0.f;
				return false;
			}
			const double Away = FVector::Dist2D(GFoe->GetActorLocation(), Den);
			GValue = FMath::Max(GValue, float(Away));
			GNote = FString::Printf(TEXT("bis %.0f cm weg, jetzt %.0f, Aggro leer %d"), GValue, Away, Anger()->IsEmpty());
			return GValue > 850.f && Anger()->IsEmpty() && Away < 450.0;
		});

		Add(TEXT("Trank: Flasche in der Hand"), 8.f, []()
		{
			UMMOSupplyComponent* Has = Me()->GetSupplies();
			if (GMark == 0)
			{
				Clean();
				if (GMate.IsValid()) { AController* Other = GMate->GetController(); GMate->Destroy(); if (Other) { Other->Destroy(); } }
				PC()->SetControlRotation(FRotator(-8.f, Me()->GetActorRotation().Yaw + 150.f, 0.f));
				Me()->GetRig()->AddCameraDistance(300.f - Me()->GetRig()->ThirdPersonDistance);
				Me()->GetWeaponComponent()->AddHealPotions(1);
				Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth() * 0.4f);
				GMark = 1;
				return false;
			}
			if (GMark == 1) { if (GTime > 1.f) { GMark = 2; GValue = GTime; Me()->ActivateAbilitySlot(UMMOSupplyComponent::FirstSlot); } return false; }
			const UAnimInstance* Anim = Me()->GetMesh()->GetAnimInstance();
			const bool bPlays = Has->DrinkMontage && Anim && Anim->Montage_IsPlaying(Has->DrinkMontage);
			const float Since = GTime - GValue;
			if (GMark == 2 && Since > 0.7f)
			{
				const FVector Head = Me()->GetMesh()->GetBoneLocation(TEXT("head"));
				const double Mouth = Has->GetFlask() ? FVector::Dist(Has->GetFlask()->GetComponentLocation(), Head) : 999.0;
				GNote = FString::Printf(TEXT("spielt %d, Flasche %.0f cm vom Kopf"), bPlays, Mouth);
				if (!bPlays || Mouth > 45.0) { return false; }
				Shot(TEXT("trinken"));
				GMark = 3;
			}
			return GMark == 3 && Since > 2.f && !Has->GetFlask() && !bPlays;
		});

		Add(TEXT("Kamera: weit hinaus und wieder heran"), 8.f, []()
		{
			UMMOCharacterRigComponent* Rig = Me()->GetRig();
			const UMMOCharacterRigComponent* Usual = Me()->GetClass()->GetDefaultObject<AMMOPlayerCharacter>()->GetRig();
			if (GMark == 0) { GMark = 1; for (int32 i = 0; i < 40; ++i) { Rig->ZoomCamera(-1.f); } return false; }
			if (GMark == 1) { if (GTime > 1.f) { GMark = 2; GValue = Rig->ThirdPersonDistance; Shot(TEXT("kamera weit")); } return false; }
			if (GMark == 2) { if (GTime > 1.5f) { GMark = 3; for (int32 i = 0; i < 40; ++i) { Rig->ZoomCamera(1.f); } } return false; }
			GNote = FString::Printf(TEXT("am Anfang %.0f, hinaus %.0f, heran %.0f"), Usual ? Usual->ThirdPersonDistance : 0.f, GValue, Rig->ThirdPersonDistance);
			return Usual && Usual->ThirdPersonDistance >= 700.f && GValue >= 2150.f && Rig->ThirdPersonDistance <= 160.f;
		});
	}

	static bool Tick(float)
	{
		if (!GWorldPtr.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
		if (!Me()) { return true; }
		GTime += GWorldPtr->GetDeltaSeconds();
		// Nobody dies here.
		if (Me()->Attributes && GStep > 0 && Me()->Attributes->GetHealth() < 30.f) { Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth()); }
		const FStep& Step = GSteps[GStep];
		const bool bOk = Step.Run();
		if (!bOk && GTime < Step.Limit) { return true; }
		MMOTestRun::Check(bOk, Step.Name, GNote);
		GTime = 0.f; GMark = 0; GNote.Reset();
		if (++GStep < GSteps.Num()) { return true; }
		Clean();
		MMOTestRun::End();
		return false;
	}

	static FAutoConsoleCommandWithWorldAndArgs GThreat(TEXT("MMO.Test.Threat"), TEXT("Whom mobs run after, the flask while drinking, the camera distance. 'shots' takes pictures."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			MMOTestRun::Begin();
			GShots = Args.Contains(TEXT("shots"));
			GSteps.Reset(); GStep = 0; GTime = 0.f; GMark = 0;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Waited = 0.f](float Dt) mutable
			{
				if (!GSteps.IsEmpty()) { return Tick(Dt); }
				Waited += Dt;
				for (const FWorldContext& Context : GEngine->GetWorldContexts())
				{
					UWorld* World = Context.World();
					if (World && World->IsGameWorld() && World->GetFirstPlayerController() && Cast<AMMOPlayerCharacter>(World->GetFirstPlayerController()->GetPawn())) { GWorldPtr = World; break; }
				}
				if (GWorldPtr.IsValid() && Me()) { Build(); return true; }
				if (Waited < 90.f) { return true; }
				MMOTestRun::Check(false, TEXT("Start"), TEXT("kein Spieler"));
				MMOTestRun::End();
				return false;
			}));
		}));
}

#endif
