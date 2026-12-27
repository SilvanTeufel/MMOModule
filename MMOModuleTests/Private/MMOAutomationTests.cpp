// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// Tools > Test Automation (Session Frontend), or headless: -ExecCmds="Automation RunTests MMOModule; Quit"

#include "CoreMinimal.h"
#include "Async/TaskGraphInterfaces.h"
#include "HAL/FileManager.h"
#include "Instances/MMOInstanceSubsystem.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Persistence/MMOSaveGamePersistence.h"
#include "Persistence/MMOPersistenceComponent.h"
#include "Persistence/MMORoster.h"
#include "Persistence/MMOCharacterState.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Engine/Engine.h"
#include "Input/MMOControls.h"
#include "Mass/MMOMovementFragments.h"
#include "Mass/MMOPlayerLocomotionProcessor.h"
#include "MMOTestRun.h"
#if WITH_EDITOR
#include "Editor.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	constexpr EAutomationTestFlags Flags = EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter;

	/** Where one second of this input takes a walker who looks along +X. */
	FVector WalkOneSecond(const FVector2f& Input, uint8 Buttons = 0, float ViewYaw = 0.f)
	{
		FMMOPlayerInputFragment In;
		In.InputVector = Input;
		In.ViewYaw = ViewYaw;
		In.Buttons = Buttons;
		FMMOLocomotionFragment Loco;
		Loco.bGrounded = true;
		Loco.bGroundKnown = true;
		FMMOLocomotionParamsFragment Params;
		FVector Location(0.f, 0.f, Params.HalfHeight);
		for (int32 i = 0; i < 50; ++i) { UMMOPlayerLocomotionProcessor::SimulateStep(In, Loco, Params, Location, 0.02f, nullptr, nullptr); }
		return Location;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOWalkDirections, "MMOModule.Locomotion.Directions", Flags)
bool FMMOWalkDirections::RunTest(const FString&)
{
	const FMMOLocomotionParamsFragment P;
	TestTrue(TEXT("forward"), WalkOneSecond({ 0.f, 1.f }).Equals(FVector(P.WalkSpeed, 0, P.HalfHeight), 2.0));
	TestTrue(TEXT("right"), WalkOneSecond({ 1.f, 0.f }).Equals(FVector(0, P.WalkSpeed, P.HalfHeight), 2.0));
	TestTrue(TEXT("left"), WalkOneSecond({ -1.f, 0.f }).Equals(FVector(0, -P.WalkSpeed, P.HalfHeight), 2.0));
	const FVector Back = WalkOneSecond({ 0.f, -1.f });
	TestTrue(TEXT("backwards, and slower"), Back.X < 0.0 && Back.X > -P.WalkSpeed && FMath::Abs(Back.Y) < 1.0);
	TestTrue(TEXT("diagonal is not faster"), FMath::Abs(WalkOneSecond({ 1.f, 1.f }).Size2D() - P.WalkSpeed) < 2.0);
	TestTrue(TEXT("no sprint backwards"), WalkOneSecond({ 0.f, -1.f }, uint8(EMMOInputButton::Sprint)).Equals(Back, 1.0));
	TestTrue(TEXT("a cheating input is clamped"), WalkOneSecond({ 0.f, 9.f }).X < P.WalkSpeed + 2.0);
	TestTrue(TEXT("follows the view"), WalkOneSecond({ 0.f, 1.f }, 0, 90.f).Equals(FVector(0, P.WalkSpeed, P.HalfHeight), 2.0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOControlsTable, "MMOModule.Controls.Bindings", Flags)
bool FMMOControlsTable::RunTest(const FString&)
{
	FMMOControls& Controls = FMMOControls::Get();
	const FMMOControls Before = Controls;
	Controls.ResetToDefaults();
	TSet<FKey> Seen;
	TSet<FString> Ids;
	for (int32 i = 0; i < int32(EMMOCommand::Count); ++i)
	{
		const FMMOCommandInfo& Info = FMMOControls::Info(EMMOCommand(i));
		TestTrue(FString::Printf(TEXT("%s has a key of its own"), Info.Id), Info.DefaultKey.IsValid() && !Seen.Contains(Info.DefaultKey));
		TestFalse(FString::Printf(TEXT("%s is a unique name"), Info.Id), Ids.Contains(Info.Id));
		TestTrue(FString::Printf(TEXT("%s can be bound again"), Info.Id), FMMOControls::CanBind(Info.DefaultKey));
		Seen.Add(Info.DefaultKey);
		Ids.Add(Info.Id);
	}
	const int32 Revision = Controls.GetRevision();
	Controls.SetKey(EMMOCommand::Jump, EKeys::W);
	TestTrue(TEXT("the new key is set"), Controls.GetKey(EMMOCommand::Jump) == EKeys::W);
	TestFalse(TEXT("its former command lost it"), Controls.GetKey(EMMOCommand::Forward).IsValid());
	TestTrue(TEXT("controllers notice"), Controls.GetRevision() != Revision);
	TestFalse(TEXT("the camera button is reserved"), FMMOControls::CanBind(EKeys::LeftMouseButton));
	TestFalse(TEXT("escape is reserved"), FMMOControls::CanBind(EKeys::Escape));
	Controls = Before;
	Controls.Save();
	return true;
}

// ---- Play tests: open a map, run a console test, collect what it reports -----------------------------------------

DEFINE_LATENT_AUTOMATION_COMMAND_THREE_PARAMETER(FMMOPlayTest, FAutomationTestBase*, Test, FString, Command, double, Limit);
bool FMMOPlayTest::Update()
{
	static bool bStarted = false;
	UWorld* World = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.World() && Context.World()->IsGameWorld() && Context.World()->HasBegunPlay()) { World = Context.World(); break; }
	}
	const double Waited = FPlatformTime::Seconds() - StartTime;
	if (!bStarted)
	{
		if (!World && Waited < 30.0) { return false; }
		if (!World) { Test->AddError(TEXT("the map did not start")); return true; }
		bStarted = true;
		GEngine->Exec(World, *Command);
		return false;
	}
	if (MMOTestRun::IsRunning() && Waited < Limit) { return false; }
	if (MMOTestRun::IsRunning()) { Test->AddError(FString::Printf(TEXT("not finished after %.0f s"), Limit)); }
	if (MMOTestRun::NumChecks() == 0) { Test->AddError(TEXT("nothing was checked")); }
	for (const FString& Failure : MMOTestRun::Failures()) { Test->AddError(Failure); }
	Test->AddInfo(FString::Printf(TEXT("%d checks"), MMOTestRun::NumChecks()));
	bStarted = false;
#if WITH_EDITOR
	if (GEditor) { GEditor->RequestEndPlayMap(); }
#endif
	return true;
}

