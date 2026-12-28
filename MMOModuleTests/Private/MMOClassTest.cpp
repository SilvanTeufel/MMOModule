// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Classes takes one weapon after the other into the hands and uses every ability and every buff of the class
// it makes, with the calls the keys use, on two mobs that are held in front of the player. It checks what the data of
// the spell promises: damage, healing, statuses, movement. Standalone or on the server.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Abilities/MMOGameplayAbility.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOOrbComponent.h"
#include "Classes/MMOSpells.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "UObject/UObjectIterator.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Input/MMOControls.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Mass/MassActorBindingComponent.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Progression/MMOProgressionComponent.h"
#include "Spawning/MMOMobSpawner.h"
#include "Status/MMOStatusComponent.h"
#include "Controller/MMOPlayerController.h"

namespace MMOClassTest
{
	struct FStep { FString Name; TFunction<bool()> Run; float Limit; };
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TArray<FStep> GSteps;
	static int32 GStep = 0, GMark = 0;
	static float GTime = 0.f, GClock = 0.f, GBefore = 0.f, GBefore2 = 0.f;
	static FString GNote;
	static bool GShots = false;
	static FVector GHome, GFrom;
	static float GLast = 0.f;
	static TWeakObjectPtr<AUnitBase> GFoes[2];
	static uint32 GSeen = 0, GSeenSelf = 0;
	static bool GHurt = false, GHealed = false, GMoved = false;

