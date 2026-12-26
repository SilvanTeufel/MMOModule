// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/**
 * Language of the texts of this plugin: English, the source, or German. A new language is a new folder in
 * Content/Localization/MMOModule. The choice belongs to this computer (GameUserSettings.ini); without one the language of the
 * operating system counts. The language of the editor stays as it is.
 */
class MMOMODULE_API FMMOLanguage
{
public:
	/** Loads the chosen texts. Called by the interface when it starts. */
	static void Apply();
	/** Back to English, so that nobody edits translated texts in the editor afterwards. */
	static void Leave();
	/** The next of the languages there are. */
	static void Next();
	/** "en", "de" ... */
	static FString GetCurrent();
	/** The language in its own words: "Deutsch". */
	static FString GetLabel();
	static TArray<FString> GetAll();

private:
	static bool Load(const FString& Code);
};
