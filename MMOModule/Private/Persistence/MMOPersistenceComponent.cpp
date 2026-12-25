// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Persistence/MMOPersistenceComponent.h"
#include "Persistence/MMOPersistenceProvider.h"
#include "Persistence/MMOSaveGamePersistence.h"
#include "Persistence/MMOCharacterState.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Progression/MMOProgressionComponent.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Achievements/MMOAchievementComponent.h"
#include "Guild/MMOGuildComponent.h"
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
}

UMMOPersistenceComponent::UMMOPersistenceComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UMMOPersistenceComponent::BeginPlay()
{
	Super::BeginPlay();

	Character = Cast<AMMOPlayerCharacter>(GetOwner());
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

IMMOPersistenceProvider* UMMOPersistenceComponent::GetProvider()
{
	if (ProviderObject)
	{
		return Cast<IMMOPersistenceProvider>(ProviderObject);
	}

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

	ProviderObject = NewObject<UObject>(this, ProviderClass);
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
			}
			// No handoff ticket, but a platform account: one character per account. The Null platform is left out, its
			// ids change with every start and would leave a new save behind each time.
			else if (const FUniqueNetIdRepl& NetId = PS->GetUniqueId(); NetId.IsValid() && NetId.GetType() != FName(TEXT("NULL")))
			{
				AccountId = FString::Printf(TEXT("%s_%08x"), *NetId.GetType().ToString(), GetTypeHash(NetId.ToString()));
				CharacterId = FGuid::NewDeterministicGuid(NetId.GetType().ToString() + NetId.ToString());
				bUsingSharedDevKey = false;
			}
		}
	}
	bKeyResolved = true;
}

bool UMMOPersistenceComponent::ShouldPersist() const
{
	if (!Character || !GetOwner() || !GetOwner()->HasAuthority())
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
		return World && PC == World->GetFirstPlayerController();
	}
	return true; // unique key from the PlayerState — every character has its own slot
}

void UMMOPersistenceComponent::GatherState(FMMOCharacterState& Out) const
{
	Out = FMMOCharacterState();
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
	Out.Transform = Character->GetActorTransform();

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
	if (const UMMOAchievementComponent* Ach = Character->GetAchievements())
	{
		Ach->GetSnapshot(Out.AchievementsUnlocked, Out.AchTotalKills, Out.AchQuestsCompleted, Out.AchDuelsWon, Out.ActiveTitle);
	}
	if (const UMMOGuildComponent* G = Character->GetGuild())
	{
		EMMOGuildRank Rank; G->GetSnapshot(Out.GuildId, Out.GuildName, Rank); Out.GuildRank = (uint8)Rank;
	}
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
	if (UMMOInventoryComponent* Inv = Character->GetInventory())
	{
		Inv->RestoreState(State.EquippedItemIds, State.BagItemIds);
	}
	if (UMMOTalentComponent* Tal = Character->GetTalents())
	{
		Tal->RestoreTalents(State.TalentPoints, State.TalentRanks, State.TalentSpecs); // folds Vitality/Wisdom onto Default*
	}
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

	// NOTE: State.Transform is captured but deliberately NOT applied here. This pawn's position is
	// owned by the Mass client-prediction/reconciliation pipeline (M2b); teleporting the actor would
	// fight it. Restoring the saved location is a follow-up that must go through that pipeline.
}

void UMMOPersistenceComponent::LoadNow()
{
	if (!Character || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	ResolveKey();
	if (!ShouldPersist())
	{
		return; // not the persisted character (AI, or a non-primary holder of the shared dev slot)
	}

	IMMOPersistenceProvider* Provider = GetProvider();
	if (!Provider)
	{
		UE_LOG(LogMMO, Warning, TEXT("Persistence: no provider resolved; character will not load/save."));
		return;
	}

	FMMOCharacterKey Key;
	Key.AccountId = AccountId;
	Key.CharacterId = CharacterId;
	Provider->LoadCharacter(Key, FOnMMOCharacterLoaded::CreateUObject(this, &UMMOPersistenceComponent::HandleLoaded));
}

void UMMOPersistenceComponent::HandleLoaded(bool bSuccess, const FMMOCharacterState& State)
{
	if (bSuccess)
	{
		ApplyState(State);
		UE_LOG(LogMMO, Log, TEXT("Persistence: applied loaded state (level %d, %d equipped, %d bag)."),
			State.Attributes.Level, State.EquippedItemIds.Num(), State.BagItemIds.Num());
	}
	else
	{
		UE_LOG(LogMMO, Log, TEXT("Persistence: no prior save — starting a fresh character."));
		if (Character && Character->GetInventory()) { Character->GetInventory()->GiveStartItems(); }
	}

	bLoaded = true; // even on "no save": the character is now the authoritative baseline to persist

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
}
