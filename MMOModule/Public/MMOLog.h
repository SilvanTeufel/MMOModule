// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Logging/LogMacros.h"

MMOMODULE_API DECLARE_LOG_CATEGORY_EXTERN(LogMMO, Log, All);

/** Zone lifecycle, handoff tickets, persistence. */
MMOMODULE_API DECLARE_LOG_CATEGORY_EXTERN(LogMMOZone, Log, All);

/** Locomotion, prediction, reconciliation. Verbose by design — gate with MMO.Pred.Debug. */
MMOMODULE_API DECLARE_LOG_CATEGORY_EXTERN(LogMMOPrediction, Log, All);
