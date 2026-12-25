// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** What a running play test reports. The console commands log it, the automation tests read it. */
namespace MMOTestRun
{
	void Begin();
	void Check(bool bOk, const FString& Name, const FString& Note = FString());
	/** Logs the summary and MMO_RUN_DONE, which the scripts wait for. */
	void End(const FString& Note = FString());

	bool IsRunning();
	int32 NumChecks();
	const TArray<FString>& Failures();
}
