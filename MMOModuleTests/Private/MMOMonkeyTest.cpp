// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Monkey [seconds] [seed]: points at every button of every window, checks what a click, the first potions and
// blood do, and then plays at random with keys, mouse and buttons. It is there to find crashes: the last lines before
// one say what was done.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Classes/MMOClassComponent.h"
#include "Components/WeaponComponent.h"
#include "Containers/Ticker.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "HAL/IConsoleManager.h"
#include "Input/MMOControls.h"
#include "InputKeyEventArgs.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "MassEntityManager.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "World/MMOMount.h"
#include "Professions/MMOProfessionComponent.h"
#include "Professions/MMOResourceNode.h"
#include "Settings/MMOModuleSettings.h"
#include "Spawning/MMOMobSpawner.h"
#include "Store/MMOVendor.h"
#include "UI/MMOHUD.h"
#include "Visual/MMOEffects.h"

namespace MMOMonkeyTest
{
	struct FMonkey
	{
		TWeakObjectPtr<UWorld> World;
		FMMOControls Before = FMMOControls::Get();
		FRandomStream Dice;
		float Seconds = 60.f, Time = 0.f, Next = 0.f, NextPlace = 0.f, Gone = 0.f, Longest = 0.f, Lost = 0.f;
		int32 Stage = 0, Window = 0, Hovered = 0, Done = 0, Mark = 0, Deaths = 0;
		bool bWasDead = false;
		TArray<FName> Boxes;
		FName Over;
		TMap<FKey, float> Held;
		TArray<TWeakObjectPtr<AUnitBase>> Mobs;
		TMap<FString, int32> Counts;

