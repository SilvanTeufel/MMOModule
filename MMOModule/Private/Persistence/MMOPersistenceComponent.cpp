// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Persistence/MMOPersistenceComponent.h"
#include "Persistence/MMOPersistenceProvider.h"
#include "Persistence/MMOSaveGamePersistence.h"
#include "Persistence/MMOCharacterState.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Progression/MMOProgressionComponent.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Guild/MMOGuildComponent.h"
#include "Instances/MMOArenaComponent.h"
#include "Classes/MMOClassComponent.h"
#include "Status/MMOStatusComponent.h"
#include "Components/WeaponComponent.h"
#include "EngineUtils.h"
#include "Combat/MMODuelComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Trade/MMOTradeComponent.h"
#include "UI/MMOHUD.h"
#include "GameFramework/GameSession.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "NavigationSystem.h"
#include "Persistence/MMOLocalIdentity.h"
#include "PlayerState/MMOPlayerState.h"
#include "GameModes/MMOZoneGameMode.h"
#include "Settings/MMOModuleSettings.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "MMOLog.h"

namespace
{
	// Fixed identity for the local dev character so its save slot is the SAME every session. A random
	// FGuid::NewGuid() here would create a brand-new (empty) slot on every launch — i.e. no persistence.
	const FGuid GLocalDevCharacterId(0x4D4D4F43u, 0x68617231u, 0x00000000u, 0x00000001u);

	/** Tests always begin with a new character and leave nothing behind. */
	bool GSwitchedOff = false;
	bool IsSwitchedOff()
	{
		static const bool bOff = FParse::Param(FCommandLine::Get(), TEXT("MMONoSave"));
		return bOff || GSwitchedOff;
	}

	FName MapOf(const UObject* Context)
	{
		const UWorld* World = Context->GetWorld();
		return World ? FName(*UWorld::RemovePIEPrefix(World->GetOutermost()->GetName())) : NAME_None;
	}
}

UMMOPersistenceComponent::UMMOPersistenceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true); // for Server_Identify
}

void UMMOPersistenceComponent::Identify()
{
	if (Character && Character->GetLocalRole() == ROLE_AutonomousProxy && Character->IsLocallyControlled())
	{
		GetWorld()->GetTimerManager().ClearTimer(IdentifyTimer);
		Server_Identify(UMMOLocalIdentity::Get(*GetWorld()));
	}
}

void UMMOPersistenceComponent::Server_Identify_Implementation(const FString& Secret)
{
	if (!bKeyResolved && Secret.Len() >= 3 && Secret.Len() <= 200) { ClaimedId = FGuid::NewDeterministicGuid(TEXT("MMOIdentity:") + Secret); }
}

FString UMMOPersistenceComponent::GetSlotName() const
{
	return bKeyResolved ? UMMOSaveGamePersistence::SlotNameFor(AccountId, CharacterId) : FString();
}

void UMMOPersistenceComponent::TakeOver()
{
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		UMMOPersistenceComponent* Other = It->GetPersistence();
		if (*It == Character || !Other || !Other->bKeyResolved || Other->bReplaced || Other->AccountGuid != AccountGuid || Other->AccountId != AccountId) { continue; }
		// After a lost connection the old pawn stays for a while. Two that save the same character would copy items.
		UE_LOG(LogMMO, Log, TEXT("Persistence: the account of '%s' logged in again, the older login is closed."), *GetSlotName());
		Other->SaveNow();
		Other->bReplaced = true;
		AGameModeBase* Mode = GetWorld()->GetAuthGameMode();
		APlayerController* Old = Cast<APlayerController>(It->GetController());
		if (Mode && Mode->GameSession && Old && !Old->IsLocalController()) { Mode->GameSession->KickPlayer(Old, NSLOCTEXT("MMO", "LoggedInElsewhere", "Your character was logged in elsewhere.")); }
	}
}

