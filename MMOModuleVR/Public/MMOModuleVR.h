// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "Logging/LogMacros.h"

MMOMODULEVR_API DECLARE_LOG_CATEGORY_EXTERN(LogMMOVR, Log, All);

/**
 * Registers the VR rig with MMOModule's view-mode registry on startup.
 *
 * Excluded from the Server target via TargetAllowList in MMOModule.uplugin, which is what keeps
 * OpenXR off the dedicated server. When absent, EMMOViewMode::VR simply has no provider.
 */
class FMMOModuleVR : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	FDelegateHandle EngineReady, WorldMade;
};
