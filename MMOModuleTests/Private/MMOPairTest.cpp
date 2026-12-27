// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Pair runs on a server with two clients and takes both players through everything that needs company: the
// notice board, a dungeon for the party alone, a rated arena fight, statuses and a meal. MMO.Test.Watch runs on the
// clients and logs what arrives there, so that both sides can be compared.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Visual/MMOEffects.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOOrbComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "HAL/IConsoleManager.h"
#include "Instances/MMOArenaComponent.h"
#include "Instances/MMOArenaInstance.h"
#include "Instances/MMODungeonInstance.h"
#include "Instances/MMOInstanceSubsystem.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Party/MMOGroupFinder.h"
#include "Party/MMOPartyComponent.h"
#include "Progression/MMOProgressionComponent.h"
#include "Status/MMOStatusComponent.h"

namespace MMOPairTest
{
	struct FStep { FString Name; TFunction<bool()> Run; float Limit; };
	static TArray<FStep> GSteps;
	static int32 GStep = 0, GMark = 0;
	static float GTime = 0.f, GClock = 0.f;
	static FString GNote;
	static TWeakObjectPtr<UWorld> GWorldPtr;
	static TWeakObjectPtr<AMMOPlayerCharacter> P[2];

	static UWorld* FindWorld()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (Context.World() && Context.World()->IsGameWorld()) { return Context.World(); } }
		return nullptr;
	}
	static void Add(const FString& Name, float Limit, TFunction<bool()> Run) { GSteps.Add({ Name, MoveTemp(Run), Limit }); }
	static UMMOInstanceSubsystem* Instances() { return UMMOInstanceSubsystem::Get(GWorldPtr.Get()); }

	static void Gather(EMMOPortalKind Kind)
	{
		for (TActorIterator<AMMOPortal> It(GWorldPtr.Get()); It; ++It)
		{
			if (It->Kind != Kind) { continue; }
			for (int32 i = 0; i < 2; ++i) { P[i]->TeleportServer(It->GetActorLocation() + It->GetActorForwardVector() * 250.0 + It->GetActorRightVector() * (i ? 90.0 : -90.0) + FVector(0.0, 0.0, 110.0)); }
			return;
		}
	}

	static void Build()
	{
		Add(TEXT("Zettel und Schnellsuche"), 15.f, []()
		{
			if (GMark == 0) { GMark = 1; Gather(EMMOPortalKind::GroupBoard); return false; }
			FText Why;
			if (GMark == 1 && GTime > 2.f) { GMark = 2; const bool bUp = P[0]->GetGroupFinder()->PutUp(TEXT("Krypta"), Why); GNote = FString::Printf(TEXT("aufgehaengt %d, am Brett %d"), bUp, P[1]->GetGroupFinder()->Collect().Num()); return false; }
			if (GMark == 2 && GTime > 4.f) { GMark = 3; P[1]->GetGroupFinder()->Search(TEXT("Krypta"), Why); GNote += TEXT(" ") + Why.ToString(); }
			return GMark == 3 && P[0]->GetParty()->IsInParty() && P[0]->GetParty()->GetPartyId() == P[1]->GetParty()->GetPartyId() && P[0]->GetParty()->IsLeader();
		});
		Add(TEXT("Dungeon zu zweit"), 12.f, []()
		{
			FText Why;
			if (GMark == 0) { GMark = 1; Instances()->EnterDungeon(*P[0], TEXT("Krypta"), Why); return false; }
			if (GMark == 1 && GTime > 2.f) { GMark = 2; Instances()->EnterDungeon(*P[1], TEXT("Krypta"), Why); }
			GNote = FString::Printf(TEXT("%s und %s, %.0f cm auseinander"), *GetNameSafe(P[0]->GetInstance()), *GetNameSafe(P[1]->GetInstance()), FVector::Dist2D(P[0]->GetActorLocation(), P[1]->GetActorLocation()));
			return GTime > 7.f && P[0]->GetInstance() && P[0]->GetInstance() == P[1]->GetInstance();
		});
		Add(TEXT("ohne Gruppe hinaus"), 10.f, []()
		{
			if (GMark == 0) { GMark = 1; P[1]->GetParty()->LeaveParty(); }
			GNote = FString::Printf(TEXT("%s, %s"), *GetNameSafe(P[0]->GetInstance()), *GetNameSafe(P[1]->GetInstance()));
			return GTime > 1.f && !P[1]->GetInstance();
		});
		Add(TEXT("jeder in seinem eigenen"), 12.f, []()
		{
			FText Why;
			if (GMark == 0) { GMark = 1; P[0]->GetParty()->LeaveParty(); return false; }
			if (GMark == 1 && GTime > 1.5f) { GMark = 2; for (auto& Player : P) { if (!Player->GetInstance()) { Instances()->EnterDungeon(*Player, TEXT("Krypta"), Why); } } }
			GNote = FString::Printf(TEXT("%s, %s %s"), *GetNameSafe(P[0]->GetInstance()), *GetNameSafe(P[1]->GetInstance()), *Why.ToString());
			return GTime > 6.f && P[0]->GetInstance() && P[1]->GetInstance() && P[0]->GetInstance() != P[1]->GetInstance();
		});
		Add(TEXT("beide zurueck"), 6.f, []()
		{
			if (GMark == 0) { GMark = 1; for (auto& Player : P) { if (AMMOInstance* In = Player->GetInstance()) { In->Leave(*Player); } } }
			return GTime > 1.f && !P[0]->GetInstance() && !P[1]->GetInstance();
		});
		Add(TEXT("Status und Mahlzeit"), 12.f, []()
		{
			if (GMark == 0) { GMark = 1; Gather(EMMOPortalKind::GroupBoard); return false; }
			if (GMark == 1 && GTime > 6.f)
			{
				GMark = 2;
				FMMOStatusApply Buff;
				Buff.Type = EMMOStatus::Might; Buff.Seconds = 1800.f; Buff.Magnitude = 0.1f;
				UMMOStatusComponent::Apply(P[0].Get(), Buff, P[1].Get());
				P[1]->GetSupplies()->Add(TEXT("food_bread"));
				P[1]->GetSupplies()->UseSlot(P[1]->GetSupplies()->FindSlot(TEXT("food_bread")));
			}
			GNote = FString::Printf(TEXT("Macht %d, isst %d"), UMMOStatusComponent::Find(P[0].Get())->Has(EMMOStatus::Might), P[1]->GetSupplies()->IsEating());
			return GTime > 10.f && UMMOStatusComponent::Find(P[0].Get())->Has(EMMOStatus::Might) && P[1]->GetSupplies()->IsEating();
		});
		Add(TEXT("Kugeln des Magiers"), 20.f, []()
		{
			UMMOInventoryComponent* Bag = P[0]->GetInventory();
			constexpr int32 Slot = 5;
			if (GMark == 0) { GMark = 1; P[0]->GetClasses()->ChooseClass("Mage"); Bag->EquipItem(Bag->GetItemDef("staff_oak")); return false; }
			if (GMark == 1 && GTime > 3.f)
			{
				GMark = 2;
				P[0]->Attributes->SetAttributeMana(P[0]->Attributes->GetMaxMana());
				// A subclass, so that the others have something to learn: it colours the missiles.
				P[0]->GetProgression()->RestoreState(10, 0);
				P[0]->GetClasses()->Invest(P[0]->GetClasses()->GetCurrentIndex(), 0);
				P[0]->Server_SetTarget(nullptr);
				P[0]->MMO_DebugActivateSlot(Slot);
				GNote = FString::Printf(TEXT("herbeigerufen %d"), P[0]->GetOrbs()->GetCount());
			}
			// Long enough for MMO.Test.Watch to see them on both clients.
			if (GMark == 2 && GTime > 10.f) { GMark = 3; GNote += FString::Printf(TEXT(", nach 7 s %d"), P[0]->GetOrbs()->GetCount()); }
			// One every second.
			if (GMark >= 3 && GMark < 6 && GTime > 7.f + GMark) { ++GMark; P[0]->MMO_DebugActivateSlot(Slot); GNote += FString::Printf(TEXT(" %d"), P[0]->GetOrbs()->GetCount()); }
			return GMark == 6 && GTime > 15.f && GNote.EndsWith(TEXT("nach 7 s 3 2 1 0"));
		});
		Add(TEXT("festgefroren, fuer alle zu sehen"), 8.f, []()
		{
			const FMMOSpell* Nova = P[0]->GetSpellInfo(2);
			if (GMark == 0 && Nova && Nova->Statuses.Num())
			{
				GMark = 1;
				FMMOStatusApply Ice = Nova->Statuses[0];
				Ice.Seconds = 5.f; // long enough for MMO.Test.Watch
				UMMOStatusComponent::Apply(P[1].Get(), Ice, P[0].Get());
			}
			const FMMOStatusView* Shown = UMMOStatusComponent::Find(P[1].Get())->GetShown().FindByPredicate([](const FMMOStatusView& V) { return V.Visual != nullptr; });
			if (Shown) { GNote = GetNameSafe(Shown->Visual); }
			return GTime > 5.5f && GNote.Contains(TEXT("Frozen"));
		});
		Add(TEXT("Arena 1 gegen 1 mit Wertung"), 60.f, []()
		{
			FText Why;
			if (GMark == 0) { GMark = 1; for (auto& Player : P) { Instances()->JoinQueue(*Player, 1, Why); } return false; }
			const AMMOArenaInstance* In = Cast<AMMOArenaInstance>(P[0]->GetInstance());
			if (GMark == 1 && In && In == P[1]->GetInstance() && In->GetPhase() == EMMOArenaPhase::Fight)
			{
				if (GClock == 0.f) { GClock = GTime; }
				if (GTime - GClock < 2.f) { return false; }
				GMark = 2;
				GNote = FString::Printf(TEXT("Feinde %d, Teams %d/%d"), UMMOGameplayAbility::IsHostile(P[0].Get(), P[1].Get()), P[0]->GetInstanceTeam(), P[1]->GetInstanceTeam());
				UMMOGameplayAbility::ApplyEffectDamage(P[1].Get(), -100000.f, P[0].Get());
			}
			if (GMark == 2 && In && In->GetPhase() == EMMOArenaPhase::Over)
			{
				GMark = 3;
				GNote += FString::Printf(TEXT(", Sieger %d, Wertung %d/%d"), In->GetWinner(), P[0]->GetArena()->GetRecord(1).Rating, P[1]->GetArena()->GetRecord(1).Rating);
			}
			if (GMark < 3 || P[0]->GetInstance() || P[1]->GetInstance()) { return false; }
			GNote += FString::Printf(TEXT(", danach tot %d/%d"), P[0]->IsMMODead(), P[1]->IsMMODead());
			return P[0]->GetArena()->GetRecord(1).Rating == 1516 && P[1]->GetArena()->GetRecord(1).Rating == 1484 && !P[1]->IsMMODead();
		});
		Add(TEXT("Nachlauf"), 5.f, []() { return GTime > 3.f; });
	}

	static bool Tick(float)
	{
		if (!P[0].IsValid() || !P[1].IsValid()) { MMOTestRun::Check(false, TEXT("Spieler"), TEXT("weg")); MMOTestRun::End(); return false; }
		GTime += GWorldPtr->GetDeltaSeconds();
		const bool bOk = GSteps[GStep].Run();
		if (!bOk && GTime < GSteps[GStep].Limit) { return true; }
		MMOTestRun::Check(bOk, GSteps[GStep].Name, GNote);
		GTime = GClock = 0.f; GMark = 0; GNote.Reset();
		if (++GStep < GSteps.Num()) { return true; }
		MMOTestRun::End();
		return false;
	}

	static FAutoConsoleCommand GPair(TEXT("MMO.Test.Pair"), TEXT("On the server: takes the first two players through group finder, dungeon, statuses and arena."), FConsoleCommandDelegate::CreateLambda([]()
	{
		MMOTestRun::Begin();
		GSteps.Reset(); GStep = 0; GTime = 0.f; GMark = 0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Since = 0.f](float Dt) mutable
		{
			if (!GSteps.IsEmpty()) { return Tick(Dt); }
			GWorldPtr = FindWorld();
			if (!GWorldPtr.IsValid()) { return true; }
			int32 Num = 0;
			for (TActorIterator<AMMOPlayerCharacter> It(GWorldPtr.Get()); It && Num < 2; ++It) { if (It->GetController()) { P[Num++] = *It; } }
			Since = Num == 2 ? Since + Dt : 0.f;
			if (Since > 12.f) { Build(); } // the saved characters come after some seconds
			return true;
		}));
	}));

	static FAutoConsoleCommand GWatch(TEXT("MMO.Test.Watch"), TEXT("On a client: logs once in two seconds what has arrived from the server."), FConsoleCommandDelegate::CreateLambda([]()
	{
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			UWorld* World = FindWorld();
			const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			const AMMOPlayerCharacter* Me = PC ? Cast<AMMOPlayerCharacter>(PC->GetPawn()) : nullptr;
			if (!Me) { return true; }
			auto Describe = [](const AMMOPlayerCharacter& Who)
			{
				FString Out = FString::Printf(TEXT("Leben %.0f"), Who.Attributes ? Who.Attributes->GetHealth() : -1.f);
				if (const UMMOClassData* Class = Who.GetClasses()->GetCurrentClass()) { Out += FString::Printf(TEXT(" %s/%d"), *Class->DisplayName.ToString(), Who.GetClasses()->GetMainBranch(Who.GetClasses()->GetCurrentIndex())); }
				const UMMOStatusComponent* Status = UMMOStatusComponent::Find(&Who);
				for (int32 i = 0; Status && i < int32(EMMOStatus::Count); ++i) { if (Status->Has(EMMOStatus(i))) { Out += TEXT(" ") + StaticEnum<EMMOStatus>()->GetNameStringByIndex(i); } }
				if (Status) { for (const FMMOStatusView& V : Status->GetShown()) { if (V.Visual) { Out += TEXT(" Bild ") + V.Visual->GetName(); } } }
				if (Who.GetOrbs()->GetCount() > 0 || Who.GetOrbs()->GetNumShown() > 0) { Out += FString::Printf(TEXT(" Kugeln %d gezeichnet %d"), Who.GetOrbs()->GetCount(), Who.GetOrbs()->GetNumShown()); }
				if (Who.GetSupplies()->IsEating()) { Out += TEXT(" isst ") + Who.GetSupplies()->GetMeal().ToString(); }
				return Out;
			};
			FString Others;
			int32 Mobs = 0;
			for (TActorIterator<AUnitBase> It(World); It; ++It)
			{
				const AMMOPlayerCharacter* Other = Cast<AMMOPlayerCharacter>(*It);
				if (Other && Other != Me) { Others += TEXT(" [") + Describe(*Other) + (Other->GetInstance() == Me->GetInstance() ? TEXT("") : TEXT(" ANDERSWO")) + FString::Printf(TEXT(" feind %d]"), UMMOGameplayAbility::IsHostile(Me, Other)); }
				else if (!Other && FVector::Dist2D(It->GetActorLocation(), Me->GetActorLocation()) < 15000.0) { ++Mobs; }
			}
			const AMMOArenaInstance* Arena = Cast<AMMOArenaInstance>(Me->GetInstance());
			UE_LOG(LogMMO, Display, TEXT("MMO_WATCH in %s%s, Gruppe %d, Wertung %d, ich %s, Mobs %d, andere:%s"), *GetNameSafe(Me->GetInstance()),
				Arena ? *FString::Printf(TEXT(" Phase %d"), int32(Arena->GetPhase())) : TEXT(""), Me->GetParty()->GetPartyMembers().Num(), Me->GetArena()->GetRecord(1).Rating, *Describe(*Me), Mobs, *Others);
			return true;
		}), 2.f);
	}));
}

#endif
