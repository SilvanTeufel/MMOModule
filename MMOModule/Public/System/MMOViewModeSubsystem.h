// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "Core/MMOTypes.h"
#include "MMOViewModeSubsystem.generated.h"

class UActorComponent;

/**
 * Registry that lets MMOModuleVR plug in without MMOModule ever linking against it.
 *
 * The dependency only runs one way: MMOModuleVR -> MMOModule. If MMOModule linked back, the
 * TargetAllowList on the VR module would be worthless and the dedicated server would pull in
 * OpenXR. So the VR module registers its rig here from StartupModule instead.
 *
 * On a server build MMOModuleVR simply is not loaded, so EMMOViewMode::VR has no provider and
 * SpawnRigFor returns null. That is the whole mechanism — no #if, no scattered null checks.
 */
UCLASS()
class MMOMODULE_API UMMOViewModeSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	/** Called from a module's StartupModule. Last registration for a mode wins. */
	static void RegisterViewModeProvider(EMMOViewMode Mode, TSubclassOf<UActorComponent> RigClass);
	static void UnregisterViewModeProvider(EMMOViewMode Mode);

	UFUNCTION(BlueprintPure, Category = "MMO|View")
	static bool IsViewModeAvailable(EMMOViewMode Mode);

	/**
	 * Creates and registers the rig component for Mode on Pawn.
	 * Returns null when no provider is registered — check IsViewModeAvailable first if you
	 * need to know why.
	 */
	UActorComponent* SpawnRigFor(APawn* Pawn, EMMOViewMode Mode);

private:
	/** Static, not per-instance: providers are registered at module load, before any subsystem. */
	static TMap<EMMOViewMode, TSubclassOf<UActorComponent>>& GetProviderMap();
};
