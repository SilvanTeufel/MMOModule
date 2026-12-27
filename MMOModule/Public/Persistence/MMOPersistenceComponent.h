// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/MMOTypes.h"
#include "Persistence/MMORoster.h"
#include "MMOPersistenceComponent.generated.h"

class AMMOPlayerCharacter;
struct FMMOCharacterState;

/**
 * Drives character persistence on the server: loads the saved character shortly after spawn, autosaves
 * on a timer, and saves once more on logout / world teardown.
 *
 * It owns nothing about HOW state is stored — that is the IMMOPersistenceProvider (SaveGame files in
 * dev, an HTTP backend in production, chosen in UMMOModuleSettings). This component only gathers the
 * live character state into FMMOCharacterState and applies a loaded one back, in the right order to
 * respect the Default*-fold pattern (level + equipment fold into DefaultMaxHealth/Mana, then the body
 * heals to full).
 *
 * Server-authoritative and inert on clients: all persisted state (attributes, XP, inventory) is
 * server-owned, so a client has nothing to save and must not be trusted to.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOPersistenceComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOPersistenceComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	/**
	 * Seconds after BeginPlay before the load runs. Past the ~6 s attribute-init window on purpose: that
	 * window re-applies DefaultMaxHealth to Health every 0.5 s, so loading earlier would let it overwrite
	 * a saved partial Health back to full. By 7 s the Mass entity and attributes exist and the window is shut.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Persistence")
	float LoadDelaySeconds = 7.f;

	/** Autosave cadence (server). 0 disables periodic saves (still saves on logout). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Persistence")
	float AutosaveIntervalSeconds = 30.f;

	/** Force an immediate save of the current character state (server). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Persistence")
	void SaveNow();
	/** Of the class in the project settings. */
	static UObject* MakeProvider(UObject* Outer);

	/** Force an immediate load + apply (server). Normally runs automatically at spawn. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Persistence")
	void LoadNow();

	/** Client -> server, once: the secret of UMMOLocalIdentity. Only its hash is kept. */
	UFUNCTION(Server, Reliable)
	void Server_Identify(const FString& Secret);

	/** The characters of this account, known to the owning client. Empty while nothing is saved, or without the list. */
	UFUNCTION(BlueprintPure, Category = "MMO|Persistence") const FMMORoster& GetRoster() const { return Roster; }
	/** The one that is being played. */
	UFUNCTION(BlueprintPure, Category = "MMO|Persistence") FGuid GetCharacterId() const { return PlayingId; }
	/** Why the character cannot be changed right now, for the player to read. Empty = it can. */
	FText WhyStay() const;

	/** While a test plays: every character is new and nothing is written. Same as -MMONoSave. */
	static void SetSwitchedOff(bool bOff);
	static bool AreSavesOff();

	/** Saves this character, and comes back into the world with the other one. */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MMO|Persistence") void Server_PlayCharacter(const FGuid& Id);
	/** Creates a character of this class (UMMOClassData::Id) and race (FMMORace::Id) and plays it. */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MMO|Persistence") void Server_NewCharacter(const FString& Name, FName ClassId, FName RaceId, const FMMOAppearance& Appearance);
	/** Off the list. The file stays on the server, an administrator can bring the character back. Not the one being played. */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MMO|Persistence") void Server_DeleteCharacter(const FGuid& Id);
	/** The one being played. */
	UFUNCTION(Server, Reliable, BlueprintCallable, Category = "MMO|Persistence") void Server_RenameCharacter(const FString& Name);

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** File name of this character, for administrators. */
	UFUNCTION(BlueprintPure, Category = "MMO|Persistence")
	FString GetSlotName() const;

	/** True once a load attempt has completed (whether or not a save existed). */
	UFUNCTION(BlueprintPure, Category = "MMO|Persistence")
	bool HasLoaded() const { return bLoaded; }

private:
	/** Resolve (and cache) the provider from settings, defaulting to the SaveGame provider. */
	class IMMOPersistenceProvider* GetProvider();

	/** Fill the persistent key (account/character id) from the PlayerState, with dev fallbacks. */
	void ResolveKey();

	/**
	 * Whether this character is allowed to persist. Guards the shared dev-fallback slot: when the key
	 * comes from the PlayerState it is unique per character, so anyone may persist; when we fell back to
	 * the single fixed local-dev id, ONLY the primary local player's character may use it — otherwise a
	 * second (AI or co-op) MMO character in the same world would clobber the player's save.
	 */
	bool ShouldPersist() const;

	/** Snapshot the live character into a state struct (server). */
	void GatherState(FMMOCharacterState& Out) const;

	/** Apply a loaded state to the live character (server). */
	void ApplyState(const FMMOCharacterState& State);
	void DressPerson(const FMMOAppearance& Look);
	void GiveStartPotions();
	void GiveStartScrolls();

	void HandleLoaded(bool bSuccess, const FMMOCharacterState& State);

	void HandleRoster(const FMMORoster& Loaded);
	/** Server: brings the line of this character up to date and writes the list if it matters. */
	void UpdateRoster(bool bWrite);
	/** A character of every class, once for each account. */
	void OfferClasses();
	void ShowName(const FString& Name);
	/** Server: everything is written, this client begins anew with the chosen character. */
	void Reenter(const FGuid& Id);
	UFUNCTION(Client, Reliable) void Client_Reenter();
	UFUNCTION(Client, Reliable) void Client_Refused(const FText& Why);

	UPROPERTY(Replicated) FMMORoster Roster;
	UPROPERTY(Replicated) FGuid PlayingId;
	/** The account: its id is that of the first character. */
	FGuid AccountGuid;
	/** The character comes from a ticket or a backend, there is nothing to choose here. */
	bool bGivenCharacter = false, bRosterKnown = false;

	/** Client: sends the identity as soon as the pawn is ours. */
	void Identify();
	/** Server: the same character is online elsewhere. The newer login keeps it. */
	void TakeOver();

	FTimerHandle IdentifyTimer;
	FGuid ClaimedId;
	bool bLoading = false, bReplaced = false;
	int32 Waits = 0;

	UPROPERTY(Transient)
	TObjectPtr<UObject> ProviderObject;

	UPROPERTY(Transient)
	TObjectPtr<AMMOPlayerCharacter> Character;

	/** Persistent identity for this character's save slot. */
	FString AccountId;
	FGuid CharacterId;

	bool bKeyResolved = false;
	bool bLoaded = false;

	/** True when the key is the fixed local-dev fallback (shared slot) rather than a unique PlayerState id. */
	bool bUsingSharedDevKey = true;

	FTimerHandle LoadTimer;
	FTimerHandle AutosaveTimer;
};
