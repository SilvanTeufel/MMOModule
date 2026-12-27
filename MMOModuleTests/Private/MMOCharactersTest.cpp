// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Characters makes a second character by typing its name, plays it, goes back to the first one and deletes the
// second. The world begins anew in between. Standalone or on a client; the place where the saves go must be empty.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Characters/MMOAppearance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Classes/MMOClassComponent.h"
#include "Components/WeaponComponent.h"
#include "Containers/Ticker.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerState.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "MMOLog.h"
#include "Inventory/MMOInventoryComponent.h"
#include "MMOTestRun.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "Persistence/MMOSaveGamePersistence.h"
#include "Progression/MMOProgressionComponent.h"
#include "UI/MMOHUD.h"

namespace MMOCharactersTest
{
	static int32 GStep = 0, GCount = 0;
	static double GSince = 0.0;
	static FGuid GFirst, GSecond;
	static bool GShots = false;
	static FString GSlot;
	static FMMOAppearance GLook;

	static AMMOPlayerController* PC()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)) { return Cast<AMMOPlayerController>(World->GetFirstPlayerController()); }
		}
		return nullptr;
	}
	static double GListed = 0.0;
	static void Next() { ++GStep; GSince = FPlatformTime::Seconds(); }
	static void Shot() { if (GShots) { PC()->ConsoleCommand(TEXT("Shot showui")); } }

	static bool Tick(float)
	{
		AMMOPlayerController* Player = PC();
		AMMOPlayerCharacter* Me = Player ? Cast<AMMOPlayerCharacter>(Player->GetPawn()) : nullptr;
		UMMOPersistenceComponent* Saves = Me ? Me->GetPersistence() : nullptr;
		AMMOHUD* Hud = Player ? Cast<AMMOHUD>(Player->GetHUD()) : nullptr;
		const double Time = FPlatformTime::Seconds() - GSince;
		if (Time > 90.0)
		{
			MMOTestRun::Check(false, FString::Printf(TEXT("Schritt %d"), GStep), Saves ? FString::Printf(TEXT("%d Charaktere, %s, Oberflaeche %d, PlayerState %d, Kampf vor %.0f s"), Saves->GetRoster().Characters.Num(), *Saves->WhyStay().ToString(), Hud != nullptr, Me->GetPlayerState() != nullptr, Me->GetSyncedTimeSeconds() - Me->GetLastFightTime()) : TEXT("keine Figur"));
			MMOTestRun::End();
			return false;
		}
		if (!Saves || !Hud || !Me->GetPlayerState()) { return true; }
		const FMMORoster& Roster = Saves->GetRoster();
		const bool bServer = Me->HasAuthority();
		const FString Name = Me->GetPlayerState()->GetPlayerName();
		UWeaponComponent* Wallet = Me->GetWeaponComponent();
		switch (GStep)
		{
		case 0:
			// The list arrives a moment before the character itself is loaded, and until then the server ignores requests.
			if (Roster.Characters.Num() < 1 || !Saves->WhyStay().IsEmpty()) { GListed = 0.0; return true; }
			if (GListed == 0.0) { GListed = Time; }
			if (Time < 3.0 || Time - GListed < 1.0) { return true; }
			MMOTestRun::Check(true, TEXT("erster Charakter steht in der Liste"), Roster.Characters[0].Name);
			GFirst = Saves->GetCharacterId();
			{
				// A character of every class is waiting, and the class of the one that is played does not follow the weapon any more.
				const UMMOClassComponent* Classes = Me->GetClasses();
				TSet<FName> Offered;
				for (const FMMOCharacterEntry& One : Roster.Characters) { Offered.Add(One.Id == GFirst ? Classes->GetChosenClass() : One.ClassId); }
				MMOTestRun::Check(Roster.Characters.Num() == Classes->NumClasses() && Offered.Num() == Classes->NumClasses() && !Offered.Contains(NAME_None), TEXT("von jeder Klasse einer"), FString::Printf(TEXT("%d Charaktere, %d Klassen"), Roster.Characters.Num(), Offered.Num()));
				const FName Before = Classes->GetChosenClass();
				if (bServer) { for (const TCHAR* Item : { TEXT("staff_oak"), TEXT("bow_hunter") }) { Me->GetInventory()->EquipItem(Me->GetInventory()->GetItemDef(Item)); } }
				MMOTestRun::Check(!Before.IsNone() && Classes->GetCurrentClass() && Classes->GetCurrentClass()->Id == Before, TEXT("Klasse steht fest, egal welche Waffe"), Before.ToString());
				GCount = Roster.Characters.Num();
			}
			if (bServer) { Wallet->AddGold(7777 - Wallet->GetGold()); }
			Saves->Server_RenameCharacter(TEXT("alrik"));
			Hud->ToggleCharacters();
			Next();
			return true;
		case 1:
			if (Time < 3.0) { return true; }
			MMOTestRun::Check(Name == TEXT("Alrik") && Roster.Find(GFirst)->Name == Name, TEXT("umbenannt"), Name);
			Hud->NotifyHitBoxClick(TEXT("chars_new"));
			// People, looks, class and name, one after the other.
			for (const TCHAR* Box : { TEXT("chars_race_1"), TEXT("chars_body_1"), TEXT("chars_step_01"), TEXT("chars_look_hair_2"), TEXT("chars_look_beard_4"), TEXT("chars_look_tattoo_3"), TEXT("chars_look_eyes_5"), TEXT("chars_look_height_7") }) { Hud->NotifyHitBoxClick(Box); }
			GLook = Hud->GetPickedLook();
			MMOTestRun::Check(GLook.Body == 2 && GLook.Hair == 2 && GLook.Beard == 4 && GLook.Tattoo == 3 && GLook.Eyes == 5 && GLook.Height == 7, TEXT("Aussehen ausgesucht"), FString());
			Next();
			return true;
		case 2:
			if (Time < 1.5) { return true; }
			Shot();
			Next();
			return true;
		case 3:
			if (Time < 1.0) { return true; }
			Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Enter, IE_Pressed, 1.f)); // on to the last step
			// By the keyboard, as a player does it.
			for (const FKey& Key : { EKeys::B, EKeys::X, EKeys::BackSpace, EKeys::R, EKeys::E, EKeys::N, EKeys::A }) { Player->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Pressed, 1.f)); }
			Hud->NotifyHitBoxClick(TEXT("chars_class_1"));
			Player->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Enter, IE_Pressed, 1.f));
			Next();
			return true;
		case 4:
			if (!Saves->GetCharacterId().IsValid() || Saves->GetCharacterId() == GFirst || Roster.Characters.Num() != GCount + 1 || !Roster.Find(Saves->GetCharacterId()) || (bServer && !Saves->HasLoaded()) || Name.Contains(TEXT("-"))) { return true; }
			GSecond = Saves->GetCharacterId();
			MMOTestRun::Check(Name == TEXT("Brena") && (!bServer || (Wallet->GetGold() != 7777 && Me->GetProgression()->Level == 1)), TEXT("neuer Charakter faengt von vorn an"), FString::Printf(TEXT("%s, Gold %d"), *Name, Wallet->GetGold()));
			MMOTestRun::Check(Me->GetRace() && Me->GetRace()->Id == Me->GetClasses()->ClassSet->Races[1].Id && Me->GetClasses()->GetCurrentIndex() == 1, TEXT("Klasse und Rasse wie gewaehlt"),
				FString::Printf(TEXT("Rasse %s, Klasse %d"), Me->GetRace() ? *Me->GetRace()->Id.ToString() : TEXT("keine"), Me->GetClasses()->GetCurrentIndex()));
			{
				const UMMOAppearanceSet* Looks = UMMOAppearanceSet::Get();
				MMOTestRun::Check(Looks && Me->GetAppearance() == GLook && Me->GetMesh()->GetSkeletalMeshAsset() == Looks->Bodies[1].Mesh, TEXT("sieht aus wie im Creator"), GetNameSafe(Me->GetMesh()->GetSkeletalMeshAsset()));
			}
			if (bServer) { Me->GetProgression()->GrantXP(150); GSlot = Saves->GetSlotName(); }
			Next();
			return true;
		case 5:
			if (Time < 8.0 || !Saves->WhyStay().IsEmpty()) { return true; }
			Hud->ToggleCharacters();
			Hud->NotifyHitBoxClick(FName(TEXT("chars_play_") + GFirst.ToString(EGuidFormats::Digits)));
			Next();
			return true;
		case 6:
			if (Saves->GetCharacterId() != GFirst || Roster.Characters.Num() != GCount + 1 || (bServer && !Saves->HasLoaded()) || Name != TEXT("Alrik")) { return true; }
			MMOTestRun::Check(Me->GetAppearance() != GLook && Me->GetAppearance().IsSet() && Roster.Find(GSecond)->Appearance == GLook, TEXT("jeder hat sein eigenes Gesicht"), FString());
			MMOTestRun::Check(!Me->GetRace(), TEXT("der erste behaelt seine Gestalt"), FString());
			MMOTestRun::Check((!bServer || Wallet->GetGold() == 7777) && (!bServer || Roster.Find(GSecond)->Level == 2), TEXT("zurueck zum ersten, alles noch da"), FString::Printf(TEXT("Gold %d, zweiter Stufe %d"), Wallet->GetGold(), Roster.Find(GSecond)->Level));
			Next();
			return true;
		case 7:
			if (Time < 5.0) { return true; }
			Hud->ToggleCharacters();
			Next();
			return true;
		case 8:
			if (Time < 1.0) { return true; }
			Shot();
			Next();
			return true;
		case 9:
			if (Time < 1.0) { return true; }
			Hud->NotifyHitBoxClick(FName(TEXT("chars_delete_") + GSecond.ToString(EGuidFormats::Digits)));
			MMOTestRun::Check(Roster.Characters.Num() == GCount + 1, TEXT("Loeschen fragt nach"), FString());
			Hud->NotifyHitBoxClick(FName(TEXT("chars_delete_") + GSecond.ToString(EGuidFormats::Digits)));
			Next();
			return true;
		default:
			if (Time < 2.0) { return true; }
			UMMOSaveGamePersistence::Flush();
			MMOTestRun::Check(Roster.Characters.Num() == GCount && (!bServer || FPaths::FileExists(UMMOSaveGamePersistence::FileOf(GSlot))), TEXT("geloescht, die Datei bleibt"), GSlot);
			MMOTestRun::End();
			return false;
		}
	}

	static FAutoConsoleCommand GTest(TEXT("MMO.Test.Characters"), TEXT("Makes, plays and deletes a second character. 'shots' takes pictures."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		MMOTestRun::Begin();
		GShots = Args.Contains(TEXT("shots"));
		GStep = 0;
		GListed = 0.0;
		GSince = FPlatformTime::Seconds();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
	}));
}

#endif
