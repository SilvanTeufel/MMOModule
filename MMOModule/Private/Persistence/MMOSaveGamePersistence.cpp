// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Persistence/MMOSaveGamePersistence.h"
#include "Async/Async.h"
#include "Economy/MMOAuctionTypes.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "MMOLog.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Persistence/MMOCharacterState.h"
#include "Persistence/MMORoster.h"
#include "Persistence/MMOSaveGame.h"
#include "Settings/MMOModuleSettings.h"
#include "Tasks/Pipe.h"

namespace
{
	/** Everything that touches the files goes through here, in order. */
	UE::Tasks::FPipe& Files()
	{
		static UE::Tasks::FPipe Pipe(TEXT("MMOSaveFiles"));
		return Pipe;
	}

	// Behind the bytes of the SaveGame: checksum, magic. Not before them: the file has to begin like any other SaveGame, because
	// RTSUnitTemplate looks into every .sav when a map opens, and the engine does not survive reading a foreign beginning.
	constexpr uint32 Magic = 0x4D4D4F53;

	void Seal(TArray<uint8>& Bytes)
	{
		const uint32 Tail[2] = { FCrc::MemCrc32(Bytes.GetData(), Bytes.Num()), Magic };
		Bytes.Append(reinterpret_cast<const uint8*>(Tail), sizeof(Tail));
	}

	/** As it was written until December 2026: magic and checksum before the SaveGame. */
	bool IsOldForm(const TArray<uint8>& Bytes)
	{
		uint32 First = 0;
		if (Bytes.Num() > 8) { FMemory::Memcpy(&First, Bytes.GetData(), sizeof(First)); }
		return First == Magic;
	}

	/** Takes the seal off. Without one the end may be missing: only accepted if bOld, when somebody restores a file by hand. */
	bool Unseal(TArray<uint8>& Bytes, bool bOld)
	{
		uint32 Seal[2] = {};
		const int32 Size = Bytes.Num() - int32(sizeof(Seal));
		if (Size <= 0) { return false; }
		if (IsOldForm(Bytes))
		{
			FMemory::Memcpy(Seal, Bytes.GetData(), sizeof(Seal));
			if (Seal[1] != FCrc::MemCrc32(Bytes.GetData() + sizeof(Seal), Size)) { return false; }
			Bytes.RemoveAt(0, sizeof(Seal));
			return true;
		}
		FMemory::Memcpy(Seal, Bytes.GetData() + Size, sizeof(Seal));
		if (Seal[1] != Magic) { return bOld; }
		if (Seal[0] != FCrc::MemCrc32(Bytes.GetData(), Size)) { return false; }
		Bytes.SetNum(Size);
		return true;
	}

	bool ReadFile(const FString& File, TArray<uint8>& Out, bool bOld)
	{
		return FFileHelper::LoadFileToArray(Out, *File, FILEREAD_Silent) && Unseal(Out, bOld);
	}

	FString Folder(const FString& Setting)
	{
		return FPaths::IsRelative(Setting) ? FPaths::Combine(FPaths::ProjectSavedDir(), Setting) : Setting;
	}
	FString BackupFolder(const FString& Slot) { return FPaths::Combine(Folder(UMMOModuleSettings::Get()->BackupDirectory), Slot); }

	/** On the file thread. Copies what is there now before it is replaced. */
	void BackUp(const FString& Slot, const FString& File, float Minutes, int32 Max)
	{
		IFileManager& Disk = IFileManager::Get();
		TArray<uint8> Known;
		if (Max <= 0 || !ReadFile(File, Known, false)) { return; } // a broken one is worth nothing
		const TArray<FString> Old = UMMOSaveGamePersistence::FindBackups(Slot);
		const FDateTime Now = FDateTime::UtcNow();
		if (Old.Num() && Minutes > 0.f && Now - Disk.GetTimeStamp(*Old[0]) < FTimespan::FromMinutes(Minutes)) { return; }
		const FString To = FPaths::Combine(BackupFolder(Slot), Now.ToString(TEXT("%Y%m%d-%H%M%S-%s")) + TEXT(".sav"));
		if (Disk.Copy(*To, *File) != COPY_OK) { UE_LOG(LogMMO, Error, TEXT("Persistence: no backup of '%s' could be written."), *Slot); return; }
		Disk.SetTimeStamp(*To, Now);
		for (int32 i = Max - 1; i < Old.Num(); ++i) { Disk.Delete(*Old[i]); }
	}

