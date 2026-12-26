// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOLook.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/ConfigCacheIni.h"
#include "MMOLog.h"
#include "Settings/MMOModuleSettings.h"
#include "StereoRendering.h"

namespace
{
	const TCHAR* Section = TEXT("MMOModule.Controls");
	int32 Chosen = INDEX_NONE;
}

UMMOLookComponent::UMMOLookComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickInterval = 0.1f;
	PrimaryComponentTick.bTickEvenWhenPaused = true;
}

EMMOLook UMMOLookComponent::Get()
{
	if (Chosen == INDEX_NONE)
	{
		Chosen = int32(EMMOLook::Anime);
		if (GConfig) { GConfig->GetInt(Section, TEXT("Look"), Chosen, GGameUserSettingsIni); }
		Chosen = FMath::Clamp(Chosen, 0, int32(EMMOLook::Count) - 1);
	}
	return EMMOLook(Chosen);
}

void UMMOLookComponent::Set(EMMOLook Look)
{
	Chosen = FMath::Clamp(int32(Look), 0, int32(EMMOLook::Count) - 1);
	if (GConfig)
	{
		GConfig->SetInt(Section, TEXT("Look"), Chosen, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void UMMOLookComponent::Next() { Set(EMMOLook((int32(Get()) + 1) % int32(EMMOLook::Count))); }

FText UMMOLookComponent::GetLabel()
{
	switch (Get())
	{
	case EMMOLook::Soft:  return NSLOCTEXT("MMOHUD", "LookSoft", "light anime");
	case EMMOLook::Anime: return NSLOCTEXT("MMOHUD", "LookAnime", "anime");
	default:              return NSLOCTEXT("MMOHUD", "LookNatural", "natural");
	}
}

void UMMOLookComponent::BeginPlay()
{
	Super::BeginPlay();
	if (UMaterialInterface* Parent = UMMOModuleSettings::Get()->AnimeMaterial.LoadSynchronous())
	{
		Material = UMaterialInstanceDynamic::Create(Parent, this);
		// An actor of its own: a component of the interface would not count, that is a hidden actor.
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Process = GetWorld()->SpawnActor<APostProcessVolume>(Params);
		if (!Process) { return; }
		Process->bUnbound = true;
		Process->bEnabled = false;
		Process->Settings.AddBlendable(Material, 1.f);
	}
	else { UE_LOG(LogMMO, Warning, TEXT("No material for the anime look.")); }
	Refresh();
}

void UMMOLookComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Process) { Process->Destroy(); }
	Super::EndPlay(Reason);
}

void UMMOLookComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	Refresh();
}

void UMMOLookComponent::Refresh()
{
	const bool bHeadset = GEngine && GEngine->StereoRenderingDevice.IsValid() && GEngine->StereoRenderingDevice->IsStereoEnabled();
	const EMMOLook Wanted = Process && !bHeadset ? Get() : EMMOLook::Natural;
	if (Wanted == Shown) { return; }
	Shown = Wanted;
	Process->bEnabled = IsShown();
	Material->SetScalarParameterValue(TEXT("Amount"), Shown == EMMOLook::Soft ? 0.5f : 1.f);
}