void UMMOPersistenceComponent::BeginPlay()
{
	Super::BeginPlay();

	Character = Cast<AMMOPlayerCharacter>(GetOwner());
	if (Character && !GetOwner()->HasAuthority())
	{
		GetWorld()->GetTimerManager().SetTimer(IdentifyTimer, this, &UMMOPersistenceComponent::Identify, 0.5f, true, 0.1f);
	}
	if (!Character || !GetOwner()->HasAuthority())
	{
		return; // clients hold no authoritative state
	}

	// Load a little after spawn: the Mass entity (~3 s) and the attribute-init window (~6 s) must exist
	// first, and we want the load to win over that init (LoadDelaySeconds defaults past the window).
	GetWorld()->GetTimerManager().SetTimer(LoadTimer, this, &UMMOPersistenceComponent::LoadNow, FMath::Max(0.1f, LoadDelaySeconds), false);
}

void UMMOPersistenceComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Last chance to persist on logout / PIE stop / travel — but only if we have loaded, or we would
	// overwrite the real save with a half-initialised character.
	if (Character && GetOwner() && GetOwner()->HasAuthority() && bLoaded)
	{
		SaveNow();
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LoadTimer);
		World->GetTimerManager().ClearTimer(AutosaveTimer);
	}
	Super::EndPlay(EndPlayReason);
}

UObject* UMMOPersistenceComponent::MakeProvider(UObject* Outer)
{
	UClass* ProviderClass = nullptr;
	if (const UMMOModuleSettings* Settings = UMMOModuleSettings::Get())
	{
		if (!Settings->PersistenceProviderClass.IsNull())
		{
			ProviderClass = Settings->PersistenceProviderClass.LoadSynchronous();
		}
	}
	if (!ProviderClass || !ProviderClass->ImplementsInterface(UMMOPersistenceProvider::StaticClass()))
	{
		ProviderClass = UMMOSaveGamePersistence::StaticClass(); // development default
	}

	return NewObject<UObject>(Outer, ProviderClass);
}

IMMOPersistenceProvider* UMMOPersistenceComponent::GetProvider()
{
	if (ProviderObject)
	{
		return Cast<IMMOPersistenceProvider>(ProviderObject);
	}

	ProviderObject = MakeProvider(this);
	return Cast<IMMOPersistenceProvider>(ProviderObject);
}

void UMMOPersistenceComponent::ResolveKey()
{
	if (bKeyResolved)
	{
		return;
	}

	// Prefer the replicated identity the PlayerState carries (set from a redeemed handoff ticket in the
	// multi-zone build); fall back to a fixed local-dev identity so PIE/standalone always persists.
	AccountId = TEXT("LocalPlayer");
	CharacterId = GLocalDevCharacterId;

	bUsingSharedDevKey = true; // until a unique PlayerState identity says otherwise
	if (Character)
	{
		if (const AMMOPlayerState* PS = Character->GetPlayerState<AMMOPlayerState>())
		{
			if (!PS->AccountId.IsEmpty())
			{
				AccountId = PS->AccountId;
			}
			if (PS->CharacterId.IsValid())
			{
				CharacterId = PS->CharacterId;
				bUsingSharedDevKey = false; // real per-character slot; no sharing, safe for every player
				bGivenCharacter = true;
			}
			// No handoff ticket, but a platform account: one character per account. The Null platform is left out, its
			// ids change with every start and would leave a new save behind each time.
			else if (const FUniqueNetIdRepl& NetId = PS->GetUniqueId(); NetId.IsValid() && NetId.GetType() != FName(TEXT("NULL")))
			{
				AccountId = FString::Printf(TEXT("%s_%08x"), *NetId.GetType().ToString(), GetTypeHash(NetId.ToString()));
				CharacterId = FGuid::NewDeterministicGuid(NetId.GetType().ToString() + NetId.ToString());
				bUsingSharedDevKey = false;
			}
			else if (ClaimedId.IsValid())
			{
				AccountId = TEXT("Local");
				CharacterId = ClaimedId;
				bUsingSharedDevKey = false;
			}
		}
	}
	AccountGuid = CharacterId;
	bKeyResolved = true;
}

bool UMMOPersistenceComponent::AreSavesOff() { return IsSwitchedOff(); }

