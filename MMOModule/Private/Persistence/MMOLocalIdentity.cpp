// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Persistence/MMOLocalIdentity.h"
#include "UObject/Package.h"
#include "Engine/World.h"
#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

FString UMMOLocalIdentity::Get(const UWorld& World)
{
	const UPackage* Package = World.GetOutermost();
	const int32 Instance = Package ? Package->GetPIEInstanceID() : INDEX_NONE;
	FString Given;
	if (FParse::Value(FCommandLine::Get(), TEXT("MMOAccount="), Given) && !Given.IsEmpty())
	{
		return Instance > 0 ? FString::Printf(TEXT("%s#%d"), *Given, Instance) : Given;
	}

	// The first free number belongs to this client until the process ends.
	static TMap<int32, FString> Known;
	static TArray<FPlatformProcess::FSemaphore*> Held; // released by the system at the end
	static int32 Next = 0;
	if (const FString* Secret = Known.Find(Instance)) { return *Secret; }
	for (; Next < 64; ++Next)
	{
		FPlatformProcess::FSemaphore* Lock = FPlatformProcess::NewInterprocessSynchObject(FString::Printf(TEXT("MMOModuleIdentity%d"), Next), true, 1);
		if (!Lock) { break; } // the platform has none, so there is one client
		if (Lock->TryLock(0)) { Held.Add(Lock); break; }
		FPlatformProcess::DeleteInterprocessSynchObject(Lock);
	}
	const FString Slot = FString::Printf(TEXT("MMOIdentity%d"), Next++);
	UMMOLocalIdentity* Identity = Cast<UMMOLocalIdentity>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
	if (!Identity || Identity->Secret.Len() < 32)
	{
		Identity = NewObject<UMMOLocalIdentity>();
		Identity->Secret = FGuid::NewGuid().ToString(EGuidFormats::Digits) + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UGameplayStatics::SaveGameToSlot(Identity, Slot, 0);
	}
	return Known.Add(Instance, Identity->Secret);
}
