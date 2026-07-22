// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Quests/MMOQuestTypes.h"
#include "MMOQuestTextLibrary.generated.h"

/**
 * Deterministic, dependency-free German quest text from a generation context. This is the always-on
 * default (and the fallback when an LLM provider is unset or fails). Deterministic on QuestId so a
 * quest reads the same every session and the editor "bake" is stable — pick from phrase banks by a
 * hash of the id, then fill in count / enemy / reward.
 */
UCLASS()
class MMOMODULE_API UMMOQuestTextLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Compose Title + Description for the given context. Always succeeds. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Quest")
	static void MakeTemplateText(const FMMOQuestGenContext& Context, FText& OutTitle, FText& OutDescription);

	/** The prompt handed to an LLM provider (Gemini / local) to generate quest text for a context. */
	static FString BuildLLMPrompt(const FMMOQuestGenContext& Context);

	/** Parse an LLM's plain-text reply ("Title: ...\nDescription: ...") into title/description. */
	static bool ParseLLMText(const FString& Reply, FText& OutTitle, FText& OutDescription);
};
