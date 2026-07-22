// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/MMOTypes.h"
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

	/** Force an immediate load + apply (server). Normally runs automatically at spawn. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Persistence")
	void LoadNow();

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

	void HandleLoaded(bool bSuccess, const FMMOCharacterState& State);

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
