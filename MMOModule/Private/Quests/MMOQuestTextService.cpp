// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Quests/MMOQuestTextService.h"
#include "Engine/World.h"
#include "Quests/MMOQuestTextLibrary.h"
#include "Settings/MMOModuleSettings.h"
#include "HttpModule.h"
#include "Interfaces/IHttpResponse.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Engine/GameInstance.h"
#include "MMOLog.h"

UMMOQuestTextService* UMMOQuestTextService::Get(const UObject* WorldContext)
{
	if (!WorldContext)
	{
		return nullptr;
	}
	const UWorld* World = WorldContext->GetWorld();
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UMMOQuestTextService>() : nullptr;
}

void UMMOQuestTextService::CompleteWithTemplate(const FMMOQuestGenContext& Context, FOnMMOQuestTextReady OnReady) const
{
	FText Title, Desc;
	UMMOQuestTextLibrary::MakeTemplateText(Context, Title, Desc);
	OnReady.ExecuteIfBound(false, Title, Desc);
}

void UMMOQuestTextService::GenerateText(const FMMOQuestGenContext& Context, FOnMMOQuestTextReady OnReady)
{
	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();
	const EMMOQuestTextMode Mode = Settings ? Settings->QuestTextMode : EMMOQuestTextMode::Template;

	switch (Mode)
	{
	case EMMOQuestTextMode::GeminiFlash:
		if (Settings && !Settings->GeminiApiKey.IsEmpty())
		{
			RequestGemini(Context, Settings->GeminiApiKey, OnReady);
			return;
		}
		UE_LOG(LogMMO, Warning, TEXT("Quest text: GeminiFlash selected but no API key — using template."));
		break;
	case EMMOQuestTextMode::LocalLLM:
		if (Settings && !Settings->LocalLLMEndpoint.IsEmpty())
		{
			RequestLocal(Context, OnReady);
			return;
		}
		UE_LOG(LogMMO, Warning, TEXT("Quest text: LocalLLM selected but no endpoint — using template."));
		break;
	default:
		break;
	}
	CompleteWithTemplate(Context, OnReady);
}

void UMMOQuestTextService::HandleHttpReply(FHttpRequestPtr /*Req*/, FHttpResponsePtr Resp, bool bOk,
	FMMOQuestGenContext Context, FOnMMOQuestTextReady OnReady,
	TFunction<bool(const FString&, FString&)> Extractor)
{
	FString ModelText;
	if (bOk && Resp.IsValid() && Resp->GetResponseCode() >= 200 && Resp->GetResponseCode() < 300
		&& Extractor(Resp->GetContentAsString(), ModelText))
	{
		FText Title, Desc;
		// Seed with the template so a partial reply (only a title, say) still yields a full quest.
		UMMOQuestTextLibrary::MakeTemplateText(Context, Title, Desc);
		if (UMMOQuestTextLibrary::ParseLLMText(ModelText, Title, Desc))
		{
			UE_LOG(LogMMO, Log, TEXT("Quest text (LLM) for '%s': %s"), *Context.QuestId.ToString(), *Title.ToString());
			OnReady.ExecuteIfBound(true, Title, Desc);
			return;
		}
	}
	UE_LOG(LogMMO, Warning, TEXT("Quest text: LLM request failed (code %d) — using template."),
		Resp.IsValid() ? Resp->GetResponseCode() : 0);
	CompleteWithTemplate(Context, OnReady);
}