bool UMMOPersistenceComponent::ShouldPersist() const
{
	if (!Character || !GetOwner() || !GetOwner()->HasAuthority() || bReplaced || IsSwitchedOff())
	{
		return false;
	}
	// Never persist an AI-driven or unpossessed MMO character — only one a player actually owns.
	APlayerController* PC = Cast<APlayerController>(Character->GetController());
	if (!PC)
	{
		return false;
	}
	if (bUsingSharedDevKey)
	{
		// The fixed dev slot is single-character: restrict it to the primary local player so a second
		// player-controlled MMO character in the same world cannot overwrite the player's save.
		const UWorld* World = GetWorld();
		return World && PC->IsLocalController() && PC == World->GetFirstPlayerController();
	}
	return true; // unique key from the PlayerState — every character has its own slot
}

void UMMOPersistenceComponent::GatherState(FMMOCharacterState& Out) const
{
	Out = FMMOCharacterState();
	Out.SaveVersion = FMMOCharacterState::CurrentVersion;
	Out.SavedAt = FDateTime::UtcNow();
	Out.MapName = MapOf(this);
	Out.AccountId = AccountId;
	Out.CharacterId = CharacterId;

	if (const AMMOPlayerState* PS = Character ? Character->GetPlayerState<AMMOPlayerState>() : nullptr)
	{
		Out.CharacterName = PS->CharacterName;
	}
	if (const AMMOZoneGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AMMOZoneGameMode>() : nullptr)
	{
		Out.ZoneId = GM->ZoneId;
	}
	// Dungeons and arenas do not outlast a session.
	Out.Transform = Character->GetInstance() ? Character->GetReturnTransform() : Character->GetActorTransform();
	if (const UMMOArenaComponent* Arena = Character->GetArena())
	{
		for (const FMMOArenaRecord& Record : Arena->GetRecords()) { Out.Arena.Append({ Record.Rating, Record.Wins, Record.Losses }); }
	}

	if (const UMMOProgressionComponent* Prog = Character->GetProgression())
	{
		Out.Attributes.Level = Prog->Level;
		Out.Attributes.Experience = Prog->CurrentXP;
	}
	if (const UAttributeSetBase* Attr = Character->Attributes)
	{
		Out.Attributes.Health = Attr->GetHealth();
		Out.Attributes.MaxHealth = Attr->GetMaxHealth();
		Out.Attributes.Mana = Attr->GetMana();
		Out.Attributes.MaxMana = Attr->GetMaxMana();
	}
	if (const UMMOInventoryComponent* Inv = Character->GetInventory())
	{
		Out.EquippedItemIds = Inv->GetEquippedIds();
		Out.BagItemIds = Inv->GetBagItemIds();
	}
	Out.Supplies = Character->GetSupplies()->GetSupplies();
	Out.Profession = uint8(Character->GetProfessions()->GetProfession());
	Out.ProfessionSkill = Character->GetProfessions()->GetSkill();
	Out.Materials = Character->GetProfessions()->GetMaterials();
	if (const UMMOQuestComponent* Q = Character->GetQuests())
	{
		Out.Quests = Q->GetActiveQuestsSnapshot();
	}
	if (const UMMOTalentComponent* Tal = Character->GetTalents())
	{
		Out.TalentPoints = Tal->GetAvailablePointsSnapshot();
		Out.TalentRanks = Tal->GetRanksSnapshot();
		Out.TalentSpecs = Tal->GetSpecsSnapshot();
	}
	if (const UMMOClassComponent* Classes = Character->GetClasses()) { Classes->Save(Out.ClassTalents); Out.ClassId = Classes->GetChosenClass(); }
	Out.RaceId = Character->GetRace() ? Character->GetRace()->Id : FName();
	Out.Appearance = Character->GetAppearance();
	if (const UMMOStatusComponent* Status = Character->GetStatus()) { Status->SaveLong(Out.Buffs); }
	if (const UWeaponComponent* Wallet = Character->GetWeaponComponent())
	{
		Out.Gold = Wallet->GetGold();
		Out.HealPotions = Wallet->GetHealPotions();
		Out.ManaPotions = Wallet->GetManaPotions();
	}
	if (const UMMOAchievementComponent* Ach = Character->GetAchievements())
	{
		Ach->GetSnapshot(Out.AchievementsUnlocked, Out.AchTotalKills, Out.AchQuestsCompleted, Out.AchDuelsWon, Out.ActiveTitle);
	}
	if (const UMMOGuildComponent* G = Character->GetGuild())
	{
		EMMOGuildRank Rank; G->GetSnapshot(Out.GuildId, Out.GuildName, Rank); Out.GuildRank = (uint8)Rank;
	}
}

