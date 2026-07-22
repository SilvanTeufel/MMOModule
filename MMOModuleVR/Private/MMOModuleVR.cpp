// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "MMOModuleVR.h"
#include "System/MMOViewModeSubsystem.h"
#include "Core/MMOTypes.h"

#define LOCTEXT_NAMESPACE "FMMOModuleVR"

DEFINE_LOG_CATEGORY(LogMMOVR);

void FMMOModuleVR::StartupModule()
{
	// M6 registers UMMOVRRigComponent here:
	//   UMMOViewModeSubsystem::RegisterViewModeProvider(EMMOViewMode::VR, UMMOVRRigComponent::StaticClass());
	// Until then the module loads and does nothing, so EMMOViewMode::VR stays unavailable
	// rather than half-working.
	UE_LOG(LogMMOVR, Log, TEXT("MMOModuleVR started (no rig registered yet — M6)."));
}

void FMMOModuleVR::ShutdownModule()
{
	UMMOViewModeSubsystem::UnregisterViewModeProvider(EMMOViewMode::VR);
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FMMOModuleVR, MMOModuleVR)
