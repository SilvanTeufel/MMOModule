// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "MMOModuleVR.h"
#include "System/MMOViewModeSubsystem.h"
#include "Core/MMOTypes.h"
#include "Engine/World.h"
#include "Misc/CoreDelegates.h"
#include "MMOVRRigComponent.h"

#define LOCTEXT_NAMESPACE "FMMOModuleVR"

DEFINE_LOG_CATEGORY(LogMMOVR);

void FMMOModuleVR::StartupModule()
{
	UMMOViewModeSubsystem::RegisterViewModeProvider(EMMOViewMode::VR, UMMOVRRigComponent::StaticClass());
	// OpenXR takes the buttons only before a session starts: when the engine is ready, and again before every game, because
	// the end of a session forgets them.
	EngineReady = FCoreDelegates::OnPostEngineInit.AddLambda([]() { FMMOVRInput::Get().Create(); FMMOVRInput::Get().Attach(); });
	WorldMade = FWorldDelegates::OnPreWorldInitialization.AddLambda([](UWorld* World, const UWorld::InitializationValues)
	{
		if (World && World->IsGameWorld() && FMMOVRInput::Get().Context) { FMMOVRInput::Get().Attach(); }
	});
}

void FMMOModuleVR::ShutdownModule()
{
	FCoreDelegates::OnPostEngineInit.Remove(EngineReady);
	FWorldDelegates::OnPreWorldInitialization.Remove(WorldMade);
	FMMOVRInput::Get().Release();
	UMMOViewModeSubsystem::UnregisterViewModeProvider(EMMOViewMode::VR);
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FMMOModuleVR, MMOModuleVR)