void UMMOPersistenceComponent::GiveStartPotions()
{
	UWeaponComponent* Wallet = Character ? Character->GetWeaponComponent() : nullptr;
	if (!Wallet) { return; }
	Wallet->AddHealPotions(UMMOModuleSettings::Get()->StartHealPotions);
	Wallet->AddManaPotions(UMMOModuleSettings::Get()->StartManaPotions);
}

void UMMOPersistenceComponent::GiveStartScrolls()
{
	const UMMOModuleSettings& Set = *UMMOModuleSettings::Get();
	if (Character && Character->GetInventory()->GetItemDef(Set.TeleportScroll).Consumable.IsValid()) { Character->GetSupplies()->Add(Set.TeleportScroll, Set.StartTeleportScrolls); }
}

void UMMOPersistenceComponent::DressPerson(const FMMOAppearance& Look)
{
	const UMMOAppearanceSet* Set = Character ? UMMOAppearanceSet::Get() : nullptr;
	// Whoever is older than the character creator gets a look that stays the same from now on.
	if (Set) { Character->SetAppearance(Look.IsSet() ? Look : Set->Roll(int32(GetTypeHash(CharacterId)), Character->GetRace())); }
}

void UMMOPersistenceComponent::ApplyState(const FMMOCharacterState& State)
{
	if (!Character)
	{
		return;
	}

	// Order matters: fold level + equipment into Default* FIRST (they raise MaxHealth/MaxMana), THEN set
	// the saved current health/mana clamped to those maxima.
	if (UMMOProgressionComponent* Prog = Character->GetProgression())
	{
		Prog->RestoreState(State.Attributes.Level, State.Attributes.Experience);
	}
	Character->SetRace(State.RaceId);
	DressPerson(State.Appearance);
	if (UMMOClassComponent* Classes = Character->GetClasses()) { Classes->ChooseClass(State.ClassId); } // before the weapon, which has to suit it
	if (UMMOInventoryComponent* Inv = Character->GetInventory())
	{
		Inv->RestoreState(State.EquippedItemIds, State.BagItemIds);
	}
	if (UMMOTalentComponent* Tal = Character->GetTalents())
	{
		Tal->RestoreTalents(State.TalentPoints, State.TalentRanks, State.TalentSpecs); // folds Vitality/Wisdom onto Default*
	}
	if (State.SaveVersion >= 2)
	{
		if (UMMOClassComponent* Classes = Character->GetClasses()) { Classes->Restore(State.ClassTalents); } // after the level, which gives the points
		if (UMMOStatusComponent* Status = Character->GetStatus()) { Status->RestoreLong(State.Buffs); } // after the equipment: a part of the maximum
		Character->GetSupplies()->Restore(State.Supplies);
		if (UMMOArenaComponent* Arena = Character->GetArena())
		{
			TArray<FMMOArenaRecord> Records;
			for (int32 i = 0; i + 2 < State.Arena.Num(); i += 3) { Records.Add({ State.Arena[i], State.Arena[i + 1], State.Arena[i + 2] }); }
			Arena->SetRecords(Records);
		}
		if (UWeaponComponent* Wallet = Character->GetWeaponComponent())
		{
			Wallet->AddGold(State.Gold - Wallet->GetGold());
			Wallet->AddHealPotions(State.HealPotions - Wallet->GetHealPotions());
			Wallet->AddManaPotions(State.ManaPotions - Wallet->GetManaPotions());
		}
	}
	if (State.SaveVersion < 3) { GiveStartPotions(); }
	if (State.SaveVersion < 5) { GiveStartScrolls(); }
	Character->GetProfessions()->Restore(EMMOProfession(State.Profession), State.ProfessionSkill, State.Materials);
	if (State.SaveVersion < 6) { Character->GetInventory()->GiveClassSets(State.SaveVersion >= 4); } // trousers and boots came with 6
	if (UMMOQuestComponent* Q = Character->GetQuests())
	{
		Q->RestoreQuests(State.Quests); // after inventory so Collect progress recomputes correctly
	}
	if (UMMOAchievementComponent* Ach = Character->GetAchievements())
	{
		Ach->RestoreState(State.AchievementsUnlocked, State.AchTotalKills, State.AchQuestsCompleted, State.AchDuelsWon, State.ActiveTitle);
	}
	if (UMMOGuildComponent* G = Character->GetGuild())
	{
		G->RestoreGuild(State.GuildId, State.GuildName, (EMMOGuildRank)State.GuildRank);
	}
	if (UAttributeSetBase* Attr = Character->Attributes)
	{
		const float MaxH = Attr->GetMaxHealth();
		const float MaxM = Attr->GetMaxMana();
		// A saved Health of 0 would read as death; clamp the floor to 1 so a load never spawns a corpse.
		if (State.Attributes.Health > 0.f && MaxH > 0.f)
		{
			Attr->SetAttributeHealth(FMath::Clamp(State.Attributes.Health, 1.f, MaxH));
		}
		if (MaxM > 0.f)
		{
			Attr->SetAttributeMana(FMath::Clamp(State.Attributes.Mana, 0.f, MaxM));
		}
	}

	// Through the movement simulation, not by moving the actor. Only onto the ground of the same map.
	if (UMMOModuleSettings::Get()->bRestoreLocation && !State.MapName.IsNone() && State.MapName == MapOf(this) && !Character->IsMMODead() && !Character->GetMount())
	{
		const UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
		FNavLocation Ground;
		if (Nav && Nav->ProjectPointToNavigation(State.Transform.GetLocation(), Ground, FVector(300.f, 300.f, 3000.f)))
		{
			Character->TeleportServer(Ground.Location + FVector(0.0, 0.0, Character->GetSimpleCollisionHalfHeight() + 5.0));
		}
	}
}

