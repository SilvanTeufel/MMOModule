// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Persistence/MMOSaveGamePersistence.h"
#include "Persistence/MMOSaveGame.h"
#include "Persistence/MMOCharacterState.h"
#include "Kismet/GameplayStatics.h"
#include "MMOLog.h"

namespace
{
	int32 CountEquipped(const TArray<FName>& Ids)
	{
		int32 N = 0;
		for (const FName& Id : Ids) { if (!Id.IsNone()) ++N; }
		return N;
	}
}

FString UMMOSaveGamePersistence::SlotNameFor(const FString& AccountId, const FGuid& CharacterId)
{
	// A single, stable slot per (account, character). Empty/invalid parts fall back to fixed tokens so
	// the local dev character always resolves to the SAME slot every session (a random id here would
	// silently create a fresh save on every launch — i.e. no persistence at all).
	const FString Acc = AccountId.IsEmpty() ? TEXT("LocalPlayer") : AccountId;
	const FString Id  = CharacterId.IsValid() ? CharacterId.ToString(EGuidFormats::Digits) : TEXT("default");
	FString Slot = FString::Printf(TEXT("MMO_%s_%s"), *Acc, *Id);
	// Slot names become file names; keep them filesystem-safe.
	Slot.ReplaceInline(TEXT(" "), TEXT("_"));
	return Slot;
}

void UMMOSaveGamePersistence::LoadCharacter(const FMMOCharacterKey& Key, FOnMMOCharacterLoaded OnLoaded)
{
	const FString Slot = SlotNameFor(Key.AccountId, Key.CharacterId);

	if (!UGameplayStatics::DoesSaveGameExist(Slot, 0))
	{
		UE_LOG(LogMMO, Log, TEXT("Persistence: no save for slot '%s' (new character)."), *Slot);
		OnLoaded.ExecuteIfBound(false, FMMOCharacterState());
		return;
	}

	UMMOSaveGame* Save = Cast<UMMOSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, 0));
	if (!Save)
	{
		UE_LOG(LogMMO, Warning, TEXT("Persistence: slot '%s' exists but did not load as UMMOSaveGame."), *Slot);
		OnLoaded.ExecuteIfBound(false, FMMOCharacterState());
		return;
	}

	UE_LOG(LogMMO, Log, TEXT("Persistence: loaded slot '%s' (v%d, level %d, %d equipped, %d bag)."),
		*Slot, Save->State.SaveVersion, Save->State.Attributes.Level,
		CountEquipped(Save->State.EquippedItemIds), Save->State.BagItemIds.Num());
	OnLoaded.ExecuteIfBound(true, Save->State);
}

void UMMOSaveGamePersistence::SaveCharacter(const FMMOCharacterState& State, FOnMMOSaved OnSaved)
{
	const FString Slot = SlotNameFor(State.AccountId, State.CharacterId);

	UMMOSaveGame* Save = Cast<UMMOSaveGame>(UGameplayStatics::CreateSaveGameObject(UMMOSaveGame::StaticClass()));
	if (!Save)
	{
		OnSaved.ExecuteIfBound(false);
		return;
	}
	Save->State = State;

	const bool bOk = UGameplayStatics::SaveGameToSlot(Save, Slot, 0);
	UE_LOG(LogMMO, Log, TEXT("Persistence: %s slot '%s' (level %d, %d equipped, %d bag)."),
		bOk ? TEXT("saved") : TEXT("FAILED to save"), *Slot, State.Attributes.Level,
		CountEquipped(State.EquippedItemIds), State.BagItemIds.Num());
	OnSaved.ExecuteIfBound(bOk);
}

void UMMOSaveGamePersistence::RequestHandoff(const FMMOCharacterKey& Key, FName TargetZoneId, FOnMMOHandoffReady OnReady)
{
	// Cross-zone handoff has no meaning for local files — a single process serves every zone in dev.
	UE_LOG(LogMMO, Warning, TEXT("Persistence(SaveGame): RequestHandoff is unsupported (single-zone dev provider)."));
	OnReady.ExecuteIfBound(false, FMMOHandoffTicket());
}

void UMMOSaveGamePersistence::RedeemTicket(const FGuid& Ticket, FOnMMOTicketRedeemed OnRedeemed)
{
	UE_LOG(LogMMO, Warning, TEXT("Persistence(SaveGame): RedeemTicket is unsupported (single-zone dev provider)."));
	OnRedeemed.ExecuteIfBound(false, FMMOCharacterKey(), FMMOCharacterState());
}

void UMMOSaveGamePersistence::ReportPopulation(FName ZoneId, int32 LayerIndex, int32 PlayerCount)
{
	// No backend to inform; nothing to do.
}