/** The character of whoever runs the tests in their editor stays as it is. */
DEFINE_LATENT_AUTOMATION_COMMAND(FMMOSaveAgain);
bool FMMOSaveAgain::Update()
{
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.World() && Context.World()->IsGameWorld() && FPlatformTime::Seconds() - StartTime < 30.0) { return false; }
	}
	UMMOPersistenceComponent::SetSwitchedOff(false);
	return true;
}

static bool RunInMap(FAutomationTestBase& Test, const TCHAR* Map, const TCHAR* Command, double Limit, bool bSaves = false)
{
	UMMOPersistenceComponent::SetSwitchedOff(!bSaves);
	if (!Test.TestTrue(TEXT("map opens"), AutomationOpenMap(FString(TEXT("/MMOModule/MMOModule/Level/")) + Map))) { UMMOPersistenceComponent::SetSwitchedOff(false); return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FMMOPlayTest(&Test, Command, Limit));
	ADD_LATENT_AUTOMATION_COMMAND(FMMOSaveAgain());
	return true;
}

/** Opponents of the same strength meet at once, others only after waiting; groups stay together. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOMatching, "MMOModule.Arena.Matching", Flags)
bool FMMOMatching::RunTest(const FString&)
{
	using FEntry = UMMOInstanceSubsystem::FEntry;
	auto Make = [](int32 Num, int32 Size, float Rating, float Waited) { FEntry E; E.Num = Num; E.TeamSize = Size; E.Rating = Rating; E.Waited = Waited; return E; };
	TArray<int32> A, B;
	TestFalse(TEXT("one alone waits"), UMMOInstanceSubsystem::FindMatch({ Make(1, 1, 1500, 60) }, 1, A, B));
	TestTrue(TEXT("equals meet"), UMMOInstanceSubsystem::FindMatch({ Make(1, 1, 1500, 0), Make(1, 1, 1550, 0) }, 1, A, B));
	TestFalse(TEXT("unequal ones do not meet at once"), UMMOInstanceSubsystem::FindMatch({ Make(1, 1, 1500, 0), Make(1, 1, 1900, 0) }, 1, A, B));
	TestTrue(TEXT("but after a while"), UMMOInstanceSubsystem::FindMatch({ Make(1, 1, 1500, 40), Make(1, 1, 1900, 5) }, 1, A, B));
	TestFalse(TEXT("sizes do not mix"), UMMOInstanceSubsystem::FindMatch({ Make(1, 1, 1500, 0), Make(1, 2, 1500, 0) }, 1, A, B));
	TestTrue(TEXT("the nearest one is taken"), UMMOInstanceSubsystem::FindMatch({ Make(1, 1, 1500, 9), Make(1, 1, 1590, 0), Make(1, 1, 1510, 0) }, 1, A, B) && B.Num() == 1 && B[0] == 2);
	const TArray<FEntry> Threes = { Make(2, 3, 1500, 5), Make(1, 3, 1500, 1), Make(3, 3, 1520, 2) };
	TestTrue(TEXT("two and one against three"), UMMOInstanceSubsystem::FindMatch(Threes, 3, A, B));
	int32 Sum[2] = { 0, 0 };
	for (const int32 i : A) { Sum[0] += Threes[i].Num; }
	for (const int32 i : B) { Sum[1] += Threes[i].Num; }
	TestTrue(TEXT("full teams"), Sum[0] == 3 && Sum[1] == 3);
	TestFalse(TEXT("three pairs do not make two teams of three"), UMMOInstanceSubsystem::FindMatch({ Make(2, 3, 1500, 9), Make(2, 3, 1500, 9), Make(2, 3, 1500, 9) }, 3, A, B));
	return true;
}

/** Saves twice, destroys the file and expects the backup; then puts the backup back by hand. */
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOSaves, "MMOModule.Persistence.Backups", Flags)
bool FMMOSaves::RunTest(const FString&)
{
	UMMOSaveGamePersistence* Files = NewObject<UMMOSaveGamePersistence>();
	FMMOCharacterState State;
	State.AccountId = TEXT("AutomationTest") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString Slot = UMMOSaveGamePersistence::SlotNameFor(State.AccountId, State.CharacterId), File = UMMOSaveGamePersistence::FileOf(Slot);
	auto Save = [&](int32 Level) { State.Attributes.Level = Level; Files->SaveCharacter(State, FOnMMOSaved()); UMMOSaveGamePersistence::Flush(); };
	auto Load = [&]()
	{
		TSharedRef<int32> Level = MakeShared<int32>(INDEX_NONE);
		FMMOCharacterKey Key;
		Key.AccountId = State.AccountId; Key.CharacterId = State.CharacterId;
		Files->LoadCharacter(Key, FOnMMOCharacterLoaded::CreateLambda([Level](bool bOk, const FMMOCharacterState& Loaded) { *Level = bOk ? Loaded.Attributes.Level : -2; }));
		UMMOSaveGamePersistence::Flush();
		for (int32 i = 0; i < 200 && *Level == INDEX_NONE; ++i) { FTaskGraphInterface::Get().ProcessThreadUntilIdle(ENamedThreads::GameThread); FPlatformProcess::Sleep(0.005f); }
		return *Level;
	};
	TestEqual(TEXT("nothing there yet"), Load(), -2);
	Save(3);
	TestEqual(TEXT("saved and loaded"), Load(), 3);
	TestEqual(TEXT("no backup of the first file"), UMMOSaveGamePersistence::FindBackups(Slot).Num(), 0);
	Save(4);
	TestEqual(TEXT("the state before is kept"), UMMOSaveGamePersistence::FindBackups(Slot).Num(), 1);
	Save(5);
	TestEqual(TEXT("not again within the interval"), UMMOSaveGamePersistence::FindBackups(Slot).Num(), 1);
	TestEqual(TEXT("the newest counts"), Load(), 5);

	// Others look into the folder too: the file has to be a SaveGame from its first byte on.
	{
		TArray<uint8> Raw;
		FFileHelper::LoadFileToArray(Raw, *File);
		TestTrue(TEXT("begins like any SaveGame"), Raw.Num() > 100 && FMemory::Memcmp(Raw.GetData(), "GVAS", 4) == 0);
		TestTrue(TEXT("the engine can read it"), UGameplayStatics::LoadGameFromMemory(Raw) != nullptr);
		// The form before: magic and checksum in front.
		uint32 Tail[2];
		FMemory::Memcpy(Tail, Raw.GetData() + Raw.Num() - 8, 8);
		const uint32 Head[2] = { Tail[1], Tail[0] };
		TArray<uint8> Old(reinterpret_cast<const uint8*>(Head), 8);
		Old.Append(Raw.GetData(), Raw.Num() - 8);
		FFileHelper::SaveArrayToFile(Old, *File);
		TestEqual(TEXT("the old form is read"), Load(), 5);
		UMMOSaveGamePersistence::ConvertOldFiles();
		TArray<uint8> Now;
		FFileHelper::LoadFileToArray(Now, *File);
		TestTrue(TEXT("and converted without loss"), Now == Raw);
		AddExpectedError(TEXT("missing or damaged"), EAutomationExpectedErrorFlags::Contains, 3);
		Now.SetNum(Now.Num() / 2);
		FFileHelper::SaveArrayToFile(Now, *File);
		TestEqual(TEXT("half a file: the backup is used"), Load(), 3);
		FFileHelper::SaveArrayToFile(Raw, *File);
	}
	TArray<uint8> Bytes;
	FFileHelper::LoadFileToArray(Bytes, *File);
	if (!TestTrue(TEXT("a file is there"), Bytes.Num() > 100)) { return false; }
	Bytes[Bytes.Num() / 2] ^= 0xFF;
	FFileHelper::SaveArrayToFile(Bytes, *File);
	TestEqual(TEXT("damaged file: the backup is used"), Load(), 3);
	IFileManager::Get().Delete(*File);
	TestEqual(TEXT("missing file: the backup is used"), Load(), 3);
	const TArray<FString> Backups = UMMOSaveGamePersistence::FindBackups(Slot);
	TestTrue(TEXT("restored by hand"), Backups.Num() == 1 && UMMOSaveGamePersistence::RestoreBackup(Slot, Backups[0]));
	TestEqual(TEXT("and loaded"), Load(), 3);

	// Only what this test has written.
	IFileManager::Get().Delete(*File);
	for (const FString& Old : UMMOSaveGamePersistence::FindBackups(Slot)) { IFileManager::Get().Delete(*Old); }
	if (Backups.Num()) { IFileManager::Get().DeleteDirectory(*FPaths::GetPath(Backups[0])); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayControls, "MMOModule.Play.Controls", Flags)
bool FMMOPlayControls::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Controls"), 90.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayFeatures, "MMOModule.Play.Features", Flags)
bool FMMOPlayFeatures::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Features"), 240.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayZone, "MMOModule.Play.SleepingCamps", Flags)
bool FMMOPlayZone::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Talstadt"), TEXT("MMO.Test.Zone"), 90.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayVisuals, "MMOModule.Play.Visuals", Flags)
bool FMMOPlayVisuals::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Visuals abilities gear"), 240.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayWalls, "MMOModule.Play.Walls", Flags)
bool FMMOPlayWalls::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Talstadt"), TEXT("MMO.Test.Visuals walls"), 120.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayDungeon, "MMOModule.Play.Dungeon", Flags)
bool FMMOPlayDungeon::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Features dungeon"), 240.0); }

/** One test per weapon, so that they can run side by side. */
#define MMO_CLASS_TEST(Name) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayClass##Name, "MMOModule.Play.Classes." #Name, Flags) \
	bool FMMOPlayClass##Name::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Classes " #Name), 240.0); }
MMO_CLASS_TEST(Mage)
MMO_CLASS_TEST(Sword)
MMO_CLASS_TEST(Bow)
MMO_CLASS_TEST(Gun)
MMO_CLASS_TEST(Shield)
MMO_CLASS_TEST(Dagger)
MMO_CLASS_TEST(Healer)
MMO_CLASS_TEST(Rules)
MMO_CLASS_TEST(Races)
#undef MMO_CLASS_TEST

/** Points at everything and plays at random; other maps, other dice. */
#define MMO_MONKEY_TEST(Name, Map, Seed) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayMonkey##Name, "MMOModule.Play.Monkey." #Name, Flags) \
	bool FMMOPlayMonkey##Name::RunTest(const FString&) { return RunInMap(*this, TEXT(Map), TEXT("MMO.Test.Monkey 60 " #Seed), 180.0); }
MMO_MONKEY_TEST(Field, "Zone_Testgelaende", 1)
MMO_MONKEY_TEST(Valley, "Zone_Talstadt", 2)
#undef MMO_MONKEY_TEST

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayLook, "MMOModule.Play.Look", Flags)
bool FMMOPlayLook::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Look"), 120.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayPoses, "MMOModule.Play.Poses", Flags)
bool FMMOPlayPoses::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Look poses"), 120.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayEconomy, "MMOModule.Play.Economy.Trade", Flags)
bool FMMOPlayEconomy::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Talstadt"), TEXT("MMO.Test.Economy"), 180.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlaySets, "MMOModule.Play.Economy.Sets", Flags)
bool FMMOPlaySets::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Economy sets"), 120.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayPatrolField, "MMOModule.Play.Patrol.Field", Flags)
bool FMMOPlayPatrolField::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Patrol"), 200.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayPatrolValley, "MMOModule.Play.Patrol.Valley", Flags)
bool FMMOPlayPatrolValley::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Talstadt"), TEXT("MMO.Test.Patrol"), 200.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayBody, "MMOModule.Play.Body", Flags)
bool FMMOPlayBody::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Body"), 120.0); }