		AMMOPlayerController* PC() const { return World.IsValid() ? Cast<AMMOPlayerController>(World->GetFirstPlayerController()) : nullptr; }
		AMMOPlayerCharacter* Me() const { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
		AMMOHUD* Hud() const { return PC() ? Cast<AMMOHUD>(PC()->GetHUD()) : nullptr; }
		void Key(FKey K, bool bDown) const { PC()->InputKey(FInputKeyEventArgs::CreateSimulated(K, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f)); }
		void Tap(FKey K) const { Key(K, true); Key(K, false); }
		void Axis(FKey K, float Way) const { PC()->InputKey(FInputKeyEventArgs::CreateSimulated(K, IE_Axis, Way, 1)); }
		void Say(const FString& What) { ++Done; ++Counts.FindOrAdd(What.Left(What.Find(TEXT(" ")) == INDEX_NONE ? 99 : What.Find(TEXT(" ")))); UE_LOG(LogMMO, Display, TEXT("MONKEY %.1f %s"), Time, *What); }

		static constexpr int32 NumWindows = 16;
		/** Opens what cannot be reached from everywhere as well. */
		FString Open(int32 Which) const
		{
			AMMOHUD& H = *Hud();
			for (int32 i = 0; i < 6 && (H.IsAnyWindowOpen() || H.IsMenuOpen()); ++i) { H.OnEscape(); }
			switch (Which)
			{
			case 1: H.ToggleInventory(); return TEXT("Inventar");
			case 2: H.ToggleQuestLog(); return TEXT("Quests");
			case 3: H.ToggleTalents(); return TEXT("Talente");
			case 4: H.ToggleAchievements(); return TEXT("Erfolge");
			case 5: H.ToggleGuild(); return TEXT("Gilde");
			case 6: H.ToggleMap(); return TEXT("Karte");
			case 7: H.ToggleMenu(); return TEXT("Menue");
			case 8: H.ToggleMenu(); H.NotifyHitBoxClick(TEXT("menu_controls")); return TEXT("Steuerung");
			case 9: H.ToggleCharacters(); return TEXT("Charaktere");
			case 10: H.ToggleCharacters(); H.NotifyHitBoxClick(TEXT("chars_new")); return TEXT("Neuer Charakter");
			case 11: H.ToggleArena(); return TEXT("Arena");
			case 12: H.ToggleGroups(); return TEXT("Gruppen");
			case 13: PC()->SetAbilityBar(1); return TEXT("Leiste 2");
			case 14: PC()->SetAbilityBar(2); return TEXT("Leiste 3");
			case 15: PC()->SetAbilityBar(0); H.ToggleStore(); return TEXT("Haendler");
			default: return TEXT("Spiel");
			}
		}

		void Point(FName Name)
		{
			if (!Over.IsNone()) { Hud()->NotifyHitBoxEndCursorOver(Over); }
			Over = Name;
			if (!Over.IsNone()) { Hud()->NotifyHitBoxBeginCursorOver(Over); }
		}

		void Go(int32 To) { Stage = To; Time = 0.f; Mark = 0; }

		void Travel()
		{
			TArray<AActor*> Places;
			for (TActorIterator<AActor> It(World.Get()); It; ++It)
			{
				if (It->IsA<AMMOPortal>() || It->IsA<AMMOVendor>() || It->IsA<AMMOMount>() || It->IsA<AMMOMobSpawner>()) { Places.Add(*It); }
			}
			if (Places.IsEmpty() || Me()->GetMount() || Me()->IsMMODead()) { return; }
			const AActor* Place = Places[Dice.RandHelper(Places.Num())];
			Say(FString::Printf(TEXT("Reise zu %s"), *Place->GetName()));
			Me()->TeleportServer(Place->GetActorLocation() + FVector(Dice.FRandRange(-150.f, 150.f), Dice.FRandRange(-150.f, 150.f), 60.f));
		}

		void Fight()
		{
			Mobs.RemoveAll([](const TWeakObjectPtr<AUnitBase>& M) { return !M.IsValid(); });
			if (Mobs.Num() > 11) { return; }
			const TCHAR* Kinds[] = { TEXT("Wolf"), TEXT("Bandit"), TEXT("Waldschrecken") };
			const TCHAR* Kind = Kinds[Dice.RandHelper(3)];
			UClass* Mob = LoadClass<AUnitBase>(nullptr, *FString::Printf(TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_%s.BP_MMOMob_%s_C"), Kind, Kind));
			Say(FString::Printf(TEXT("Gegner %s"), Kind));
			Mobs.Add(AMMOMobSpawner::SpawnMob(World.Get(), Mob, Me()->GetActorLocation() + FRotator(0.f, Dice.FRandRange(0.f, 360.f), 0.f).Vector() * Dice.FRandRange(200.f, 900.f) + FVector(0, 0, 40), 2));
		}

		void Dress()
		{
			UMMOInventoryComponent* Bag = Me()->GetInventory();
			if (!Bag || !Bag->ItemTable) { return; }
			const TArray<FName> Rows = Bag->ItemTable->GetRowNames();
			if (Rows.IsEmpty() || Bag->GetBagItemIds().Num() > 30) { return; }
			const FName Id = Rows[Dice.RandHelper(Rows.Num())];
			Say(FString::Printf(TEXT("Gegenstand %s"), *Id.ToString()));
			Bag->AddToBagById(Id);
			Bag->Server_EquipFromBag(Bag->GetBagItemIds().Num() - 1);
		}

		void Act()
		{
			const int32 Roll = Dice.RandHelper(World->GetNetMode() == NM_Client ? 90 : 100); // the rest is up to the server, see MMO.Test.MonkeyHost
			if (Roll < 34)
			{
				const EMMOCommand Command = EMMOCommand(Dice.RandHelper(int32(EMMOCommand::Count)));
				const FKey K = FMMOControls::Get().GetKey(Command);
				if (!K.IsValid() || Held.Contains(K)) { return; }
				Say(FString::Printf(TEXT("Taste %s"), *K.ToString()));
				Key(K, true);
				Held.Add(K, Time + (int32(Command) <= int32(EMMOCommand::Crouch) ? Dice.FRandRange(0.2f, 2.5f) : 0.05f));
			}
			else if (Roll < 54)
			{
				const int32 Slot = Dice.RandHelper(24);
				Say(FString::Printf(TEXT("Faehigkeit %d"), Slot));
				PC()->UseAbility(Slot);
			}
			else if (Roll < 64)
			{
				const FKey K = Dice.RandHelper(3) ? EKeys::LeftMouseButton : EKeys::RightMouseButton;
				if (Held.Contains(K)) { return; }
				Say(FString::Printf(TEXT("Maus %s"), *K.ToString()));
				Key(K, true);
				Held.Add(K, Time + (Dice.RandHelper(2) ? 0.08f : Dice.FRandRange(0.4f, 2.f)));
			}
			else if (Roll < 82)
			{
				const TArray<FName> Names = Hud()->GetBoxNames();
				if (Names.IsEmpty()) { return; }
				const FName Name = Names[Dice.RandHelper(Names.Num())];
				if (Name == TEXT("menu_quit") || Name == TEXT("menu_language")) { return; }
				Say(FString::Printf(TEXT("Knopf %s"), *Name.ToString()));
				Point(Name);
				Hud()->NotifyHitBoxClick(Name);
			}
			else if (Roll < 86) { Say(TEXT("Rad")); Axis(EKeys::MouseWheelAxis, Dice.RandHelper(2) ? 1.f : -1.f); }
			else if (Roll < 90) { Say(TEXT("Esc")); Tap(EKeys::Escape); }
			else if (Roll < 96) { Fight(); }
			else if (Roll < 99) { Dress(); }
			else if (Me()->Attributes && !Me()->IsMMODead()) { Say(TEXT("Leben auf 1")); Me()->Attributes->SetAttributeHealth(1.f); }
		}

		bool Tick(float Dt)
		{
			if (!World.IsValid() || !World->GetFirstPlayerController()) // a client changes the world when it connects
			{
				for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); } }
			}
			if (!World.IsValid() && (Lost += Dt) < 60.f) { return true; }
			if (!World.IsValid()) { MMOTestRun::Check(false, TEXT("Welt"), TEXT("verschwunden")); return Finish(); }
			Time += Dt;
			if (!Me() || !Hud())
			{
				Gone += Dt;
				Longest = FMath::Max(Longest, Gone);
				if (Gone > 60.f) { MMOTestRun::Check(false, TEXT("Figur"), TEXT("kommt nicht wieder")); return Finish(); }
				return true;
			}
			Gone = 0.f;
			AMMOPlayerCharacter& P = *Me();
			switch (Stage)
			{
			case 0:
			{
				FMassEntityManager* EM = nullptr;
				FMassEntityHandle Entity;
				if (!P.GetMassEntityData(EM, Entity) || !EM || !EM->IsEntityValid(Entity)) { Time = 0.f; return true; }
				if (Time < 5.f) { return true; }
				const UWeaponComponent* W = P.GetWeaponComponent();
				const UMMOModuleSettings& Set = *UMMOModuleSettings::Get();
				MMOTestRun::Check(W && W->GetHealPotions() >= Set.StartHealPotions && W->GetManaPotions() >= Set.StartManaPotions, TEXT("Traenke zum Start"),
					FString::Printf(TEXT("%d Heil, %d Mana"), W ? W->GetHealPotions() : -1, W ? W->GetManaPotions() : -1));
				const int32 Scrolls = P.GetSupplies()->GetCount(Set.TeleportScroll);
				MMOTestRun::Check(Scrolls >= Set.StartTeleportScrolls, TEXT("Teleportrollen zum Start"), FString::FromInt(Scrolls));
				UE_LOG(LogMMO, Display, TEXT("Fenster %s"), *Open(0));
				Go(1);
				return true;
			}
			case 1: // every button of every window, two pictures each: the tooltips are drawn as well
				if (Boxes.IsEmpty())
				{
					if (Time < 0.25f) { return true; }
					Boxes = Hud()->GetBoxNames();
					Boxes.Add(NAME_None);
					return true;
				}
				if (Mark++ % 2) { return true; }
				Point(Boxes.Pop());
				++Hovered;
				if (Boxes.Num()) { return true; }
				Point(NAME_None);
				if (++Window < NumWindows) { UE_LOG(LogMMO, Display, TEXT("Fenster %s"), *Open(Window)); Time = 0.f; return true; }
				Open(0);
				MMOTestRun::Check(Hovered > 100, TEXT("jeder Knopf jedes Fensters unter dem Zeiger"), FString::Printf(TEXT("%d Knoepfe"), Hovered));
				Go(2);
				return true;
			case 2: // a click into the air: the first ability, without blood
			{
				static int32 Hits = 0, Released = 0;
				UMMOEffectSubsystem* Effects = World->GetSubsystem<UMMOEffectSubsystem>();
				if (Mark == 0)
				{
					if (Time < 1.f || P.GetAbilityCooldownRemaining(0) > 0.f || P.GetGCDRemaining() > 0.f) { return true; }
					Released = Effects->GetNumStarted(EMMOEffectPhase::Release);
					Hits = Effects->GetNumBodies();
					Key(EKeys::LeftMouseButton, true);
					Mark = 1; Time = 0.f;
					return true;
				}
				if (Mark == 1) { if (Time > 0.08f) { Key(EKeys::LeftMouseButton, false); Mark = 2; Time = 0.f; } return true; }
				if (Time < 1.5f) { return true; }
				MMOTestRun::Check(P.GetAbilityCooldownRemaining(0) > 0.f || Effects->GetNumStarted(EMMOEffectPhase::Release) > Released, TEXT("Linksklick loest die erste Faehigkeit aus"),
					P.GetAbilityDisplayName(0).ToString());
				MMOTestRun::Check(Effects->GetNumBodies() == Hits, TEXT("in die Luft: kein Blut"), FString::Printf(TEXT("%d Blutebenen"), Effects->GetNumBodies() - Hits));
				Go(Seconds > 0.f ? 3 : 4);
				return true;
			}
			case 3:
				for (auto It = Held.CreateIterator(); It; ++It) { if (Time > It.Value()) { Key(It.Key(), false); It.RemoveCurrent(); } }
				if (Held.Contains(EKeys::LeftMouseButton) || Held.Contains(EKeys::RightMouseButton)) { Axis(EKeys::MouseX, Dice.FRandRange(-30.f, 30.f)); Axis(EKeys::MouseY, Dice.FRandRange(-12.f, 12.f)); }
				if (P.IsMMODead() && !bWasDead) { ++Deaths; }
				bWasDead = P.IsMMODead();
				if (Time > NextPlace) { NextPlace = Time + 9.f; if (World->GetNetMode() != NM_Client) { Travel(); } }
				if (Time > Next) { Next = Time + Dice.FRandRange(0.03f, 0.3f); Act(); }
				if (Time > Seconds) { Go(4); }
				return true;
			default:
				for (const TPair<FKey, float>& Each : Held) { Key(Each.Key, false); }
				Held.Reset();
				Point(NAME_None);
				if (Seconds > 0.f)
				{
					FString All;
					for (const TPair<FString, int32>& Each : Counts) { All += FString::Printf(TEXT("%s %d, "), *Each.Key, Each.Value); }
					MMOTestRun::Check(Done > Seconds, TEXT("durchgespielt"), FString::Printf(TEXT("%.0f s: %s%d Tode, laengste Zeit ohne Figur %.1f s"), Seconds, *All, Deaths, Longest));
					MMOTestRun::Check(P.GetActorLocation().Z > -20000.0 && !P.GetActorLocation().ContainsNaN(), TEXT("Figur steht noch in der Welt"), P.GetActorLocation().ToCompactString());
				}
				return Finish();
			}
		}

