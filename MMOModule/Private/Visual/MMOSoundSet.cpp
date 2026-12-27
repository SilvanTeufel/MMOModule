// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Visual/MMOSoundSet.h"
#include "Settings/MMOModuleSettings.h"
#include "Sound/SoundBase.h"
#include "Misc/PackageName.h"
#include "UObject/StrongObjectPtr.h"

const UMMOSoundSet* UMMOSoundSet::Get()
{
	// Loaded once and kept: it is asked for with every sound.
	static TStrongObjectPtr<UMMOSoundSet> Kept;
	static FSoftObjectPath From;
	const FSoftObjectPath Wanted = UMMOModuleSettings::Get()->SoundSet.ToSoftObjectPath();
	if (Wanted != From)
	{
		From = Wanted;
		// A package without the recordings has no such file, and that is no mistake.
		Kept.Reset(Wanted.IsValid() && FPackageName::DoesPackageExist(Wanted.GetLongPackageName()) ? Cast<UMMOSoundSet>(Wanted.TryLoad()) : nullptr);
	}
	return Kept.Get();
}

USoundBase* UMMOSoundSet::Pick(USoundBase* Sound, float* Pitch)
{
	const UMMOSoundSet* Set = Sound ? Get() : nullptr;
	const FMMOSoundTakes* Found = Set ? Set->Sounds.Find(Sound) : nullptr;
	if (!Found || Found->Takes.IsEmpty()) { return Sound; }
	USoundBase* Take = Found->Takes[FMath::RandHelper(Found->Takes.Num())];
	if (!Take) { return Sound; }
	if (Pitch) { *Pitch *= FMath::FRandRange(1.f - Found->PitchVariation, 1.f + Found->PitchVariation); }
	return Take;
}
