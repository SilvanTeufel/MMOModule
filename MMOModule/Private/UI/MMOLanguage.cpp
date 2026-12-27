// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOLanguage.h"
#include "Misc/CoreMisc.h"
#include "CoreGlobals.h"
#include "HAL/FileManager.h"
#include "Interfaces/IPluginManager.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "MMOLog.h"
#include "Settings/MMOModuleSettings.h"

namespace
{
	const TCHAR* Section = TEXT("MMOModule.Controls");
	FString Loaded; // empty: whatever the engine has loaded

	FString Folder()
	{
		const TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("MMOModule"));
		return Plugin ? Plugin->GetContentDir() / TEXT("Localization/MMOModule") : FString();
	}
}

TArray<FString> FMMOLanguage::GetAll()
{
	TArray<FString> Found, Out;
	IFileManager::Get().FindFiles(Found, *(Folder() / TEXT("*")), false, true);
	for (const FString& Code : Found) { if (FPaths::FileExists(Folder() / Code / TEXT("MMOModule.locres"))) { Out.Add(Code); } }
	Out.Sort();
	return Out;
}

bool FMMOLanguage::Load(const FString& Code)
{
	if (Code == Loaded) { return true; }
	FTextLocalizationResource Texts;
	if (!Texts.LoadFromFile(Folder() / Code / TEXT("MMOModule.locres"), 0))
	{
		UE_LOG(LogMMO, Warning, TEXT("No texts for language '%s'."), *Code);
		return false;
	}
	FTextLocalizationManager::Get().UpdateFromLocalizationResource(Texts);
	Loaded = Code;
	return true;
}

void FMMOLanguage::Apply()
{
	if (IsRunningDedicatedServer()) { return; }
	FString Code;
	if (!GConfig || !GConfig->GetString(Section, TEXT("Language"), Code, GGameUserSettingsIni) || Code.IsEmpty())
	{
		Code = UMMOModuleSettings::Get()->DefaultLanguage;
		if (Code.IsEmpty()) { Code = FInternationalization::Get().GetDefaultLanguage()->GetTwoLetterISOLanguageName(); }
	}
	Load(GetAll().Contains(Code) ? Code : FString(TEXT("en")));
}

void FMMOLanguage::Leave() { if (GIsEditor && !Loaded.IsEmpty()) { Load(TEXT("en")); } }

void FMMOLanguage::Next()
{
	const TArray<FString> All = GetAll();
	if (All.IsEmpty() || !Load(All[(All.IndexOfByKey(Loaded) + 1) % All.Num()])) { return; }
	if (GConfig)
	{
		GConfig->SetString(Section, TEXT("Language"), *Loaded, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

FString FMMOLanguage::GetCurrent() { return Loaded; }

FString FMMOLanguage::GetLabel()
{
	const FCulturePtr Culture = FInternationalization::Get().GetCulture(Loaded);
	return Culture ? Culture->GetNativeLanguage() : Loaded;
}
