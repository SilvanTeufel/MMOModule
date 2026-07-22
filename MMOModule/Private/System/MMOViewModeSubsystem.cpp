// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "System/MMOViewModeSubsystem.h"
#include "GameFramework/Pawn.h"
#include "Components/ActorComponent.h"
#include "MMOLog.h"

TMap<EMMOViewMode, TSubclassOf<UActorComponent>>& UMMOViewModeSubsystem::GetProviderMap()
{
	// Function-local static: providers register during module startup, which happens before
	// any subsystem instance exists and before static initialisation order is guaranteed.
	static TMap<EMMOViewMode, TSubclassOf<UActorComponent>> Providers;
	return Providers;
}

void UMMOViewModeSubsystem::RegisterViewModeProvider(EMMOViewMode Mode, TSubclassOf<UActorComponent> RigClass)
{
	if (!RigClass)
	{
		UE_LOG(LogMMO, Warning, TEXT("RegisterViewModeProvider: null rig class for mode %d, ignored."), static_cast<int32>(Mode));
		return;
	}

	GetProviderMap().Add(Mode, RigClass);
	UE_LOG(LogMMO, Log, TEXT("View mode %d provided by %s."), static_cast<int32>(Mode), *RigClass->GetName());
}

void UMMOViewModeSubsystem::UnregisterViewModeProvider(EMMOViewMode Mode)
{
	GetProviderMap().Remove(Mode);
}

bool UMMOViewModeSubsystem::IsViewModeAvailable(EMMOViewMode Mode)
{
	return GetProviderMap().Contains(Mode);
}

UActorComponent* UMMOViewModeSubsystem::SpawnRigFor(APawn* Pawn, EMMOViewMode Mode)
{
	if (!Pawn)
	{
		return nullptr;
	}

	const TSubclassOf<UActorComponent>* RigClass = GetProviderMap().Find(Mode);
	if (!RigClass || !*RigClass)
	{
		return nullptr;
	}

	UActorComponent* Rig = NewObject<UActorComponent>(Pawn, *RigClass);
	Rig->RegisterComponent();
	return Rig;
}