void UMMOPersistenceComponent::SetSwitchedOff(bool bOff)
{
	GSwitchedOff = bOff;
}

void UMMOPersistenceComponent::LoadNow()
{
	if (!Character || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	const APlayerController* PC = Cast<APlayerController>(Character->GetController());
	if (IsSwitchedOff() && PC)
	{
		HandleLoaded(false, FMMOCharacterState());
		return;
	}
	if (PC && !PC->IsLocalController() && !ClaimedId.IsValid() && !bKeyResolved && Waits++ < 10)
	{
		// The identity is still on its way. It does not come for platform accounts, but costs them nothing either.
		const FUniqueNetIdRepl NetId = PC->PlayerState ? PC->PlayerState->GetUniqueId() : FUniqueNetIdRepl();
		if (!NetId.IsValid() || NetId.GetType() == FName(TEXT("NULL")))
		{
			GetWorld()->GetTimerManager().SetTimer(LoadTimer, this, &UMMOPersistenceComponent::LoadNow, 0.5f, false);
			return;
		}
	}
	if (bLoading) { return; }
	ResolveKey();
	if (!ShouldPersist())
	{
		return; // not the persisted character (AI, or a non-primary holder of the shared dev slot)
	}
	TakeOver();
	bLoading = true;

	IMMOPersistenceProvider* Provider = GetProvider();
	if (!Provider)
	{
		UE_LOG(LogMMO, Warning, TEXT("Persistence: no provider resolved; character will not load/save."));
		return;
	}

	FMMOCharacterKey Key;
	Key.AccountId = AccountId;
	Key.CharacterId = AccountGuid;
	if (!bRosterKnown && !bGivenCharacter) { Provider->LoadRoster(Key, FOnMMORosterLoaded::CreateUObject(this, &UMMOPersistenceComponent::HandleRoster)); return; }
	Key.CharacterId = CharacterId;
	PlayingId = CharacterId;
	Provider->LoadCharacter(Key, FOnMMOCharacterLoaded::CreateUObject(this, &UMMOPersistenceComponent::HandleLoaded));
}

void UMMOPersistenceComponent::HandleLoaded(bool bSuccess, const FMMOCharacterState& State)
{
	bLoading = false;
	if (bSuccess)
	{
		ApplyState(State);
		UE_LOG(LogMMO, Log, TEXT("Persistence: applied loaded state (level %d, %d equipped, %d bag)."),
			State.Attributes.Level, State.EquippedItemIds.Num(), State.BagItemIds.Num());
	}
	else
	{
		UE_LOG(LogMMO, Log, TEXT("Persistence: no prior save — starting a fresh character."));
		const FMMOCharacterEntry* Fresh = Roster.Find(CharacterId);
		if (Fresh && Character && Character->GetClasses()) { Character->GetClasses()->ChooseClass(Fresh->ClassId); Character->SetRace(Fresh->RaceId); }
		DressPerson(Fresh ? Fresh->Appearance : FMMOAppearance());
		if (Character && Character->GetInventory()) { Character->GetInventory()->GiveStartItems(); Character->GetInventory()->GiveClassSets(); }
		GiveStartPotions();
		GiveStartScrolls();
	}

	if (!IsSwitchedOff() && Character && Character->GetClasses()) { Character->GetClasses()->SettleClass(); }

	const FMMOCharacterEntry* Entry = Roster.Find(CharacterId);
	FString Name = Entry && !Entry->Name.IsEmpty() ? Entry->Name : State.CharacterName;
	const APlayerState* Known = Character ? Character->GetPlayerState() : nullptr;
	// Without a platform the engine calls players after their computer. Nobody else has to read that.
	if (Name.IsEmpty() && bRosterKnown && Known && (!Known->GetUniqueId().IsValid() || Known->GetUniqueId().GetType() == FName(TEXT("NULL")))) { Name = FMMORoster::SuggestName(); }
	ShowName(Name);
	bLoaded = true; // even on "no save": the character is now the authoritative baseline to persist

	if (bKeyResolved && ShouldPersist()) { UpdateRoster(true); OfferClasses(); }

	// Start autosaving now that we have a safe baseline (never before load, or we'd clobber the save).
	if (AutosaveIntervalSeconds > 0.f && GetWorld())
	{
		GetWorld()->GetTimerManager().SetTimer(AutosaveTimer, this, &UMMOPersistenceComponent::SaveNow,
			AutosaveIntervalSeconds, true);
	}
}

void UMMOPersistenceComponent::SaveNow()
{
	if (!Character || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	if (!bLoaded)
	{
		// Refuse to persist before the initial load has established the baseline — otherwise a save
		// fired during the startup window would overwrite real progress with default stats.
		UE_LOG(LogMMO, Verbose, TEXT("Persistence: SaveNow skipped (not loaded yet)."));
		return;
	}
	ResolveKey();
	if (!ShouldPersist())
	{
		return;
	}

	IMMOPersistenceProvider* Provider = GetProvider();
	if (!Provider)
	{
		return;
	}

	FMMOCharacterState State;
	GatherState(State);
	Provider->SaveCharacter(State, FOnMMOSaved());
	UpdateRoster(false);
}

// ---- More than one character ------------------------------------------------------------------

void UMMOPersistenceComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UMMOPersistenceComponent, Roster, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOPersistenceComponent, PlayingId, COND_OwnerOnly);
}