void UMMOQuestTextService::RequestGemini(const FMMOQuestGenContext& Context, const FString& ApiKey, FOnMMOQuestTextReady OnReady)
{
	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();
	const FString Model = (Settings && !Settings->GeminiModel.IsEmpty()) ? Settings->GeminiModel : TEXT("gemini-flash-latest");
	const FString Prompt = UMMOQuestTextLibrary::BuildLLMPrompt(Context);

	// Body: {"contents":[{"parts":[{"text":"..."}]}]}
	const TSharedRef<FJsonObject> Part = MakeShared<FJsonObject>();
	Part->SetStringField(TEXT("text"), Prompt);
	TArray<TSharedPtr<FJsonValue>> Parts; Parts.Add(MakeShared<FJsonValueObject>(Part));
	const TSharedRef<FJsonObject> Content = MakeShared<FJsonObject>();
	Content->SetArrayField(TEXT("parts"), Parts);
	TArray<TSharedPtr<FJsonValue>> Contents; Contents.Add(MakeShared<FJsonValueObject>(Content));
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetArrayField(TEXT("contents"), Contents);

	FString Body;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	FJsonSerializer::Serialize(Root, Writer);

	const FString Url = FString::Printf(
		TEXT("https://generativelanguage.googleapis.com/v1beta/models/%s:generateContent?key=%s"), *Model, *ApiKey);

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Url);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetContentAsString(Body);
	if (Settings) { Request->SetTimeout(Settings->QuestTextTimeoutSeconds); }

	// Extract candidates[0].content.parts[0].text
	auto Extract = [](const FString& Json, FString& Out) -> bool
	{
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		TSharedPtr<FJsonObject> Obj;
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return false;
		const TArray<TSharedPtr<FJsonValue>>* Candidates;
		if (!Obj->TryGetArrayField(TEXT("candidates"), Candidates) || Candidates->Num() == 0) return false;
		const TSharedPtr<FJsonObject> Cand = (*Candidates)[0]->AsObject();
		if (!Cand.IsValid()) return false;
		const TSharedPtr<FJsonObject> Content = Cand->GetObjectField(TEXT("content"));
		if (!Content.IsValid()) return false;
		const TArray<TSharedPtr<FJsonValue>>* Parts;
		if (!Content->TryGetArrayField(TEXT("parts"), Parts) || Parts->Num() == 0) return false;
		const TSharedPtr<FJsonObject> P0 = (*Parts)[0]->AsObject();
		return P0.IsValid() && P0->TryGetStringField(TEXT("text"), Out) && !Out.IsEmpty();
	};

	TWeakObjectPtr<UMMOQuestTextService> WeakThis(this);
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, Context, OnReady, Extract](FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bOk)
		{
			if (UMMOQuestTextService* Self = WeakThis.Get())
			{
				Self->HandleHttpReply(Req, Resp, bOk, Context, OnReady, Extract);
			}
		});
	Request->ProcessRequest();
}

void UMMOQuestTextService::RequestLocal(const FMMOQuestGenContext& Context, FOnMMOQuestTextReady OnReady)
{
	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();
	if (!Settings)
	{
		CompleteWithTemplate(Context, OnReady);
		return;
	}
	const FString Prompt = UMMOQuestTextLibrary::BuildLLMPrompt(Context);

	// OpenAI-compatible chat/completions body.
	const TSharedRef<FJsonObject> Msg = MakeShared<FJsonObject>();
	Msg->SetStringField(TEXT("role"), TEXT("user"));
	Msg->SetStringField(TEXT("content"), Prompt);
	TArray<TSharedPtr<FJsonValue>> Messages; Messages.Add(MakeShared<FJsonValueObject>(Msg));
	const TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("model"), Settings->LocalLLMModel);
	Root->SetArrayField(TEXT("messages"), Messages);
	Root->SetBoolField(TEXT("stream"), false);

	FString Body;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Body);
	FJsonSerializer::Serialize(Root, Writer);

	const TSharedRef<IHttpRequest, ESPMode::ThreadSafe> Request = FHttpModule::Get().CreateRequest();
	Request->SetURL(Settings->LocalLLMEndpoint);
	Request->SetVerb(TEXT("POST"));
	Request->SetHeader(TEXT("Content-Type"), TEXT("application/json"));
	Request->SetContentAsString(Body);
	Request->SetTimeout(Settings->QuestTextTimeoutSeconds);

	// Extract choices[0].message.content
	auto Extract = [](const FString& Json, FString& Out) -> bool
	{
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		TSharedPtr<FJsonObject> Obj;
		if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid()) return false;
		const TArray<TSharedPtr<FJsonValue>>* Choices;
		if (!Obj->TryGetArrayField(TEXT("choices"), Choices) || Choices->Num() == 0) return false;
		const TSharedPtr<FJsonObject> C0 = (*Choices)[0]->AsObject();
		if (!C0.IsValid()) return false;
		const TSharedPtr<FJsonObject> Message = C0->GetObjectField(TEXT("message"));
		return Message.IsValid() && Message->TryGetStringField(TEXT("content"), Out) && !Out.IsEmpty();
	};

	TWeakObjectPtr<UMMOQuestTextService> WeakThis(this);
	Request->OnProcessRequestComplete().BindLambda(
		[WeakThis, Context, OnReady, Extract](FHttpRequestPtr Req, FHttpResponsePtr Resp, bool bOk)
		{
			if (UMMOQuestTextService* Self = WeakThis.Get())
			{
				Self->HandleHttpReply(Req, Resp, bOk, Context, OnReady, Extract);
			}
		});
	Request->ProcessRequest();
}
