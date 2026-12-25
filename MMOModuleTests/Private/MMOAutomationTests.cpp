// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// Tools > Test Automation (Session Frontend), or headless: -ExecCmds="Automation RunTests MMOModule; Quit"

#include "CoreMinimal.h"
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

static bool RunInMap(FAutomationTestBase& Test, const TCHAR* Map, const TCHAR* Command, double Limit)
{
	if (!Test.TestTrue(TEXT("map opens"), AutomationOpenMap(FString(TEXT("/MMOModule/MMOModule/Level/")) + Map))) { return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FMMOPlayTest(&Test, Command, Limit));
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

#endif
