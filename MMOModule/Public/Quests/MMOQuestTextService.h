// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Quests/MMOQuestTypes.h"
#include "Interfaces/IHttpRequest.h"
#include "MMOQuestTextService.generated.h"

/** Fired when quest text is ready (from any source). bSuccess=false means the template fallback was used. */
DECLARE_DELEGATE_ThreeParams(FOnMMOQuestTextReady, bool /*bSuccess*/, const FText& /*Title*/, const FText& /*Description*/);

/**
 * Produces quest Title/Description on request, dispatching on UMMOModuleSettings::QuestTextMode:
 *   Template    -> deterministic built-in text, returned synchronously (well, next tick via the delegate).
 *   GeminiFlash -> HTTP to Google's generateContent.
 *   LocalLLM    -> HTTP to an OpenAI-compatible local endpoint (Ollama/LM Studio).
 * Any LLM error, timeout, or missing config falls back to the template — the caller always gets text.
 *
 * A UGameInstanceSubsystem so it lives for the session and is reachable from the HUD and quest component.
 */
UCLASS()
class MMOMODULE_API UMMOQuestTextService : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	/** Generate text for a context; OnReady always fires (LLM result or template fallback). */
	void GenerateText(const FMMOQuestGenContext& Context, FOnMMOQuestTextReady OnReady);

	/** Convenience: the service for a world's game instance (may be null in early startup). */
	static UMMOQuestTextService* Get(const UObject* WorldContext);

private:
	void RequestGemini(const FMMOQuestGenContext& Context, const FString& ApiKey, FOnMMOQuestTextReady OnReady);
	void RequestLocal(const FMMOQuestGenContext& Context, FOnMMOQuestTextReady OnReady);
	void CompleteWithTemplate(const FMMOQuestGenContext& Context, FOnMMOQuestTextReady OnReady) const;

	/** Shared HTTP finish handler: extract the model text via Extractor, parse, else fall back. */
	void HandleHttpReply(FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bOk,
		FMMOQuestGenContext Context, FOnMMOQuestTextReady OnReady,
		TFunction<bool(const FString&, FString&)> Extractor);
};
