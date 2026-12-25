// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Items/MMOItemTypes.h"
#include "MMOEquipSounds.generated.h"

class USoundBase;

/** A set of sounds for putting equipment on. Which one is used is a project setting. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOEquipSounds : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") TMap<EMMOEquipSound, TObjectPtr<USoundBase>> Sounds;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") TObjectPtr<class USoundAttenuation> Attenuation;
};