void UMMOPersistenceComponent::HandleRoster(const FMMORoster& Loaded)
{
	bLoading = false;
	bRosterKnown = true;
	Roster = Loaded;
	if (Roster.Find(Roster.Chosen)) { CharacterId = Roster.Chosen; }
	LoadNow();
}

void UMMOPersistenceComponent::ShowName(const FString& Name)
{
	AMMOPlayerState* State = Character ? Character->GetPlayerState<AMMOPlayerState>() : nullptr;
	if (!State || Name.IsEmpty()) { return; }
	State->CharacterName = Name;
	State->SetPlayerName(Name); // group, trade, duel and nameplates all show this one
}

void UMMOPersistenceComponent::UpdateRoster(bool bWrite)
{
	IMMOPersistenceProvider* Provider = GetProvider();
	if (bGivenCharacter || !bRosterKnown || !Provider || !Character) { return; }
	FMMOCharacterEntry* Entry = Roster.Find(CharacterId);
	if (!Entry)
	{
		Entry = &Roster.Characters.AddDefaulted_GetRef();
		Entry->Id = CharacterId;
		bWrite = true;
	}
	const FMMOCharacterEntry Before = *Entry;
	const AMMOPlayerState* State = Character->GetPlayerState<AMMOPlayerState>();
	if (State) { Entry->Name = State->CharacterName.IsEmpty() ? State->GetPlayerName().Left(16) : State->CharacterName; }
	Entry->Level = Character->GetProgression() ? Character->GetProgression()->Level : 1;
	Entry->ClassIndex = Character->GetClasses() ? Character->GetClasses()->GetCurrentIndex() : INDEX_NONE;
	Entry->ClassId = Character->GetClasses() ? Character->GetClasses()->GetChosenClass() : FName();
	Entry->RaceId = Character->GetRace() ? Character->GetRace()->Id : FName();
	Entry->Appearance = Character->GetAppearance();
	Entry->MapName = MapOf(this);
	Entry->PlayedAt = FDateTime::UtcNow();
	Roster.Chosen = CharacterId;
	// Not with every autosave: the time alone is not worth a file.
	if (bWrite || Entry->Name != Before.Name || Entry->Level != Before.Level || Entry->ClassIndex != Before.ClassIndex || Entry->MapName != Before.MapName
		|| Entry->PlayedAt - Before.PlayedAt > FTimespan::FromMinutes(5.0))
	{
		FMMOCharacterKey Account;
		Account.AccountId = AccountId;
		Account.CharacterId = AccountGuid;
		Provider->SaveRoster(Account, Roster);
	}
}