/** Level 1 against every kind of mob, and whether every attack hits. */
#define MMO_FIGHT_TEST(Name) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayFight##Name, "MMOModule.Play.Fight." #Name, Flags) \
	bool FMMOPlayFight##Name::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Fight balance hits " #Name), 420.0); }
MMO_FIGHT_TEST(Sword)
MMO_FIGHT_TEST(Mage)
MMO_FIGHT_TEST(Bow)
MMO_FIGHT_TEST(Gun)
MMO_FIGHT_TEST(Shield)
MMO_FIGHT_TEST(Dagger)
MMO_FIGHT_TEST(Healer)
MMO_FIGHT_TEST(Values)
#undef MMO_FIGHT_TEST

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayThreat, "MMOModule.Play.Threat", Flags)
bool FMMOPlayThreat::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Threat"), 200.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayCreator, "MMOModule.Play.Creator", Flags)
bool FMMOPlayCreator::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Creator"), 120.0); }

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayCharacters, "MMOModule.Play.Characters", Flags)
bool FMMOPlayCharacters::RunTest(const FString&)
{
	// It saves, plays and deletes characters. Never those of the person at this computer.
	if (!FCString::Strifind(FCommandLine::Get(), TEXT("saveddirsuffix="))) { AddInfo(TEXT("skipped: start the editor with -saveddirsuffix=<name>")); return true; }
	return RunInMap(*this, TEXT("Zone_Testgelaende"), TEXT("MMO.Test.Characters"), 240.0, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMORosterNames, "MMOModule.Persistence.Names", Flags)
bool FMMORosterNames::RunTest(const FString&)
{
	TestEqual(TEXT("capital letters"), FMMORoster::CleanName(TEXT("  anna  lena ")), FString(TEXT("Anna Lena")));
	TestEqual(TEXT("accents"), FMMORoster::CleanName(TEXT("örn-ulf")), FString(TEXT("Örn-Ulf")));
	for (const TCHAR* Bad : { TEXT(""), TEXT("ab"), TEXT("R2D2"), TEXT("<br>xx"), TEXT("abcdefghijklmnopq"), TEXT("- - -") }) { TestTrue(FString(TEXT("refused: ")) + Bad, FMMORoster::CleanName(Bad).IsEmpty()); }
	for (int32 i = 0; i < 200; ++i) { const FString Name = FMMORoster::SuggestName(); TestEqual(TEXT("a suggestion is a name"), FMMORoster::CleanName(Name), Name); }
	return true;
}

/** The places of the big zone, one test each. */
#define MMO_WORLD_TEST(Name) \
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMMOPlayWorld##Name, "MMOModule.Play.World." #Name, Flags) \
	bool FMMOPlayWorld##Name::RunTest(const FString&) { return RunInMap(*this, TEXT("Zone_Talstadt"), TEXT("MMO.Test.World " #Name), 300.0); }
MMO_WORLD_TEST(Solid)
MMO_WORLD_TEST(Onto)
MMO_WORLD_TEST(Mount)
MMO_WORLD_TEST(Ride)
MMO_WORLD_TEST(Camps)
MMO_WORLD_TEST(Inn)
MMO_WORLD_TEST(Guild)
MMO_WORLD_TEST(Gear)
MMO_WORLD_TEST(VR)
MMO_WORLD_TEST(Arena)
MMO_WORLD_TEST(Hospital)
MMO_WORLD_TEST(Dampfwerk)
MMO_WORLD_TEST(Krypta)
MMO_WORLD_TEST(Kristalllabor)
MMO_WORLD_TEST(Train)
#undef MMO_WORLD_TEST

#endif