	static APlayerController* PC() { return GWorldPtr.IsValid() ? GWorldPtr->GetFirstPlayerController() : nullptr; }
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static FString GCourse; // of the own health while a healing spell works
	static float Health(const AUnitBase* U) { return U && U->Attributes ? U->Attributes->GetHealth() : 0.f; }
	static void Add(const FString& Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }
	static void Shot(const FString& Name)
	{
		if (GShots) { UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), *Name); PC()->ConsoleCommand(TEXT("Shot showui")); }
	}

	static uint32 StatusesOf(const AActor* Unit)
	{
		uint32 Bits = 0;
		if (const UMMOStatusComponent* Status = UMMOStatusComponent::Find(Unit))
		{
			for (int32 i = 0; i < int32(EMMOStatus::Count); ++i) { Bits |= Status->Has(EMMOStatus(i)) ? 1u << i : 0u; }
		}
		return Bits;
	}

	static uint32 Wanted(const TArray<FMMOStatusApply>& List)
	{
		uint32 Bits = 0;
		for (const FMMOStatusApply& S : List) { Bits |= 1u << int32(S.Type); }
		return Bits;
	}

	static FString Names(uint32 Bits)
	{
		FString Out;
		for (int32 i = 0; i < int32(EMMOStatus::Count); ++i) { if (Bits >> i & 1) { Out += TEXT(" ") + StaticEnum<EMMOStatus>()->GetNameStringByIndex(i); } }
		return Out.IsEmpty() ? TEXT(" -") : Out;
	}

	/** Known to Mass: before that nothing can hit or be hit, which takes a few seconds after the start. */
	static bool InMass(AUnitBase* Unit)
	{
		UMassActorBindingComponent* Binding = Unit ? Unit->MassActorBindingComponent : nullptr;
		return Binding && Binding->GetEntityHandle().IsSet();
	}

	static void SpawnFoe(int32 i)
	{
		UClass* Mob = LoadClass<AUnitBase>(nullptr, TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_Bandit.BP_MMOMob_Bandit_C"));
		GFoes[i] = AMMOMobSpawner::SpawnMob(GWorldPtr.Get(), Mob, GHome + Me()->GetActorForwardVector() * 700.0 + Me()->GetActorRightVector() * (i * 260.0 - 60.0), 2);
	}

	/** Everybody in place, healthy and free of statuses. */
	static bool Prepare(float Distance)
	{
		if (UMMOStatusComponent* Mine = UMMOStatusComponent::Find(Me())) { Mine->Clear(); }
		for (int32 i = 0; i < 2; ++i)
		{
			AUnitBase* Foe = GFoes[i].Get();
			if (!Foe || (InMass(Foe) && Health(Foe) <= 0.f)) { SpawnFoe(i); return false; }
			if (!InMass(Foe)) { return false; }
			if (UMMOStatusComponent* Its = UMMOStatusComponent::Find(Foe)) { Its->Clear(); }
			Foe->Attributes->SetAttributeMaxHealth(5000.f);
			Foe->Attributes->SetAttributeHealth(5000.f);
			Foe->Attributes->SetAttributeAttackDamage(0.f);
		}
		Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth() * 0.5f);
		const FVector To = GFoes[0]->GetActorLocation() - Me()->GetActorLocation();
		PC()->SetControlRotation(FRotator(GShots ? -10.f : -14.f, To.Rotation().Yaw, 0.f));
		if (To.Size2D() > Distance)
		{
			if (FMath::Fmod(GTime, 0.4f) < 0.04f) { Me()->DashTo(GFoes[0]->GetActorLocation() - To.GetSafeNormal2D() * Distance * 0.7); }
			return false;
		}
		return true;
	}

	/** Spends points along the first way that leads to a talent of the current class. */
	static bool Reach(int32 Talent, int32 Rank)
	{
		UMMOClassComponent* C = Me()->GetClasses();
		const int32 Class = C->GetCurrentIndex();
		int32 Branch = 0;
		const FMMOClassTalent* T = C->GetCurrentClass()->GetTalent(Talent, &Branch);
		if (!T) { return false; }
		if (!C->IsOpen(Class, Talent) && !T->Requires.IsEmpty() && !Reach(C->GetCurrentClass()->FindTalent(Branch, T->Requires[0]), T->RequiredRank)) { return false; }
		while (C->GetRank(Class, Talent) < FMath::Min(Rank, T->MaxRank)) { if (!C->Invest(Class, Talent)) { return false; } }
		return true;
	}

	static int32 Orbs(int32 Slot) { return Me()->GetOrbs()->Num(Me()->GetClasses()->GetCurrentIndex(), Slot); }

	/** Slots below 0 are the abilities of the race: -1 the first, -2 the second. */
	static void AddSpell(int32 InSlot, const FString& Label)
	{
		Add(FString::Printf(TEXT("%s %d"), *Label, InSlot), 16.f, [InSlot, Label]()
		{
			const int32 Slot = InSlot >= 0 ? InSlot : Me()->GetClasses()->GetCurrentClass()->Spells.Num() - 1 - InSlot;
			const FMMOSpell* Spell = Me()->GetSpellInfo(Slot);
			if (!Spell) { GNote = TEXT("gibt es nicht"); return false; }
			AUnitBase* Foe = GFoes[0].Get();
			if (GMark == 0)
			{
				GNote = FString::Printf(TEXT("%s: kommt nicht dazu (Abklingzeit %.1f, GCD %.1f, zaubert %d)"), *Spell->DisplayName.ToString(), Me()->GetAbilityCooldownRemaining(Slot), Me()->GetGCDRemaining(), Me()->IsCasting());
				if (Me()->GetCurrentTarget() != Foe) { Me()->Server_SetTarget(Foe); return false; }
				if (!Prepare(Spell->Shape == EMMOSpellShape::AroundCaster ? Spell->Radius * 0.8f : Spell->Range > 0.f ? Spell->Range * 0.8f : 1000.f)) { return false; }
				Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
				if (Me()->GetGCDRemaining() > 0.f || Me()->IsCasting() || Me()->GetAbilityCooldownRemaining(Slot) > 0.f) { return false; }
				// Missiles are called up first, and it is the next use that fires one.
				if (Spell->Orbs > 0 && Orbs(Slot) == 0) { Me()->ActivateAbilitySlot(Slot); return false; }
				GSeen = GSeenSelf = 0;
				GHurt = GHealed = GMoved = false;
				GCourse.Reset();
				GBefore = GLast = Health(Me());
				GFrom = Me()->GetActorLocation();
				Me()->ActivateAbilitySlot(Slot);
				GMark = 1; GClock = GTime;
				return false;
			}
			const float Since = GTime - GClock;
			GSeen |= StatusesOf(Foe);
			GSeenSelf |= StatusesOf(Me());
			GHurt |= Health(Foe) < 5000.f - 0.9f * MMOSpells::GetAmount(*Me(), *Spell);
			// The step upwards: others nearby may hit in the same second.
			const float Mine = Health(Me());
			if (Spell->Heal > 0.f && FMath::Abs(Mine - GLast) > 0.5f) { GCourse += FString::Printf(TEXT(" %.2fs %.0f>%.0f"), Since, GLast, Mine); }
			GHealed |= Spell->Heal > 0.f && Mine > GLast + 0.5f * MMOSpells::GetAmount(*Me(), *Spell);
			GLast = Mine;
			GMoved |= FVector::Dist2D(GFrom, Me()->GetActorLocation()) > 40.0;
			const float Release = Spell->Orbs > 0 ? 0.f : Spell->CastTime;
			if (GMark == 1 && Since > (Release > 0.5f ? Release * 0.6f : 0.06f)) // while drawing back
			 { Shot(Label + FString::Printf(TEXT("%d_a"), Slot)); GMark = 2; }
			if (GMark <= 2 && Since > Release + 0.3f) { Shot(Label + FString::Printf(TEXT("%d_b"), Slot)); GMark = 3; }
			if (GMark == 3 && Since > Release + FMath::Max(0.55f, Spell->HitDelay + 0.35f)) { Shot(Label + FString::Printf(TEXT("%d_c"), Slot)); GMark = 4; }
			if (GMark < 4 || Since < Release + (GShots ? 1.9f : 1.3f)) { return false; }
			const bool bFriendly = Spell->IsFriendly();
			const uint32 OnFoe = bFriendly ? 0u : Wanted(Spell->Statuses), OnMe = Wanted(Spell->SelfStatuses) | (bFriendly ? Wanted(Spell->Statuses) : 0u);
			const uint32 Missing = (OnFoe & ~GSeen) | (OnMe & ~GSeenSelf);
			const bool bDamage = Spell->Damage <= 0.f || bFriendly || GHurt, bHeal = Spell->Heal <= 0.f || !bFriendly || GHealed;
			GNote = FString::Printf(TEXT("%s: Schaden %d, Heilung %d, bewegt %d, Gegner:%s, selbst:%s%s"), *Spell->DisplayName.ToString(), GHurt, GHealed, GMoved, *Names(GSeen), *Names(GSeenSelf),
				Missing ? *(TEXT(", FEHLT:") + Names(Missing)) : TEXT(""));
			if (!bHeal) { GNote += FString::Printf(TEXT(", Leben:%s von %.0f, Heilung %.0f"), *GCourse, Me()->Attributes->GetMaxHealth(), MMOSpells::GetAmount(*Me(), *Spell)); }
			const bool bVisual = Spell->Visual != nullptr;
			if (Spell->Orbs > 0) { Me()->GetOrbs()->Clear(); }
			return (!Missing && bDamage && bHeal && bVisual) || (GTime = 1000.f, false);
		});
	}

	/** The missiles that circle the mage: called up for mana, fired one by one for nothing. */
	static void AddOrbs()
	{
		static float Mana = 0.f;
		static int32 Before = 0;
		// Others nearby hit as well, and the dead do not cast.
		auto AddAlive = [](const TCHAR* Name, float Limit, TFunction<bool()> Run)
		{
			Add(Name, Limit, [Run]()
			{
				if (Me()->IsMMODead()) { GNote = TEXT("Spieler ist tot"); return false; }
				Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth());
				return Run();
			});
		};
		constexpr int32 Slot = 5;
		auto Ready = []() { return Me()->GetGCDRemaining() <= 0.f && !Me()->IsCasting() && Me()->GetAbilityCooldownRemaining(Slot) <= 0.f; };
		auto MyMana = []() { return Me()->Attributes->GetMana(); };
		auto Conjure = [Ready, MyMana](const TCHAR* Picture)
		{
			if (GMark == 0)
			{
				if (!Ready() || !Prepare(1500.f)) { return false; }
				Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
				Mana = MyMana();
				Me()->ActivateAbilitySlot(Slot);
				GMark = 1; GClock = GTime;
				return false;
			}
			if (GMark == 1 && GTime - GClock > 0.2f) { GBefore = Mana - MyMana(); GMark = 2; }
			if (GMark == 2 && GTime - GClock > 1.4f)
			{
				if (Picture) { Shot(Picture); }
				GMark = 3;
			}
			return GMark == 3;
		};
		AddAlive(TEXT("Kugeln kreisen und kosten Mana"), 14.f, [Conjure]()
		{
			if (!Conjure(TEXT("orbs_circle")) || GTime - GClock < 1.7f) { return false; }
			const float Cost = Me()->GetSpellInfo(Slot)->ManaCost;
			GNote = FString::Printf(TEXT("%d kreisen, %d gezeichnet, Mana -%.0f von %.0f, Gegner -%.0f"), Me()->GetOrbs()->GetCount(), Me()->GetOrbs()->GetNumShown(), GBefore, Cost, 5000.f - Health(GFoes[0].Get()));
			return Orbs(Slot) == 3 && Me()->GetOrbs()->GetNumShown() == 3 && FMath::Abs(GBefore - Cost) < 3.f;
		});
		AddAlive(TEXT("erneut: genau eine auf das Ziel, ohne Mana"), 12.f, [Ready, MyMana]()
		{
			AUnitBase* Foe = GFoes[0].Get();
			if (GMark == 0)
			{
				if (Me()->GetCurrentTarget() != Foe) { Me()->Server_SetTarget(Foe); return false; }
				if (!Ready() || !Prepare(1500.f)) { return false; }
				Me()->Attributes->SetMana(3.f); // less than it costs
				Me()->ActivateAbilitySlot(Slot);
				GMark = 1; GClock = GTime;
				return false;
			}
			if (GMark == 1 && GTime - GClock > 0.45f) { Shot(TEXT("orbs_fire")); GMark = 2; }
			if (GTime - GClock < 2.2f) { return false; }
			const float One = MMOSpells::GetAmount(*Me(), *Me()->GetSpellInfo(Slot)), Lost = 5000.f - Health(Foe);
			GNote = FString::Printf(TEXT("-%.0f Leben bei einmal %.0f, noch %d"), Lost, One, Orbs(Slot));
			return Orbs(Slot) == 2 && Lost > One * 0.7f && Lost < One * 1.6f;
		});
		AddAlive(TEXT("die anderen zwei, dann erst die Abklingzeit"), 12.f, [Ready]()
		{
			AUnitBase* Foe = GFoes[0].Get();
			if (GMark == 0) { if (!Ready() || !Prepare(1500.f)) { return false; } GMark = 1; }
			// Hammering on the key: never faster than the interval.
			if (GMark < 3 && Orbs(Slot) > 0) { const int32 Was = Orbs(Slot); Me()->ActivateAbilitySlot(Slot); if (Orbs(Slot) < Was) { if (GMark == 1) { GClock = GTime; } else { GBefore = GTime - GClock; GBefore2 = Me()->GetAbilityCooldownRemaining(Slot); GClock = GTime; } ++GMark; } return false; }
			if (GTime - GClock < 1.6f) { return false; }
			const float One = MMOSpells::GetAmount(*Me(), *Me()->GetSpellInfo(Slot)), Lost = 5000.f - Health(Foe);
			GNote = FString::Printf(TEXT("%.2f s dazwischen, danach Abklingzeit %.1f, -%.0f bei zweimal %.0f"), GBefore, GBefore2, Lost, One);
			return Orbs(Slot) == 0 && GBefore > 0.3f && GBefore < 0.6f && GBefore2 > 2.f && Lost > One * 1.4f && Lost < One * 2.8f;
		});
		AddAlive(TEXT("nur ein Zauber kreist, der naechste ersetzt ihn, Talente geben mehr"), 25.f, []()
		{
			UMMOClassComponent* C = Me()->GetClasses();
			const int32 Class = C->GetCurrentIndex();
			if (GMark == 0)
			{
				C->ResetClass(Class);
				const UMMOClassData* Data = C->GetCurrentClass();
				for (int32 t = 0; t < Data->NumTalents(); ++t)
				{
					const FMMOClassTalent& T = *Data->GetTalent(t);
					if (T.Effect == EMMOTalentEffect::Orbs && T.MaxRank == 2) { Reach(t, 2); }
				}
				GMark = 1;
			}
			if (!Prepare(1500.f)) { return false; }
			Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
			static const int32 Turns[] = { 0, 1, 5 };
			if (GMark <= 3)
			{
				const int32 One = Turns[GMark - 1];
				if (Orbs(One) == 0)
				{
					if (Me()->GetGCDRemaining() <= 0.f && !Me()->IsCasting() && Me()->GetAbilityCooldownRemaining(One) <= 0.f) { Me()->ActivateAbilitySlot(One); }
					GClock = GTime;
					return false;
				}
				if (GTime - GClock < 0.8f) { return false; }
				Shot(FString::Printf(TEXT("orbs_only_%d"), One));
				const int32 Drawn = Me()->GetOrbs()->GetNumShown();
				GNote += FString::Printf(TEXT(" %d: %d von %d, gezeichnet %d;"), One, Orbs(One), Me()->GetOrbs()->GetCount(), Drawn);
				if (Orbs(One) != 5 || Me()->GetOrbs()->GetCount() != 5 || Drawn != 5) { GMark = 9; return false; }
				++GMark; GClock = GTime;
				return false;
			}
			if (GMark > 4) { return false; }
			Me()->GetOrbs()->Clear();
			C->ResetClass(Class);
			return true;
		});
		AddAlive(TEXT("leer und ohne Mana: nichts"), 10.f, [Ready]()
		{
			if (GMark == 0) { if (!Ready()) { return false; } Me()->Attributes->SetMana(3.f); Me()->ActivateAbilitySlot(Slot); GMark = 1; GClock = GTime; return false; }
			return GTime - GClock > 0.6f && Me()->GetOrbs()->GetCount() == 0;
		});
		AddAlive(TEXT("ohne Ziel geradeaus"), 20.f, [Conjure, Ready]()
		{
			AUnitBase* Foe = GFoes[0].Get();
			if (GMark < 3) { Conjure(nullptr); return false; }
			if (GMark == 3)
			{
				if (Me()->GetCurrentTarget()) { Me()->Server_SetTarget(nullptr); return false; }
				if (!Ready()) { return false; }
				for (const TWeakObjectPtr<AUnitBase>& One : GFoes) { One->Attributes->SetAttributeHealth(5000.f); }
				Me()->SetActorRotation(FRotator(0.f, (Foe->GetActorLocation() - Me()->GetActorLocation()).Rotation().Yaw, 0.f));
				Me()->ActivateAbilitySlot(Slot);
				GMark = 4; GClock = GTime;
				GFrom = Foe->GetActorLocation() - Me()->GetActorLocation();
				return false;
			}
			if (GMark == 4 && GTime - GClock > 0.35f) { GMark = 5; Shot(TEXT("orbs_straight")); GBefore = FMath::FindDeltaAngleDegrees(GFrom.Rotation().Yaw, double(Me()->GetActorRotation().Yaw)); }
			if (GTime - GClock < 2.2f) { return false; }
			const float One = MMOSpells::GetAmount(*Me(), *Me()->GetSpellInfo(Slot)), Other = 5000.f - Health(GFoes[1].Get()), Lost = 5000.f - Health(Foe) + Other; // whoever is first in the way
			GNote = FString::Printf(TEXT("-%.0f Leben (Nachbar -%.0f) bei einmal %.0f, noch %d, Gegner %.0f cm weg, %.0f Grad daneben, %.0f hoeher"), Lost, Other, One, Orbs(Slot), GFrom.Size2D(), GBefore, GFrom.Z);
			return Orbs(Slot) == 2 && Lost > One * 0.7f;
		});
		AddAlive(TEXT("andere Waffe: Kugeln weg"), 20.f, [Conjure]()
		{
			if (GMark == 0) { Me()->GetOrbs()->Clear(); }
			if (GMark < 3) { Conjure(nullptr); return false; }
			UMMOInventoryComponent* Bag = Me()->GetInventory();
			if (GMark == 3) { Before = Me()->GetOrbs()->GetCount(); GNote = FString::Printf(TEXT("vorher %d"), Before); Me()->GetClasses()->ChooseClass("Sword"); Bag->EquipItem(Bag->GetItemDef("sword_iron")); GMark = 4; GClock = GTime; return false; }
			if (GMark == 4 && GTime - GClock > 0.6f) { GMark = Me()->GetOrbs()->GetCount() == 0 && Before == 3 ? 5 : 6; Me()->GetClasses()->ChooseClass("Mage"); Bag->EquipItem(Bag->GetItemDef("staff_oak")); GClock = GTime; }
			return GMark == 5 && GTime - GClock > 1.f;
		});
	}

	/** The lowest and highest foot of a piece of ice above the ground, and how many there are. */
	static int32 Ice(double& OutLow, double& OutHigh)
	{
		int32 Num = 0;
		OutLow = 1e9; OutHigh = -1e9;
		for (TObjectIterator<UStaticMeshComponent> It; It; ++It)
		{
			if (It->GetWorld() != GWorldPtr.Get() || !It->IsVisible() || !It->GetStaticMesh() || !It->GetStaticMesh()->GetName().Contains(TEXT("FX_Ice"))) { continue; }
			FHitResult Ground;
			const FVector At = It->GetComponentLocation();
			if (!GWorldPtr->LineTraceSingleByObjectType(Ground, At + FVector(0.0, 0.0, 200.0), At - FVector(0.0, 0.0, 400.0), FCollisionObjectQueryParams(ECC_WorldStatic))) { continue; }
			OutLow = FMath::Min(OutLow, At.Z - Ground.ImpactPoint.Z); OutHigh = FMath::Max(OutHigh, At.Z - Ground.ImpactPoint.Z);
			++Num;
		}
		return Num;
	}

	/** What the frost of a mage does to those it hits. */
	static const FMMOSpell* FrostSpell(int32& OutSlot)
	{
		for (int32 i = 0; i < 6; ++i)
		{
			const FMMOSpell* Spell = Me()->GetSpellInfo(i);
			if (Spell && Spell->Statuses.ContainsByPredicate([](const FMMOStatusApply& S) { return S.Type == EMMOStatus::Root && S.Visual; })) { OutSlot = i; return Spell; }
		}
		return nullptr;
	}

	static void AddFrost()
	{
		Add(TEXT("Frostnova: Kristalle stehen auf dem Boden und frieren den Gegner fest"), 14.f, []()
		{
			if (Me()->IsMMODead()) { GNote = TEXT("Spieler ist tot"); return false; }
			Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth()); // wolves nearby bite as well
			int32 Slot = 0;
			const FMMOSpell* Spell = FrostSpell(Slot);
			if (!Spell) { GNote = TEXT("kein Zauber mit eigenem Aussehen"); return false; }
			if (GMark == 0)
			{
				if (!Prepare(260.f) || Me()->GetGCDRemaining() > 0.f || Me()->IsCasting() || Me()->GetAbilityCooldownRemaining(Slot) > 0.f) { return false; }
				Me()->Attributes->SetMana(Me()->Attributes->GetMaxMana());
				Me()->ActivateAbilitySlot(Slot);
				GMark = 1; GClock = GTime;
				return false;
			}
			double Low, High;
			if (GMark == 1 && GTime - GClock > Spell->CastTime + 0.9f)
			{
				const int32 Num = Ice(Low, High);
				GNote = FString::Printf(TEXT("%d Kristalle, Fuss %.0f bis %.0f cm ueber dem Boden"), Num, Low, High);
				Shot(TEXT("frostnova"));
				GMark = Num >= 30 && Low > -25.0 && High < 25.0 ? 2 : 9;
			}
			if (GMark != 2 || GTime - GClock < Spell->CastTime + 4.2f) { return false; } // those of the nova are gone, those of the frozen stay
			const int32 Num = Ice(Low, High);
			const bool bRoot = UMMOStatusComponent::Find(GFoes[0].Get())->Has(EMMOStatus::Root);
			Shot(TEXT("festgefroren"));
			GNote += FString::Printf(TEXT("; am Gegner %d, %.0f bis %.0f cm, %s"), Num, Low, High, bRoot ? TEXT("haelt") : TEXT("haelt nicht"));
			GMark = bRoot && Num >= 8 && High < 25.0 ? 3 : 9;
			return GMark == 3;
		});
		Add(TEXT("ohne Ziel fliegt es auf Brusthoehe, nicht in den Himmel"), 4.f, []()
		{
			const float Yaw = float((Me()->GetActorLocation() - GFoes[0]->GetActorLocation()).Rotation().Yaw); // away from everybody
			bool bOk = true;
			for (const float Pitch : { -12.f, 0.f, 14.f, 24.f, 55.f })
			{
				FVector End;
				UMMOGameplayAbility::FindInDirection(*Me(), FRotator(Pitch, Yaw, 0.f).Vector(), 2000.f, End);
				const double Up = End.Z - Me()->GetActorLocation().Z;
				GNote += FString::Printf(TEXT(" %.0f Grad: %+.0f cm;"), Pitch, Up);
				bOk &= Pitch > 40.f ? Up > 1000.0 : FMath::Abs(Up) < 120.0;
			}
			return bOk;
		});
	}

	static void AddRules()
	{
		auto Put = [](EMMOStatus Type, float Seconds, float Magnitude) { FMMOStatusApply S; S.Type = Type; S.Seconds = Seconds; S.Magnitude = Magnitude; return UMMOStatusComponent::Apply(GFoes[0].Get(), S, Me()); };
		Add(TEXT("Schlaf endet durch Schaden"), 8.f, [Put]()
		{
			if (GMark == 0) { if (Prepare(2000.f)) { GMark = 1; Put(EMMOStatus::Sleep, 10.f, 0.f); GClock = GTime; } return false; }
			const UMMOStatusComponent* S = UMMOStatusComponent::Find(GFoes[0].Get());
			if (GMark == 1 && GTime - GClock > 0.6f) { if (!S->Has(EMMOStatus::Sleep)) { GNote = TEXT("schlief nicht"); return false; } Shot(TEXT("schlaf")); GMark = 2; GClock = GTime; }
			if (GMark == 2 && GTime - GClock > 0.6f) { UMMOGameplayAbility::ApplyEffectDamage(GFoes[0].Get(), -20.f, Me()); GMark = 3; GClock = GTime; }
			return GMark == 3 && GTime - GClock > 0.4f && !S->Has(EMMOStatus::Sleep);
		});
		for (const EMMOStatus Type : { EMMOStatus::Stun, EMMOStatus::Root })
		{
			Add(Type == EMMOStatus::Stun ? TEXT("betaeubt bleibt stehen") : TEXT("gewurzelt bleibt stehen"), 12.f, [Put, Type]()
			{
				AUnitBase* Foe = GFoes[0].Get();
				if (GMark == 0) { if (Prepare(1100.f)) { GMark = 1; Put(Type, 3.f, 0.f); GClock = GTime; } return false; }
				if (GMark == 1 && GTime - GClock > 0.4f) { GFrom = Foe->GetActorLocation(); GMark = 2; Me()->DashTo(Me()->GetActorLocation() - Me()->GetActorForwardVector() * 400.0); Me()->Attributes->SetAttributeHealth(Me()->Attributes->GetMaxHealth()); }
				if (GMark == 2 && GTime - GClock > 1.2f) { GMark = 3; Shot(Type == EMMOStatus::Stun ? TEXT("betaeubt") : TEXT("gewurzelt")); }
				if (GMark == 3 && GTime - GClock > 2.7f) { GBefore = FVector::Dist2D(GFrom, Foe->GetActorLocation()); GBefore2 = Health(Me()); GMark = 4; }
				if (GMark < 4) { return false; }
				const float Later = FVector::Dist2D(GFrom, Foe->GetActorLocation());
				GNote = FString::Printf(TEXT("%.0f cm waehrenddessen, %.0f cm danach; Spieler %.0f cm weg, Zustand %d, darf gehen %d, angreifen %d, Ziel %s, mein Leben %.0f -> %.0f, Sicht %.0f"), GBefore, Later,
					Me()->GetDistanceTo(Foe), int32(Foe->GetUnitState()), Foe->CanMove, Foe->CanAttack, *GetNameSafe(Foe->UnitToChase), GBefore2, Health(Me()), Foe->MassActorBindingComponent ? Foe->MassActorBindingComponent->SightRadius : 0.f);
				// It fights on afterwards: comes closer, or hits from where it stands.
				return GBefore < 25.f && GTime - GClock > 3.5f && (Later > 60.f || Foe->GetUnitState() == UnitData::Attack || Foe->GetUnitState() == UnitData::Pause);
			});
		}
		Add(TEXT("Blutung wirkt ueber die Zeit"), 8.f, [Put]()
		{
			if (GMark == 0) { if (Prepare(2000.f)) { GMark = 1; Put(EMMOStatus::Bleed, 4.f, 25.f); GClock = GTime; } return false; }
			GNote = FString::Printf(TEXT("-%.0f Leben"), 5000.f - Health(GFoes[0].Get()));
			return GTime - GClock > 4.5f && Health(GFoes[0].Get()) < 4930.f && Health(GFoes[0].Get()) > 4850.f;
		});
		Add(TEXT("Punkte veraendern Zauber"), 3.f, []()
		{
			UMMOClassComponent* C = Me()->GetClasses();
			const int32 Class = C->GetCurrentIndex();
			auto Numbers = [&]() { FString S; for (int32 i = 0; i < 5; ++i) { for (const FText& T : MMOSpells::Describe(*Me(), *C->GetSpell(Class, i))) { S += T.ToString() + TEXT("|"); } S += FString::SanitizeFloat(C->GetSpell(Class, i)->Cooldown); } return S; };
			C->ResetClass(Class);
			const FString Plain = Numbers();
			int32 Changed = 0, Tried = 0;
			for (int32 Branch = 0; Branch < 3; ++Branch)
			{
				C->ResetClass(Class);
				for (int32 Round = 0; Round < 12; ++Round) { for (int32 T = 0; T < 15; ++T) { C->Invest(Class, Branch * 15 + T); } }
				++Tried;
				Changed += Numbers() != Plain && C->GetMainBranch(Class) >= 0;
			}
			C->ResetClass(Class);
			GNote = FString::Printf(TEXT("%d von %d Zweigen"), Changed, Tried);
			return Changed == Tried;
		});
	}

	static void AddRaces()
	{
		static double Plain = 1.0; // of the body without a race: everybody has a height of their own
		static const TPair<const TCHAR*, float> Races[] = { { TEXT("Gnome"), 0.4f }, { TEXT("Dwarf"), 0.55f }, { TEXT("Human"), 1.f }, { TEXT("Halfling"), 0.6f }, { TEXT("Dragonborn"), 1.06f }, { TEXT("Elf"), 1.04f }, { TEXT("Giant"), 1.2f } };
		for (const auto& Race : Races)
		{
			const FName Id(Race.Key);
			Add(FString::Printf(TEXT("%s: Koerper und Werte"), Race.Key), 6.f, [Id, Scale = Race.Value]()
			{
				if (GMark == 0)
				{
					Me()->SetRace(NAME_None);
					GBefore = Me()->Attributes->GetMaxHealth();
					GBefore2 = float(Me()->GetMesh()->GetBoneLocation("head").Z - Me()->GetActorLocation().Z + Me()->GetSimpleCollisionHalfHeight());
					Plain = Me()->GetMesh()->GetRelativeScale3D().Z;
					Me()->SetRace(Id);
					GMark = 1; GClock = GTime;
					return false;
				}
				if (GTime - GClock < 1.f) { return false; }
				const FMMORace* Is = Me()->GetRace();
				if (!Is) { GNote = TEXT("keine solche Rasse"); return false; }
				const float Tall = float(Me()->GetMesh()->GetBoneLocation("head").Z - Me()->GetActorLocation().Z + Me()->GetSimpleCollisionHalfHeight());
				const float More = Me()->Attributes->GetMaxHealth() - GBefore;
				GNote = FString::Printf(TEXT("%s, Groesse x%.3f, Kopf %.0f statt %.0f cm, Leben %+.0f, %d Eigenschaften, %d Faehigkeiten"), *Is->DisplayName.ToString(), Me()->GetMesh()->GetRelativeScale3D().Z / Plain, Tall, GBefore2, More, Is->Passives.Num(), Is->Spells.Num());
				Shot(Id.ToString());
				return Is->Id == Id && FMath::Abs(Me()->GetMesh()->GetRelativeScale3D().Z / Plain - Scale) < 0.005
					&& FMath::Abs(Tall / GBefore2 - Scale) < 0.2f // the bones follow; roughly, for it may be crouching in a fighting stance
					&& FMath::IsNearlyEqual(More, Is->Health, 0.6f) && Is->Passives.Num() > 0 && Is->Passives.Num() <= 2 && Is->Spells.Num() == 2
					&& Me()->GetAbilityCount(0) == Me()->GetClasses()->GetCurrentClass()->Spells.Num() + 2;
			});
			AddSpell(-1, Race.Key);
			AddSpell(-2, Race.Key);
		}
		Add(TEXT("ohne Rasse wie vorher"), 3.f, []() { Me()->SetRace(NAME_None); GNote = FString::Printf(TEXT("%.3f statt %.3f"), Me()->GetMesh()->GetRelativeScale3D().Z, Plain); return FMath::IsNearlyEqual(Me()->GetMesh()->GetRelativeScale3D().Z, Plain, 0.001) && !Me()->GetSpellInfo(Me()->GetClasses()->GetCurrentClass()->Spells.Num()); });
	}

	static void Build(const TArray<FString>& Args)
	{
		static const TPair<const TCHAR*, FName> Weapons[] = { { TEXT("Mage"), "staff_oak" }, { TEXT("Sword"), "sword_iron" }, { TEXT("Bow"), "bow_hunter" }, { TEXT("Shield"), "shield_iron" }, { TEXT("Dagger"), "dagger_iron" }, { TEXT("Healer"), "scepter_oak" },
			{ TEXT("Gun"), "rifle_steam" } };
		Add(TEXT("Gegner stehen bereit"), 40.f, []()
		{
			if (GTime < 6.f || !Me()->Attributes || !Me()->GetClasses()) { return false; }
			// Loading gives the body its height and look, and takes seconds on a busy computer.
			if (Me()->HasAuthority() && Me()->GetPersistence() && !Me()->GetPersistence()->HasLoaded()) { return false; }
			if (GMark == 0)
			{
				GMark = 1;
				GHome = Me()->GetActorLocation();
				Me()->GetClasses()->StartPoints = 60;
				Me()->GetProgression()->Level = 10; // for the weapons
				// The others would only disturb.
				for (TActorIterator<AUnitBase> It(GWorldPtr.Get()); It; ++It) { if (!It->IsA<AMMOPlayerCharacter>() && It->Attributes) { It->Attributes->SetAttributeHealth(0.f); } }
				SpawnFoe(0); SpawnFoe(1);
			}
			GNote = FString::Printf(TEXT("%.0f / %.0f"), Health(GFoes[0].Get()), Health(GFoes[1].Get()));
			return GMark == 1 && GTime > 8.f && InMass(Me()) && InMass(GFoes[0].Get()) && InMass(GFoes[1].Get()) && Health(GFoes[0].Get()) > 0.f && Health(GFoes[1].Get()) > 0.f;
		});
		for (const auto& Weapon : Weapons)
		{
			const FString Name(Weapon.Key);
			const bool bNamed = Args.ContainsByPredicate([&](const FString& A) { return A.Equals(Name, ESearchCase::IgnoreCase); });
			const bool bAny = Args.ContainsByPredicate([](const FString& A) { return !A.Equals(TEXT("shots")); });
			if (Name == TEXT("Sword") && Args.ContainsByPredicate([](const FString& A) { return A.Equals(TEXT("races"), ESearchCase::IgnoreCase); })) { AddRaces(); }
			if (bAny && !bNamed) { continue; }
			Add(Name + TEXT(" gewaehlt, mit Waffe"), 8.f, [Item = Weapon.Value, Name]()
			{
				Me()->GetProgression()->Level = 10; // a saved game may have been loaded meanwhile
				Me()->GetClasses()->ChooseClass(FName(Name)); // settled when a character is made, and other weapons are refused
				UMMOInventoryComponent* Bag = Me()->GetInventory();
				if (Bag->GetEquippedId(EMMOEquipSlot::Weapon) != Item)
				{
					if (FMath::Fmod(GTime, 0.5f) > 0.05f) { return false; }
					const int32 Index = Bag->GetBagItemIds().IndexOfByKey(Item);
					if (Index != INDEX_NONE) { Bag->Server_EquipFromBag(Index); } else { Bag->AddToBagById(Item); }
					return false;
				}
				const UMMOClassData* Class = Me()->GetClasses()->GetCurrentClass();
				GNote = FString::Printf(TEXT("%s, Zauber %d + %d"), Class ? *Class->DisplayName.ToString() : TEXT("keine Klasse"), Me()->GetAbilityCount(0), Me()->GetAbilityCount(1));
				return Class && Me()->GetAbilityCount(0) == (Name == TEXT("Mage") ? 6 : 5) && Me()->GetAbilityCount(1) == 5;
			});
			for (int32 Slot = 0; Slot < 5; ++Slot) { AddSpell(Slot, Name); }
			if (Name == TEXT("Mage"))
			{
				AddOrbs();
				AddFrost();
				// The fullest bar there is: six of the class and two of the race, each with a key.
				Add(TEXT("Magier mit Rasse: jede Faehigkeit hat eine Taste"), 3.f, []()
				{
					Me()->SetRace("Dwarf");
					const int32 Count = Me()->GetAbilityCount(0);
					int32 Keys = 0;
					for (int32 i = 0; i < Count; ++i)
					{
						const int32 Command = int32(EMMOCommand::Ability1) + i;
						if (Command <= int32(EMMOCommand::Ability8) && Me()->GetSpellInfo(i) && FMMOControls::Info(EMMOCommand(Command)).DefaultKey.IsValid()) { ++Keys; }
					}
					Me()->SetRace(NAME_None);
					GNote = FString::Printf(TEXT("%d Faehigkeiten, %d mit Taste"), Count, Keys);
					return Count == 8 && Keys == Count;
				});
			}
			for (int32 Branch = 0; Branch < 3; ++Branch)
			{
				Add(FString::Printf(TEXT("%s Zweig %d"), *Name, Branch), 3.f, [Branch]()
				{
					UMMOClassComponent* C = Me()->GetClasses();
					const int32 Class = C->GetCurrentIndex();
					C->ResetClass(Class);
					int32 Talent = 0;
					for (int32 i = 0; i < Branch; ++i) { Talent += C->GetCurrentClass()->Branches[i].Talents.Num(); }
					// A real tree: several roots, everything else only opens behind one of the talents that lead to it.
					const UMMOClassData* Data = C->GetCurrentClass();
					const TArray<FMMOClassTalent>& Talents = Data->Branches[Branch].Talents;
					TMap<int32, int32> Rows;
					int32 Roots = 0, Forks = 0, Bad = 0;
					for (int32 t = 0; t < Talents.Num(); ++t)
					{
						const FMMOClassTalent& T = Talents[t];
						++Rows.FindOrAdd(T.Place.Y);
						Roots += T.Requires.IsEmpty();
						Bad += C->CanInvest(Class, Talent + t) != T.Requires.IsEmpty();
						for (int32 o = 0; o < t; ++o) { Bad += Talents[o].Place == T.Place || Talents[o].Id == T.Id; }
						int32 Children = 0;
						for (const FMMOClassTalent& Next : Talents) { Children += Next.Requires.Contains(T.Id); }
						Forks += Children > 1;
						for (const FName Before : T.Requires)
						{
							const int32 From = Data->FindTalent(Branch, Before);
							if (!Data->GetTalent(From) || Data->GetTalent(From)->Place.Y != T.Place.Y - 1) { ++Bad; continue; }
							// Every single way in counts: one rank short it is shut, with it the talent opens.
							const int32 Need = FMath::Min(T.RequiredRank, Data->GetTalent(From)->MaxRank);
							C->ResetClass(Class);
							Reach(From, Need - 1);
							Bad += C->IsOpen(Class, Talent + t);
							Bad += !C->Invest(Class, From) || !C->IsOpen(Class, Talent + t) || !C->Invest(Class, Talent + t);
						}
						C->ResetClass(Class);
					}
					for (int32 t = 0; t < Talents.Num(); ++t) { Bad += !Reach(Talent + t, Talents[t].MaxRank); } // the whole tree can be filled
					const int32 Full = C->GetSpent(Class, Branch);
					// A saved way through the tree comes back as it was.
					C->ResetClass(Class);
					Reach(Talent + Talents.Num() - 1, 1);
					const int32 Way = C->GetSpent(Class, Branch);
					TMap<FName, int32> Saved, Again;
					C->Save(Saved);
					C->Restore(Saved);
					C->Save(Again);
					Bad += !Saved.OrderIndependentCompareEqual(Again);
					GNote = FString::Printf(TEXT("%s: %d Reihen, %d Wurzeln, %d Gabelungen, alles %d Punkte, ein Weg %d, %d Fehler"), *Data->Branches[Branch].DisplayName.ToString(), Rows.Num(), Roots, Forks, Full, Way, Bad);
					return C->GetMainBranch(Class) == Branch && Rows.Num() == 5 && Roots >= 2 && Forks >= 2 && Bad == 0;
				});
				for (int32 Slot = Branch == 0 ? 8 : 10; Slot < 13; ++Slot) { AddSpell(Slot, FString::Printf(TEXT("%s_Z%d_"), *Name, Branch)); }
			}
		}
		if (!Args.ContainsByPredicate([](const FString& A) { return !A.Equals(TEXT("shots")) && !A.Equals(TEXT("rules"), ESearchCase::IgnoreCase); })) { AddRules(); }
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
		MMOTestRun::End();
		return false;
	}

	static FAutoConsoleCommandWithWorldAndArgs GClasses(TEXT("MMO.Test.Classes"), TEXT("Uses every ability and buff of every class. Arguments: names of classes (Mage, Sword, Bow, Gun, Shield, Dagger, Healer), rules, shots"),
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