	void OnConsoleBackups(const TArray<FString>& Args)
	{
		if (Args.Num() < 1) { UE_LOG(LogMMO, Display, TEXT("MMO.Save.Backups <slot>")); return; }
		const TArray<FString> Found = UMMOSaveGamePersistence::FindBackups(Args[0]);
		for (int32 i = 0; i < Found.Num(); ++i) { UE_LOG(LogMMO, Display, TEXT("%d: %s"), i, *FPaths::GetBaseFilename(Found[i])); }
		if (Found.IsEmpty()) { UE_LOG(LogMMO, Display, TEXT("No backups of '%s'."), *Args[0]); }
	}
	void OnConsoleRestore(const TArray<FString>& Args)
	{
		const TArray<FString> Found = Args.Num() == 2 ? UMMOSaveGamePersistence::FindBackups(Args[0]) : TArray<FString>();
		const int32 Index = Args.Num() == 2 ? FCString::Atoi(*Args[1]) : INDEX_NONE;
		const bool bDone = Found.IsValidIndex(Index) && UMMOSaveGamePersistence::RestoreBackup(Args[0], Found[Index]);
		UE_LOG(LogMMO, Display, TEXT("%s"), bDone ? TEXT("Restored.") : TEXT("Nothing restored. MMO.Save.Restore <slot> <number from MMO.Save.Backups>"));
	}
	FAutoConsoleCommand BackupsCommand(TEXT("MMO.Save.Backups"), TEXT("Lists the backups of a character slot, newest first."), FConsoleCommandWithArgsDelegate::CreateStatic(&OnConsoleBackups));
	FAutoConsoleCommand RestoreCommand(TEXT("MMO.Save.Restore"), TEXT("Puts a backup back in place. The character must be offline."), FConsoleCommandWithArgsDelegate::CreateStatic(&OnConsoleRestore));
}

FString UMMOSaveGamePersistence::SlotNameFor(const FString& AccountId, const FGuid& CharacterId)
{
	// A single, stable slot per (account, character). Empty/invalid parts fall back to fixed tokens so
	// the local dev character always resolves to the SAME slot every session (a random id here would
	// silently create a fresh save on every launch — i.e. no persistence at all).
	const FString Acc = AccountId.IsEmpty() ? TEXT("LocalPlayer") : AccountId;
	const FString Id  = CharacterId.IsValid() ? CharacterId.ToString(EGuidFormats::Digits) : TEXT("default");
	return FPaths::MakeValidFileName(FString::Printf(TEXT("MMO_%s_%s"), *Acc, *Id).Replace(TEXT(" "), TEXT("_")), TEXT('_'));
}

FString UMMOSaveGamePersistence::FileOf(const FString& Slot)
{
	return FPaths::Combine(Folder(UMMOModuleSettings::Get()->SaveDirectory), Slot + TEXT(".sav"));
}

TArray<FString> UMMOSaveGamePersistence::FindBackups(const FString& Slot)
{
	TArray<FString> Found;
	const FString In = BackupFolder(FPaths::MakeValidFileName(Slot, TEXT('_')));
	IFileManager::Get().FindFiles(Found, *FPaths::Combine(In, TEXT("*.sav")), true, false);
	Found.Sort([](const FString& A, const FString& B) { return A > B; }); // the name is the time
	for (FString& File : Found) { File = FPaths::Combine(In, File); }
	return Found;
}

bool UMMOSaveGamePersistence::RestoreBackup(const FString& Slot, const FString& File)
{
	const FString To = FileOf(FPaths::MakeValidFileName(Slot, TEXT('_')));
	TArray<uint8> Bytes;
	Flush();
	if (!ReadFile(File, Bytes, true)) { return false; }
	Seal(Bytes);
	BackUp(Slot, To, 0.f, MAX_int32);
	return FFileHelper::SaveArrayToFile(Bytes, *To);
}

