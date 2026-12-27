// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Fight: a player of level 1 against each kind of mob with the real numbers, once per weapon ("balance"), and
// whether every attack ability hits: at the edge of its range, without a selected target, and past it ("hits").

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOOrbComponent.h"
#include "Classes/MMOSpells.h"
#include "Components/CapsuleComponent.h"
#include "Containers/Ticker.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "HAL/IConsoleManager.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Mass/MassActorBindingComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Progression/MMOProgressionComponent.h"
#include "Spawning/MMOMobSpawner.h"
#include "Settings/MMOModuleSettings.h"
#include "Status/MMOStatusComponent.h"

namespace MMOFightTest
{
	struct FStep { FString Name; TFunction<bool()> Run; float Limit; };
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TArray<FStep> GSteps;
	static int32 GStep = 0, GMark = 0;
	static float GTime = 0.f, GClock = 0.f, GFull = 0.f, GMine = 0.f, GNext = 0.f, GShield = 0.f;
	static FString GNote;
	static FVector GHome, GWay;
	static TWeakObjectPtr<AUnitBase> GFoe;
	static double GPrepared = 0.0;

	static APlayerController* PC() { return GWorldPtr.IsValid() ? GWorldPtr->GetFirstPlayerController() : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static float Health(const AUnitBase* U) { return U && U->Attributes ? U->Attributes->GetHealth() : 0.f; }
	static int32 Orbs(int32 Slot) { return Me()->GetOrbs()->Num(Me()->GetClasses()->GetCurrentIndex(), Slot); }
	static bool InMass(AUnitBase* U) { return U && U->MassActorBindingComponent && U->MassActorBindingComponent->GetEntityHandle().IsSet(); }
	static void Add(const FString& Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }
	static void Walk(float Forward) { if (IConsoleVariable* Var = IConsoleManager::Get().FindConsoleVariable(TEXT("MMO.Test.CtrlForward"))) { Var->Set(Forward, ECVF_SetByConsole); } }
	static void Look(const FVector& At, float Pitch = -14.f) { PC()->SetControlRotation(FRotator(Pitch, (At - Me()->GetActorLocation()).Rotation().Yaw, 0.f)); }
	static void KillFoe() { if (AUnitBase* Foe = GFoe.Get()) { Foe->Destroy(); } GFoe = nullptr; }
	static void SpawnFoe(const TCHAR* Kind, float Distance)
	{
		KillFoe();
		UClass* Mob = LoadClass<AUnitBase>(nullptr, *FString::Printf(TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_%s.BP_MMOMob_%s_C"), Kind, Kind));
		GFoe = AMMOMobSpawner::SpawnMob(GWorldPtr.Get(), Mob, GHome + GWay * Distance + FVector(0, 0, 40), 2);
	}

	static void AddWeapon(const TCHAR* Name, FName Item)
	{
		Add(FString::Printf(TEXT("%s in der Hand"), Name), 8.f, [Item]()
		{
			Me()->GetProgression()->Level = 10;
			UMMOInventoryComponent* Bag = Me()->GetInventory();
			if (Bag->GetEquippedId(EMMOEquipSlot::Weapon) != Item)
			{
				if (FMath::Fmod(GTime, 0.5f) > 0.05f) { return false; }
				const int32 Index = Bag->GetBagItemIds().IndexOfByKey(Item);
				if (Index != INDEX_NONE) { Bag->Server_EquipFromBag(Index); } else { Bag->AddToBagById(Item); }
				return false;
			}
			Me()->GetProgression()->Level = 1;
			return Me()->GetClasses()->GetCurrentClass() != nullptr;
		});
	}

	/** Plays like a beginner: walks up to it and presses whatever is ready. Neither dodges nor drinks. */
	static void AddFight(const TCHAR* Weapon, const TCHAR* Kind, bool bElite)
	{
		Add(FString::Printf(TEXT("%s gegen %s"), Weapon, Kind), 75.f, [Kind = FString(Kind), bElite]()
		{
			AUnitBase* Foe = GFoe.Get();
			if (GMark == 0)
			{
				// First everything ready, then the foe: he would not wait for it.
				if (Me()->IsMMODead()) { return false; }
				for (int32 i = 0; i < 5; ++i) { if (Me()->GetAbilityCooldownRemaining(i) > 0.f) { return false; } }
				Me()->TeleportServer(GHome);
				SpawnFoe(*Kind, 1300.f);
				GMark = 1;
				return false;
			}
			if (GMark == 1)
			{
				if (!InMass(Foe)) { return false; }
				Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth());
				Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
				Foe->Attributes->SetAttributeHealth(Foe->Attributes->GetMaxHealth()); // something may still have been in the air
				GFull = Health(Foe); GMine = Health(Me()); GShield = Foe->Attributes->GetShield();
				Me()->Server_SetTarget(Foe);
				GMark = 2; GClock = GTime; GNext = 0.f;
				return false;
			}
			const bool bDead = Me()->IsMMODead(), bWon = !Foe || Health(Foe) <= 0.f;
			const float Took = GTime - GClock;
			GNote = FString::Printf(TEXT("%s nach %.1f s, Gegner %.0f von %.0f (+%.0f Schild), ich %.0f von %.0f"), bDead ? TEXT("VERLOREN") : bWon ? TEXT("gewonnen") : TEXT("offen"),
				Took, Health(Foe), GFull, GShield, Health(Me()), GMine);
			if (bDead || bWon)
			{
				Walk(0.f);
				KillFoe();
				const float Left = Health(Me()) / FMath::Max(1.f, GMine);
				return (bWon && !bDead && Took < (bElite ? 45.f : 16.f) && Left > (bElite ? 0.15f : 0.55f)) || (GTime = 1000.f, false);
			}
			Look(Foe->GetActorLocation());
			const float Far = FVector::Dist2D(Foe->GetActorLocation(), Me()->GetActorLocation());
			float Damage, Interval, Range;
			Me()->GetAttackStats(Damage, Interval, Range);
			Walk(Far > Range * 0.7f ? 1.f : 0.f);
			if (GTime > GNext)
			{
				GNext = GTime + 0.25f;
				for (int32 Slot = 0; Slot < 5; ++Slot)
				{
					const FMMOSpell* Spell = Me()->GetSpellInfo(Slot);
					if (!Spell || Me()->GetAbilityCooldownRemaining(Slot) > 0.f || Me()->GetGCDRemaining() > 0.f || Me()->IsCasting() || (Orbs(Slot) == 0 && Me()->Attributes->GetMana() < Spell->ManaCost)) { continue; }
					if (Spell->Orbs > 0 && Orbs(Slot) == 0 && Me()->GetOrbs()->GetCount() > 0) { continue; } // calling up others would waste those that circle
					if (Spell->IsFriendly() && Health(Me()) > 0.6f * GMine) { continue; }
					if (!Spell->IsFriendly() && Far > (Spell->Shape == EMMOSpellShape::AroundCaster ? Spell->Radius : Spell->Range)) { continue; }
					Me()->ActivateAbilitySlot(Slot);
					break;
				}
			}
			return false;
		});
	}

	/** Every mob keeps the values from the settings, whatever the host does to it while its entity comes into being. */
	static void AddValues()
	{
		struct FOne { TWeakObjectPtr<AUnitBase> Unit; float Wanted = 0.f, Damage = 0.f, Lowest = 1e9f; double Since = -1.0; bool bWrong = false; };
		static TArray<FOne> All;
		Add(TEXT("Gegnerwerte halten"), 30.f, []()
		{
			if (GMark == 0)
			{
				All.Reset();
				const TCHAR* Kinds[] = { TEXT("Wolf"), TEXT("Bandit"), TEXT("Waldschrecken") };
				for (int32 i = 0; i < 18; ++i)
				{
					const FString Path = FString::Printf(TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_%s.BP_MMOMob_%s_C"), Kinds[i % 3], Kinds[i % 3]);
					const int32 Level = 1 + i % 4;
					const UMMOModuleSettings& Set = *UMMOModuleSettings::Get();
					const FMMOMobValues* V = Set.MobValues.Find(FSoftClassPath(Path));
					FOne& One = All.AddDefaulted_GetRef();
					// Of the player's own side, so that nobody fights.
					One.Unit = AMMOMobSpawner::SpawnMob(GWorldPtr.Get(), LoadClass<AUnitBase>(nullptr, *Path), GHome + FVector(200.0 * (i % 6) - 500.0, 700.0 + 250.0 * (i / 6), 40.0), Me()->TeamId, UnitData::Idle, 0.f, FVector::ZeroVector, 0.f, Level);
					One.Wanted = V ? V->Health * Set.MobHealthFactor * (1.f + Set.MobHealthPerLevel * (Level - 1)) : 0.f;
					One.Damage = V ? V->Damage * Set.MobDamageFactor * (1.f + Set.MobDamagePerLevel * (Level - 1)) : 0.f;
				}
				GMark = 1;
				return false;
			}
			int32 Known = 0, Wrong = 0;
			for (FOne& One : All)
			{
				AUnitBase* Unit = One.Unit.Get();
				if (!Unit || !InMass(Unit)) { continue; }
				if (One.Since < 0.0) { One.Since = GTime; }
				const UAttributeSetBase& A = *Unit->Attributes;
				if (!One.bWrong && (FMath::Abs(A.GetMaxHealth() - One.Wanted) > 0.5f || A.GetHealth() < One.Wanted - 0.5f || FMath::Abs(A.GetAttackDamage() - One.Damage) > 0.05f || A.GetShield() > 0.f))
				{
					One.bWrong = true;
					UE_LOG(LogMMO, Display, TEXT("Gegnerwert %s %.2f s nach der Entitaet: Leben %.0f/%.0f statt %.0f, Schaden %.1f statt %.1f, Schild %.0f"), *Unit->GetName(), GTime - One.Since, A.GetHealth(), A.GetMaxHealth(), One.Wanted, A.GetAttackDamage(), One.Damage, A.GetShield());
				}
				Wrong += One.bWrong;
				Known += GTime - One.Since > 4.0;
			}
			GNote = FString::Printf(TEXT("%d von %d bekannt, %d falsch"), Known, All.Num(), Wrong);
			if (Known < All.Num()) { return false; }
			for (FOne& One : All) { if (One.Unit.IsValid()) { One.Unit->Destroy(); } }
			return Wrong == 0 || (GTime = 1000.f, false);
		});
	}

	enum class ECase : uint8 { Edge, NoTarget, Above };

	static void AddHit(const TCHAR* Weapon, int32 Slot, ECase Case)
	{
		static const TCHAR* Names[] = { TEXT("am Rand der Reichweite"), TEXT("ohne Ziel in Blickrichtung"), TEXT("ohne Ziel nach oben") };
		Add(FString::Printf(TEXT("%s %d %s"), Weapon, Slot, Names[int32(Case)]), 34.f, [Slot, Case]()
		{
			if (Me()->IsMMODead()) { return false; }
			const FMMOSpell* Spell = Me()->GetSpellInfo(Slot);
			if (!Spell) { GNote = TEXT("gibt es nicht"); return false; }
			GNote = Spell->DisplayName.ToString() + TEXT(": kommt nicht dazu");
			if (Spell->IsFriendly() || Spell->Damage <= 0.f) { GNote = Spell->DisplayName.ToString() + TEXT(": kein Angriff"); return true; }
			AUnitBase* Foe = GFoe.Get();
			if (!Foe || Health(Foe) <= 0.f) { if (!Foe || InMass(Foe)) { SpawnFoe(TEXT("Bandit"), 600.f); } return false; }
			if (!InMass(Foe)) { return false; }
			const float Reach = Spell->Shape == EMMOSpellShape::AroundCaster ? Spell->Radius : Spell->Range;
			if (GMark == 0)
			{
				// Held in place, and stood up exactly where it is wanted.
				Foe->Attributes->SetAttributeMaxHealth(5000.f);
				Foe->Attributes->SetAttributeHealth(5000.f);
				Foe->Attributes->SetAttributeAttackDamage(0.f);
				Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
				Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth());
				if (UMMOStatusComponent* Its = UMMOStatusComponent::Find(Foe)) { Its->Clear(); }
				FMMOStatusApply Root; Root.Type = EMMOStatus::Root; Root.Seconds = 20.f;
				UMMOStatusComponent::Apply(Foe, Root, Me());
				const FVector At = Foe->GetActorLocation();
				// The edge: the body still reaches into the range, its middle does not.
				const double Wanted = Case == ECase::Edge ? FMath::Min<double>(Reach, 2600.0) + 0.6 * Foe->GetSimpleCollisionRadius() : FMath::Min<double>(Reach * 0.6, 1500.0);
				FVector To = At - GWay * Wanted;
				To.Z = Me()->GetActorLocation().Z;
				if (FVector::Dist2D(Me()->GetActorLocation(), To) > 8.0) { if (FMath::Fmod(GTime, 0.3f) < 0.04f) { Me()->TeleportServer(To); } return false; }
				Look(At, Case == ECase::Above ? 45.f : 0.f);
				AActor* Want = Case == ECase::Edge ? Foe : nullptr;
				if (Me()->GetCurrentTarget() != Want) { Me()->Server_SetTarget(Want); return false; }
				if (Me()->GetGCDRemaining() > 0.f || Me()->IsCasting() || Me()->GetAbilityCooldownRemaining(Slot) > 0.f) { return false; }
				if (GTime < 0.6f) { return false; }
				if (Spell->Orbs > 0 && Orbs(Slot) == 0) { Me()->ActivateAbilitySlot(Slot); return false; } // called up first, fired then
				GFull = Health(Foe); GClock = GTime; GMark = 1;
				Me()->ActivateAbilitySlot(Slot);
				return false;
			}
			const float Cast = Spell->Orbs > 0 ? 0.f : Spell->CastTime;
			const float Since = GTime - GClock, Flight = Spell->FlightSpeed > 0.f ? 2600.f / Spell->FlightSpeed : 0.f;
			const float Lost = GFull - Health(Foe);
			const bool bUsed = Spell->Orbs > 0 ? Orbs(Slot) < Spell->Orbs : Me()->GetAbilityCooldownRemaining(Slot) > 0.f;
			GNote = FString::Printf(TEXT("%s (Reichweite %.0f): eingesetzt %d, Schaden %.0f von %.0f"), *Spell->DisplayName.ToString(), Reach, bUsed, Lost, MMOSpells::GetAmount(*Me(), *Spell));
			const bool bHit = Lost > 0.5f * MMOSpells::GetAmount(*Me(), *Spell);
			// Shot into the sky: used all the same, and an arrow does not hit who stands on the ground.
			if (Case == ECase::Above && Since > Cast + 0.2f && bUsed) { return true; }
			if (bHit && Case != ECase::Above) { return true; }
			if (Since > Cast + Spell->HitDelay + Flight + 0.8f) { GTime = 1000.f; }
			return false;
		});
	}

	static bool Tick(float)
	{
		if (!GWorldPtr.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); MMOTestRun::End(); return false; }
		if (!Me()) { return true; }
		GTime += GWorldPtr->GetDeltaSeconds();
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
		static const TPair<const TCHAR*, FName> Weapons[] = { { TEXT("Sword"), "sword_iron" }, { TEXT("Mage"), "staff_oak" }, { TEXT("Bow"), "bow_hunter" }, { TEXT("Gun"), "rifle_steam" },
			{ TEXT("Shield"), "shield_iron" }, { TEXT("Dagger"), "dagger_iron" }, { TEXT("Healer"), "scepter_oak" } };
		auto Has = [&Args](const TCHAR* Word) { return Args.ContainsByPredicate([Word](const FString& A) { return A.Equals(Word, ESearchCase::IgnoreCase); }); };
		Add(TEXT("bereit"), 40.f, []()
		{
			if (GTime < 6.f || !Me()->Attributes || !InMass(Me())) { return false; }
			GHome = Me()->GetActorLocation();
			GWay = Me()->GetActorForwardVector().GetSafeNormal2D();
			for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It) { if (!It->IsA<AMMOPlayerCharacter>() && It->Attributes) { It->Attributes->SetAttributeHealth(0.f); } }
			for (TActorIterator<AMMOMobSpawner> It(GWorldPtr.Get()); It; ++It) { It->SetActorTickEnabled(false); }
			return true;
		});
		if (Has(TEXT("values"))) { AddValues(); }
		for (const auto& Weapon : Weapons)
		{
			if (!Has(Weapon.Key)) { continue; }
			AddWeapon(Weapon.Key, Weapon.Value);
			if (Has(TEXT("balance"))) { AddFight(Weapon.Key, TEXT("Wolf"), false); AddFight(Weapon.Key, TEXT("Bandit"), false); AddFight(Weapon.Key, TEXT("Waldschrecken"), true); }
			if (Has(TEXT("hits"))) { for (int32 Slot = 0; Slot < 5; ++Slot) { AddHit(Weapon.Key, Slot, ECase::Edge); AddHit(Weapon.Key, Slot, ECase::NoTarget); AddHit(Weapon.Key, Slot, ECase::Above); } }
		}
	}

	static FAutoConsoleCommandWithWorldAndArgs GFight(TEXT("MMO.Test.Fight"), TEXT("Arguments: balance and/or hits, and names of classes (Sword, Mage, Bow, Gun, Shield, Dagger, Healer)"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld*)
		{
			MMOTestRun::Begin();
			GSteps.Reset(); GStep = 0; GTime = 0.f; GMark = 0;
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
