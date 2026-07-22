// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "MMOModuleSettings.generated.h"

class UDataTable;

/** Where quest Title/Description text comes from. */
UENUM(BlueprintType)
enum class EMMOQuestTextMode : uint8
{
	/** Deterministic built-in German templates (no external calls). Default. */
	Template,
	/** Google Gemini Flash via HTTP (needs GeminiApiKey). Falls back to Template on any failure. */
	GeminiFlash,
	/** A local OpenAI/Ollama-style HTTP endpoint (needs LocalLLMEndpoint). Falls back to Template. */
	LocalLLM
};

/**
 * Project settings for the MMO layer. Project Settings -> Plugins -> MMO Module.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "MMO Module"))
class MMOMODULE_API UMMOModuleSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	// ---- Zone -----------------------------------------------------------------------------

	/** Row struct: FMMOZoneRow. In production the backend supplies the same rows. */
	UPROPERTY(config, EditAnywhere, Category = "Zone", meta = (AllowedClasses = "/Script/Engine.DataTable"))
	TSoftObjectPtr<UDataTable> ZoneDirectory;

	/**
	 * Which zone this process serves. Overridden by -MMOZone=<id> on the command line, which is
	 * how the backend actually launches processes; this value is the editor/PIE default.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Zone")
	FName DefaultZoneId;

	/** Overridden by -MMOLayer=<n>. Layer N of a zone listens on BasePort + N. */
	UPROPERTY(config, EditAnywhere, Category = "Zone")
	int32 DefaultLayerIndex = 0;

	// ---- Persistence ----------------------------------------------------------------------

	/**
	 * Implements IMMOPersistenceProvider. SaveGame for development, HTTP for production.
	 * Soft class so the server never hard-links a provider it will not use.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Persistence", meta = (MustImplement = "/Script/MMOModule.MMOPersistenceProvider"))
	TSoftClassPtr<UObject> PersistenceProviderClass;

	/** How long a handoff ticket stays redeemable. Short by design. */
	UPROPERTY(config, EditAnywhere, Category = "Persistence", meta = (ClampMin = "5.0", ClampMax = "300.0"))
	float HandoffTicketTTLSeconds = 30.f;

	// ---- Quests / text generation ---------------------------------------------------------

	/** How quest text is produced. Template is safe/offline; the LLM modes fall back to it on failure. */
	UPROPERTY(config, EditAnywhere, Category = "Quests")
	EMMOQuestTextMode QuestTextMode = EMMOQuestTextMode::Template;

	/** Gemini API key (for QuestTextMode = GeminiFlash). Leave empty to stay on templates. */
	UPROPERTY(config, EditAnywhere, Category = "Quests")
	FString GeminiApiKey;

	/** Gemini model id used for generateContent. */
	UPROPERTY(config, EditAnywhere, Category = "Quests")
	FString GeminiModel = TEXT("gemini-flash-latest");

	/**
	 * Local LLM endpoint (for QuestTextMode = LocalLLM). An OpenAI-compatible chat/completions URL,
	 * e.g. http://localhost:11434/v1/chat/completions (Ollama) or an LM Studio server.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Quests")
	FString LocalLLMEndpoint = TEXT("http://localhost:11434/v1/chat/completions");

	/** Model name sent to the local endpoint. */
	UPROPERTY(config, EditAnywhere, Category = "Quests")
	FString LocalLLMModel = TEXT("llama3.1");

	/** Seconds to wait for an LLM reply before falling back to the template. */
	UPROPERTY(config, EditAnywhere, Category = "Quests", meta = (ClampMin = "1.0", ClampMax = "30.0"))
	float QuestTextTimeoutSeconds = 8.f;

	// ---- VR -------------------------------------------------------------------------------

	/** Row struct: FMMOVRHeadsetProfile. Needs a row named "Default" as fallback. */
	UPROPERTY(config, EditAnywhere, Category = "VR", meta = (AllowedClasses = "/Script/Engine.DataTable"))
	TSoftObjectPtr<UDataTable> VRHeadsetProfiles;

	// ---- Locomotion -----------------------------------------------------------------------

	/**
	 * Fixed simulation step, seconds. Client and server must agree exactly or reconciliation
	 * drifts permanently instead of only on packet loss. 1/62.5 s.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Locomotion", meta = (ClampMin = "0.008", ClampMax = "0.05"))
	float FixedStepSeconds = 0.016f;

	/** How many unacked input steps the client keeps for replay. ~13 covers 200 ms RTT. */
	UPROPERTY(config, EditAnywhere, Category = "Locomotion", meta = (ClampMin = "8", ClampMax = "128"))
	int32 InputRingBufferSize = 64;

	static const UMMOModuleSettings* Get() { return GetDefault<UMMOModuleSettings>(); }
};