void UMMOSaveGamePersistence::ConvertOldFiles()
{
	const FString In = Folder(UMMOModuleSettings::Get()->SaveDirectory);
	TArray<FString> Found;
	IFileManager::Get().FindFiles(Found, *FPaths::Combine(In, TEXT("MMO_*.sav")), true, false);
	for (const FString& Name : Found)
	{
		const FString File = FPaths::Combine(In, Name), Fresh = File + TEXT(".new");
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *File, FILEREAD_Silent) || !IsOldForm(Bytes)) { continue; }
		bool bOk = Unseal(Bytes, false);
		if (bOk) { Seal(Bytes); bOk = FFileHelper::SaveArrayToFile(Bytes, *Fresh) && IFileManager::Get().Move(*File, *Fresh, true, true); }
		else { bOk = IFileManager::Get().Move(*(File + TEXT(".damaged")), *File, true, true); } // out of the way of those who read every .sav; the backups are used
		UE_LOG(LogMMO, Log, TEXT("Persistence: '%s' brought to the new form: %d"), *Name, bOk);
	}
}

void UMMOSaveGamePersistence::Flush()
{
	Files().WaitUntilEmpty();
}

/** Reads the file itself, then the backups from new to old. Take gets them on the game thread until it accepts one, and null if there is none. */
static void ReadSlot(const FString& Slot, TFunction<bool(USaveGame*)> Take)
{
	Files().Launch(UE_SOURCE_LOCATION, [Slot, File = UMMOSaveGamePersistence::FileOf(Slot), Take = MoveTemp(Take)]() mutable
	{
		TArray<TArray<uint8>> Found;
		TArray<uint8> Bytes;
		const bool bExists = IFileManager::Get().FileExists(*File);
		const bool bGood = ReadFile(File, Bytes, false);
		if (bGood) { Found.Add(MoveTemp(Bytes)); }
		TArray<FString> Old = UMMOSaveGamePersistence::FindBackups(Slot);
		for (int32 i = 0; i < FMath::Min(5, Old.Num()); ++i)
		{
			if (ReadFile(Old[i], Bytes, false)) { Found.Add(MoveTemp(Bytes)); }
		}
		AsyncTask(ENamedThreads::GameThread, [Slot, Found = MoveTemp(Found), bExists, bGood, Take = MoveTemp(Take)]()
		{
			for (int32 i = 0; i < Found.Num(); ++i)
			{
				if (!Take(UGameplayStatics::LoadGameFromMemory(Found[i]))) { continue; }
				if (i > 0 || !bGood) { UE_LOG(LogMMO, Error, TEXT("Persistence: the file of '%s' is missing or damaged, a backup is used."), *Slot); }
				return;
			}
			if (bExists) { UE_LOG(LogMMO, Error, TEXT("Persistence: '%s' is damaged and there is no intact backup."), *Slot); }
			Take(nullptr);
		});
	});
}

static void WriteSlot(const FString& Slot, USaveGame* Save, FOnMMOSaved OnSaved)
{
	TArray<uint8> Bytes;
	if (!UGameplayStatics::SaveGameToMemory(Save, Bytes))
	{
		UE_LOG(LogMMO, Error, TEXT("Persistence: slot '%s' could not be packed."), *Slot);
		OnSaved.ExecuteIfBound(false);
		return;
	}
	const UMMOModuleSettings* Settings = UMMOModuleSettings::Get();
	Files().Launch(UE_SOURCE_LOCATION, [Slot, File = UMMOSaveGamePersistence::FileOf(Slot), Bytes = MoveTemp(Bytes), Minutes = Settings->BackupIntervalMinutes, Max = Settings->MaxBackups, OnSaved]() mutable
	{
		Seal(Bytes);
		BackUp(Slot, File, Minutes, Max);
		const FString Fresh = File + TEXT(".new");
		const bool bOk = FFileHelper::SaveArrayToFile(Bytes, *Fresh) && IFileManager::Get().Move(*File, *Fresh, true, true);
		if (bOk) { UE_LOG(LogMMO, Log, TEXT("Persistence: saved slot '%s'."), *Slot); }
		else { UE_LOG(LogMMO, Error, TEXT("Persistence: FAILED to save slot '%s'. The state before it is still there."), *Slot); }
		if (OnSaved.IsBound()) { AsyncTask(ENamedThreads::GameThread, [OnSaved, bOk]() { OnSaved.ExecuteIfBound(bOk); }); }
	});
}