void UMMOPersistenceComponent::OfferClasses()
{
	const UMMOClassComponent* Classes = Character ? Character->GetClasses() : nullptr;
	if (!UMMOModuleSettings::Get()->bCharacterPerClass || Roster.bOffered || bGivenCharacter || !bRosterKnown || !Classes) { return; }
	const TArray<FMMORace>& Races = Classes->ClassSet ? Classes->ClassSet->Races : TArray<FMMORace>();
	Roster.bOffered = true; // whoever deletes one does not want it back
	for (int32 i = 0; i < Classes->NumClasses() && Roster.Characters.Num() < FMMORoster::MaxCharacters; ++i)
	{
		const UMMOClassData* Data = Classes->GetClassData(i);
		if (!Data || Roster.Characters.ContainsByPredicate([Data](const FMMOCharacterEntry& One) { return One.ClassId == Data->Id; })) { continue; }
		FMMOCharacterEntry Entry;
		Entry.Id = FGuid::NewGuid();
		do { Entry.Name = FMMORoster::SuggestName(); } while (Roster.IsNameTaken(Entry.Name));
		Entry.ClassId = Data->Id;
		Entry.ClassIndex = i;
		Entry.RaceId = Races.Num() ? Races[i % Races.Num()].Id : FName();
		if (const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get()) { Entry.Appearance = Set->Roll(int32(GetTypeHash(Entry.Id)), Races.Num() ? &Races[i % Races.Num()] : nullptr); }
		Entry.MapName = MapOf(this);
		Roster.Characters.Add(Entry);
	}
	UpdateRoster(true);
}

FText UMMOPersistenceComponent::WhyStay() const
{
	if (!Character || IsSwitchedOff() || !PlayingId.IsValid() || Roster.Characters.IsEmpty()) { return NSLOCTEXT("MMO", "RosterOff", "No characters are saved here."); }
	if (Character->GetInstance()) { return NSLOCTEXT("MMO", "RosterInstance", "Leave the dungeon or arena first."); }
	if (Character->GetSyncedTimeSeconds() - Character->GetLastFightTime() < 6.f || (Character->GetDuel() && Character->GetDuel()->IsDueling())) { return NSLOCTEXT("MMO", "RosterFight", "Not during a fight."); }
	if (Character->GetTrade() && Character->GetTrade()->IsTrading()) { return NSLOCTEXT("MMO", "RosterTrade", "Finish the trade first."); }
	return FText();
}

void UMMOPersistenceComponent::Reenter(const FGuid& Id)
{
	SaveNow();
	Roster.Chosen = Id;
	FMMOCharacterKey Account;
	Account.AccountId = AccountId;
	Account.CharacterId = AccountGuid;
	GetProvider()->SaveRoster(Account, Roster);
	bReplaced = true; // from here on this pawn must not write over the choice
	Client_Reenter();
}

void UMMOPersistenceComponent::Client_Reenter_Implementation()
{
	APlayerController* Player = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (!Player) { return; }
	UE_LOG(LogMMO, Log, TEXT("Persistence: coming back with another character."));
	if (GetNetMode() == NM_Client) { Player->ConsoleCommand(TEXT("reconnect")); }
	else if (GetNetMode() == NM_ListenServer) { GetWorld()->ServerTravel(MapOf(this).ToString() + TEXT("?listen")); }
	else { UGameplayStatics::OpenLevel(this, MapOf(this)); }
}