		bool Finish()
		{
			FMMOControls::Get() = Before;
			FMMOControls::Get().Save();
			MMOTestRun::End();
			return false;
		}
	};

	static FAutoConsoleCommandWithWorldAndArgs GMonkey(TEXT("MMO.Test.Monkey"), TEXT("Points at every button and then plays at random for some seconds, to find crashes. Arguments: seconds, seed."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
		{
			TSharedRef<FMonkey> Monkey = MakeShared<FMonkey>();
			Monkey->World = World;
			if (Args.Num() > 0) { Monkey->Seconds = FCString::Atof(*Args[0]); }
			Monkey->Dice.Initialize(Args.Num() > 1 ? FCString::Atoi(*Args[1]) : 1);
			MMOTestRun::Begin();
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Monkey](float Dt) { return Monkey->Tick(Dt); }));
		}));

	/** What only a server may do for the monkeys on the clients: travel, foes, things. */
	static FAutoConsoleCommand GHost(TEXT("MMO.Test.MonkeyHost"), TEXT("On a dedicated server: takes the players about, sets foes on them and gives them things, while MMO.Test.Monkey plays on the clients."), FConsoleCommandDelegate::CreateLambda([]()
	{
		TSharedRef<FRandomStream> Dice = MakeShared<FRandomStream>(5);
		TSharedRef<int32> Round = MakeShared<int32>(0);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Dice, Round](float)
		{
			UWorld* World = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts()) { if (Context.World() && Context.World()->IsGameWorld()) { World = Context.World(); } }
			if (!World) { return true; }
			TArray<AActor*> Places;
			TArray<AMMOPlayerCharacter*> Players;
			int32 Mobs = 0;
			for (TActorIterator<AActor> It(World); It; ++It)
			{
				if (It->IsA<AMMOPortal>() || It->IsA<AMMOVendor>() || It->IsA<AMMOMount>() || It->IsA<AMMOMobSpawner>() || It->IsA<AMMOResourceNode>()) { Places.Add(*It); }
				if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(*It)) { if (Player->GetController()) { Players.Add(Player); } }
				else { Mobs += It->IsA<AUnitBase>(); }
			}
			if (Players.IsEmpty() || Places.IsEmpty()) { return true; }
			++*Round;
			const AActor* Place = Places[Dice->RandHelper(Places.Num())]; // mostly together, so that they meet
			for (AMMOPlayerCharacter* Player : Players)
			{
				if (Player->IsMMODead()) { continue; }
				if (*Round % 3 == 0 && !Player->GetMount()) { Player->TeleportServer(Place->GetActorLocation() + FVector(Dice->FRandRange(-150.f, 150.f), Dice->FRandRange(-150.f, 150.f), 60.f)); }
				if (Mobs < 400 && *Round % 2 == 0)
				{
					UClass* Mob = LoadClass<AUnitBase>(nullptr, TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_Wolf.BP_MMOMob_Wolf_C"));
					AMMOMobSpawner::SpawnMob(World, Mob, Player->GetActorLocation() + FRotator(0.f, Dice->FRandRange(0.f, 360.f), 0.f).Vector() * 500.f + FVector(0, 0, 40), 2);
				}
				if (UMMOProfessionComponent* Work = Player->GetProfessions(); Work && Work->GetProfession() == EMMOProfession::None) { Work->Restore(EMMOProfession(Dice->RandRange(1, 4)), 100, {}); }
				if (UMMOInventoryComponent* Bag = Player->GetInventory(); Bag && Bag->ItemTable && Bag->GetBagCount() < 50)
				{
					const TArray<FName> Rows = Bag->ItemTable->GetRowNames();
					Bag->AddToBagById(Rows[Dice->RandHelper(Rows.Num())]);
				}
			}
			UE_LOG(LogMMO, Display, TEXT("MONKEYHOST %d: %d players at %s, %d mobs"), *Round, Players.Num(), *Place->GetName(), Mobs);
			return true;
		}), 3.f);
	}));
}

#endif