void UMMOSaveGamePersistence::LoadCharacter(const FMMOCharacterKey& Key, FOnMMOCharacterLoaded OnLoaded)
{
	const FString Slot = SlotNameFor(Key.AccountId, Key.CharacterId);
	ReadSlot(Slot, [Slot, OnLoaded](USaveGame* Read)
	{
		const UMMOSaveGame* Save = Cast<UMMOSaveGame>(Read);
		if (Save)
		{
			UE_LOG(LogMMO, Log, TEXT("Persistence: loaded slot '%s' (v%d, level %d, %d bag, from %s)."), *Slot, Save->State.SaveVersion, Save->State.Attributes.Level,
				Save->State.BagItemIds.Num(), *Save->State.SavedAt.ToString());
		}
		else if (!Read) { UE_LOG(LogMMO, Log, TEXT("Persistence: no save for slot '%s' (new character)."), *Slot); }
		if (Save || !Read) { OnLoaded.ExecuteIfBound(Save != nullptr, Save ? Save->State : FMMOCharacterState()); }
		return Save != nullptr;
	});
}

void UMMOSaveGamePersistence::SaveCharacter(const FMMOCharacterState& State, FOnMMOSaved OnSaved)
{
	UMMOSaveGame* Save = NewObject<UMMOSaveGame>();
	Save->State = State;
	WriteSlot(SlotNameFor(State.AccountId, State.CharacterId), Save, OnSaved);
}

static FString RosterSlot(const FMMOCharacterKey& Account) { return UMMOSaveGamePersistence::SlotNameFor(Account.AccountId, Account.CharacterId) + TEXT("_Roster"); }

void UMMOSaveGamePersistence::LoadRoster(const FMMOCharacterKey& Account, FOnMMORosterLoaded OnLoaded)
{
	ReadSlot(RosterSlot(Account), [OnLoaded](USaveGame* Read)
	{
		const UMMORosterSave* Save = Cast<UMMORosterSave>(Read);
		if (Save || !Read) { OnLoaded.ExecuteIfBound(Save ? Save->Roster : FMMORoster()); }
		return Save != nullptr;
	});
}

void UMMOSaveGamePersistence::SaveRoster(const FMMOCharacterKey& Account, const FMMORoster& Roster)
{
	UMMORosterSave* Save = NewObject<UMMORosterSave>();
	Save->Roster = Roster;
	WriteSlot(RosterSlot(Account), Save, FOnMMOSaved());
}

static const TCHAR* AuctionSlot = TEXT("MMO_AuctionHouse");

void UMMOSaveGamePersistence::LoadAuctions(FOnMMOAuctionsLoaded OnLoaded)
{
	ReadSlot(AuctionSlot, [OnLoaded](USaveGame* Read)
	{
		const UMMOAuctionSave* Save = Cast<UMMOAuctionSave>(Read);
		if (Save) { OnLoaded.ExecuteIfBound(true, Save->Book); }
		else if (!Read) { OnLoaded.ExecuteIfBound(!IFileManager::Get().FileExists(*FileOf(AuctionSlot)), FMMOAuctionBook()); }
		return Save != nullptr;
	});
}

void UMMOSaveGamePersistence::SaveAuctions(const FMMOAuctionBook& Book)
{
	UMMOAuctionSave* Save = NewObject<UMMOAuctionSave>();
	Save->Book = Book;
	WriteSlot(AuctionSlot, Save, FOnMMOSaved());
}

void IMMOPersistenceProvider::LoadAuctions(FOnMMOAuctionsLoaded OnLoaded) { OnLoaded.ExecuteIfBound(true, FMMOAuctionBook()); }
void IMMOPersistenceProvider::LoadRoster(const FMMOCharacterKey& Account, FOnMMORosterLoaded OnLoaded) { OnLoaded.ExecuteIfBound(FMMORoster()); }

void UMMOSaveGamePersistence::RequestHandoff(const FMMOCharacterKey& Key, FName TargetZoneId, FOnMMOHandoffReady OnReady)
{
	UE_LOG(LogMMO, Warning, TEXT("Persistence(SaveGame): RequestHandoff needs a provider that several servers share."));
	OnReady.ExecuteIfBound(false, FMMOHandoffTicket());
}

void UMMOSaveGamePersistence::RedeemTicket(const FGuid& Ticket, FOnMMOTicketRedeemed OnRedeemed)
{
	UE_LOG(LogMMO, Warning, TEXT("Persistence(SaveGame): RedeemTicket needs a provider that several servers share."));
	OnRedeemed.ExecuteIfBound(false, FMMOCharacterKey(), FMMOCharacterState());
}

void UMMOSaveGamePersistence::ReportPopulation(FName ZoneId, int32 LayerIndex, int32 PlayerCount)
{
	// No backend to inform; nothing to do.
}