void UMMOPersistenceComponent::Client_Refused_Implementation(const FText& Why)
{
	const APlayerController* Player = Character ? Cast<APlayerController>(Character->GetController()) : nullptr;
	if (AMMOHUD* Hud = Player ? Cast<AMMOHUD>(Player->GetHUD()) : nullptr) { Hud->ShowNotice(Why); }
}

void UMMOPersistenceComponent::Server_PlayCharacter_Implementation(const FGuid& Id)
{
	const FText Why = WhyStay();
	if (!Why.IsEmpty()) { Client_Refused(Why); return; }
	if (bLoaded && !bReplaced && Id != CharacterId && Roster.Find(Id)) { Reenter(Id); }
}

void UMMOPersistenceComponent::Server_NewCharacter_Implementation(const FString& Name, FName ClassId, FName RaceId, const FMMOAppearance& Appearance)
{
	const FString Clean = FMMORoster::CleanName(Name);
	FText Why = WhyStay();
	if (Why.IsEmpty() && Clean.IsEmpty()) { Why = NSLOCTEXT("MMO", "RosterName", "A name has 3 to 16 letters."); }
	if (Why.IsEmpty() && Roster.IsNameTaken(Clean)) { Why = NSLOCTEXT("MMO", "RosterTaken", "One of your characters already has this name."); }
	if (Why.IsEmpty() && Roster.Characters.Num() >= FMMORoster::MaxCharacters) { Why = NSLOCTEXT("MMO", "RosterFull", "You cannot have more characters."); }
	const UMMOClassComponent* Classes = Character ? Character->GetClasses() : nullptr;
	const int32 Class = Classes ? Classes->FindClass(ClassId) : INDEX_NONE;
	if (Why.IsEmpty() && Classes && Classes->NumClasses() > 0 && Class == INDEX_NONE) { Why = NSLOCTEXT("MMO", "RosterClass", "Choose a class first."); }
	if (!Why.IsEmpty()) { Client_Refused(Why); return; }
	if (!bLoaded || bReplaced) { return; }
	FMMOCharacterEntry& Entry = Roster.Characters.AddDefaulted_GetRef();
	Entry.Id = FGuid::NewGuid();
	Entry.Name = Clean;
	Entry.ClassId = Class != INDEX_NONE ? ClassId : FName();
	Entry.ClassIndex = Class;
	Entry.RaceId = Classes && Classes->ClassSet && Classes->ClassSet->Races.ContainsByPredicate([RaceId](const FMMORace& One) { return One.Id == RaceId; }) ? RaceId : FName();
	Entry.Appearance = Appearance; // checked when it is put on
	Entry.MapName = MapOf(this);
	Entry.PlayedAt = FDateTime::UtcNow();
	Reenter(FGuid(Entry.Id));
}

void UMMOPersistenceComponent::Server_DeleteCharacter_Implementation(const FGuid& Id)
{
	if (!bLoaded || bReplaced || Id == CharacterId || !Roster.Find(Id)) { return; }
	UE_LOG(LogMMO, Log, TEXT("Persistence: '%s' was taken off the list, its file stays."), *UMMOSaveGamePersistence::SlotNameFor(AccountId, Id));
	Roster.Characters.RemoveAll([&Id](const FMMOCharacterEntry& One) { return One.Id == Id; });
	UpdateRoster(true);
}

void UMMOPersistenceComponent::Server_RenameCharacter_Implementation(const FString& Name)
{
	const FString Clean = FMMORoster::CleanName(Name);
	FMMOCharacterEntry* Entry = Roster.Find(CharacterId);
	if (!bLoaded || bReplaced || !Entry) { return; }
	if (Clean.IsEmpty() || (Roster.IsNameTaken(Clean) && !Entry->Name.Equals(Clean, ESearchCase::IgnoreCase))) { Client_Refused(NSLOCTEXT("MMO", "RosterBadName", "This name is not allowed.")); return; }
	ShowName(Clean);
	SaveNow();
}
