// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "MMOTestRun.h"
#include "MMOLog.h"

namespace MMOTestRun
{
	static TArray<FString> GFailures;
	static int32 GChecks = 0;
	static int32 GRunning = 0; // one per window of a play session

	void Begin()
	{
		if (GRunning++ == 0) { GFailures.Reset(); GChecks = 0; }
	}

	void Check(bool bOk, const FString& Name, const FString& Note)
	{
		++GChecks;
		if (!bOk) { GFailures.Add(Name + TEXT(": ") + Note); }
		UE_LOG(LogMMO, Display, TEXT("MMO_TEST %s %s | %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *Name, *Note);
	}

	void End(const FString& Note)
	{
		GRunning = FMath::Max(0, GRunning - 1);
		UE_LOG(LogMMO, Display, TEXT("MMO_TEST_SUMMARY failed=%d of %d %s"), GFailures.Num(), GChecks, *Note);
		UE_LOG(LogMMO, Display, TEXT("MMO_RUN_DONE"));
	}

	bool IsRunning() { return GRunning > 0; }
	int32 NumChecks() { return GChecks; }
	const TArray<FString>& Failures() { return GFailures; }
}
