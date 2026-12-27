// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MMOSoundSet.generated.h"

class USoundBase;

USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOSoundTakes
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound") TArray<TObjectPtr<USoundBase>> Takes;
	/** Up and down from 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Sound", meta = (ClampMin = "0", ClampMax = "0.5")) float PitchVariation = 0.06f;
};

/**
 * Recordings in place of the simple sounds the effects, tools and places refer to: every time one of several takes, and
 * never at quite the same pitch. See UMMOModuleSettings::SoundSet. Without a set, or for a sound that is not in it, the
 * simple one is heard.
 */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOSoundSet : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound") TMap<TObjectPtr<USoundBase>, FMMOSoundTakes> Sounds;

	static const UMMOSoundSet* Get();
	/** The take to play instead. Pitch is multiplied by the variation. */
	static USoundBase* Pick(USoundBase* Sound, float* Pitch = nullptr);
};
