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

/** What a mob of level 1 has. */
USTRUCT(BlueprintType)
struct FMMOMobValues
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "1")) float Health = 150.f;
	/** Per blow or shot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "0")) float Damage = 10.f;
	/** Any shield, however small, swallows a whole blow, and nothing on the screen shows it. So usually none. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "0")) float Shield = 0.f;
	/** How far a blow or shot reaches from body to body, in cm. 0 = as in the class. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Mob", meta = (ClampMin = "0")) float Reach = 0.f;
};

/**
 * Project settings for the MMO layer. Project Settings -> Plugins -> MMO Module.
 */
UCLASS(config = Game, defaultconfig, meta = (DisplayName = "MMO Module"))
class MMOMODULE_API UMMOModuleSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UMMOModuleSettings()
	{
		auto Mob = [this](const TCHAR* Name, float Health, float Damage, float Reach = 0.f)
		{
			FMMOMobValues Values;
			Values.Health = Health;
			Values.Damage = Damage;
			Values.Reach = Reach;
			MobValues.Add(FSoftClassPath(FString::Printf(TEXT("/MMOModule/MMOModule/Blueprints/Mobs/BP_MMOMob_%s.BP_MMOMob_%s_C"), Name, Name)), Values);
		};
		Mob(TEXT("Wolf"), 150.f, 9.f, 110.f); // it bites
		Mob(TEXT("Bandit"), 120.f, 14.f);
		Mob(TEXT("Waldschrecken"), 300.f, 9.f);
	}

	virtual FName GetCategoryName() const override { return TEXT("Plugins"); }

	// ---- Zone -----------------------------------------------------------------------------

	/** Row struct: FMMOZoneRow. In production the backend supplies the same rows. */
	UPROPERTY(config, EditAnywhere, Category = "Zone", meta = (AllowedClasses = "/Script/Engine.DataTable"))
	TSoftObjectPtr<UDataTable> ZoneDirectory = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/MMOModule/MMOModule/Data/DT_MMOZoneDirectory.DT_MMOZoneDirectory")));

	/**
	 * Which zone this process serves. Overridden by -MMOZone=<id> on the command line, which is
	 * how the backend actually launches processes; this value is the editor/PIE default.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Zone")
	FName DefaultZoneId;

	/** Overridden by -MMOLayer=<n>. Layer N of a zone listens on BasePort + N. */
	UPROPERTY(config, EditAnywhere, Category = "Zone")
	int32 DefaultLayerIndex = 0;

	/**
	 * A spawner with no player this near removes its mobs, and sets them out again once somebody approaches. Nobody can
	 * see the difference as long as it lies beyond RelevancyRadius. 0 = mobs are always there.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Zone", meta = (ClampMin = "0", Units = "cm"))
	float MobSleepRadius = 10000.f;

	/**
	 * Every group of mobs gets a waypoint and wanders around it, with pauses (PatrolRandom and PatrolIdle of RTSUnitTemplate).
	 * How far, is rolled for each group between these two. A waypoint set at the spawner itself keeps its place, not its radius.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "100", Units = "cm"))
	float PatrolRadiusMin = 2000.f;
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "100", Units = "cm"))
	float PatrolRadiusMax = 5000.f;
	/** How long they stand between two walks, about. */
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "0", Units = "s"))
	float PatrolIdleMin = 4.f;
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "0", Units = "s"))
	float PatrolIdleMax = 12.f;
	/** Patrols keep this far away from vendors and player starts, by a smaller radius and if need be by moving the waypoint. */
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "0", Units = "cm"))
	float PatrolKeepAway = 1500.f;
	/** On patrol the mobs of different teams meet, wolves and bandits for example. True: they fight it out, and the zone empties itself. */
	UPROPERTY(config, EditAnywhere, Category = "Mobs")
	bool bMobsFightEachOther = false;

	/** What everybody has with them at first. Characters from before this existed get it once as well. */
	UPROPERTY(config, EditAnywhere, Category = "Players", meta = (ClampMin = "0", ClampMax = "999"))
	int32 StartHealPotions = 5;
	UPROPERTY(config, EditAnywhere, Category = "Players", meta = (ClampMin = "0", ClampMax = "999"))
	int32 StartManaPotions = 5;
	UPROPERTY(config, EditAnywhere, Category = "Players", meta = (ClampMin = "0", ClampMax = "99"))
	int32 StartTeleportScrolls = 3;
	/** Row of the item table that these are. */
	UPROPERTY(config, EditAnywhere, Category = "Players")
	FName TeleportScroll = TEXT("scroll_home");

	/**
	 * For trying things out: every character gets the crafted sets of its class once, and their level does not matter.
	 * Switch it off for a real game, where they have to be made.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Players")
	bool bTryOutSets = true;

	/** For trying things out: every account finds a character of each class on its list. Whatever is deleted there stays away. */
	UPROPERTY(config, EditAnywhere, Category = "Players")
	bool bCharacterPerClass = true;

	/** Two letters. The language of the interface until a player picks another one in the menu. Empty = that of the system. */
	UPROPERTY(config, EditAnywhere, Category = "Players")
	FString DefaultLanguage = TEXT("en");

	// ---- Professions and auction house -------------------------------------------------------

	/** Class of AMMOResourceNode that lists the trees of the scenery and takes their place when one is felled. */
	UPROPERTY(config, EditAnywhere, Category = "Economy", meta = (MetaClass = "/Script/MMOModule.MMOResourceNode"))
	TSoftClassPtr<class AMMOResourceNode> TreeClass = TSoftClassPtr<class AMMOResourceNode>(FSoftObjectPath(TEXT("/MMOModule/MMOModule/Blueprints/Resources/BP_MMOTree.BP_MMOTree_C")));

	UPROPERTY(config, EditAnywhere, Category = "Economy", meta = (ClampMin = "1", ClampMax = "240", Units = "Hours"))
	float AuctionHours = 48.f;
	/** Share of the price the house keeps. */
	UPROPERTY(config, EditAnywhere, Category = "Economy", meta = (ClampMin = "0", ClampMax = "1"))
	float AuctionFee = 0.05f;

	/** Health and damage of the mobs at level 1. A class that is not listed keeps what its own effects say. */
	UPROPERTY(config, EditAnywhere, Category = "Mobs")
	TMap<FSoftClassPath, FMMOMobValues> MobValues;

	/** Difficulty for all mobs together, listed or not. */
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "0.05", ClampMax = "20"))
	float MobHealthFactor = 1.f;
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "0", ClampMax = "20"))
	float MobDamageFactor = 1.f;

	/** What every level above the first adds, as a part of the value at level 1. A player gains about an eighth of health per level. */
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "0", ClampMax = "2"))
	float MobHealthPerLevel = 0.09f;
	UPROPERTY(config, EditAnywhere, Category = "Mobs", meta = (ClampMin = "0", ClampMax = "2"))
	float MobDamagePerLevel = 0.06f;

	// ---- Replication ----------------------------------------------------------------------

	/** How far a player receives other units, in cm. The main lever for zone capacity. */
	UPROPERTY(config, EditAnywhere, Category = "Replication", meta = (ClampMin = "1500.0", Units = "cm"))
	float RelevancyRadius = 6000.f;

	/**
	 * Upper bound of other units per player; the nearest win. Keeps a crowded market square affordable:
	 * without it the cost of N players in one spot grows with N squared. Group and target always count.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Replication", meta = (ClampMin = "20", ClampMax = "1000"))
	int32 MaxRelevantUnits = 120;

	/** Units inside this radius move at the full UnitStreamHz, farther ones at a third of it. Also the reach of effects. */
	UPROPERTY(config, EditAnywhere, Category = "Replication", meta = (ClampMin = "500.0", Units = "cm"))
	float NearRadius = 2500.f;

	/** Movement updates per second for other units. */
	UPROPERTY(config, EditAnywhere, Category = "Replication", meta = (ClampMin = "1.0", ClampMax = "30.0"))
	float UnitStreamHz = 10.f;

	/** How often a second each client is served with everything but RPCs. The clients take turns over the server frames. */
	UPROPERTY(EditAnywhere, Config, Category = "Replication", meta = (ClampMin = "1"))
	float ConnectionHz = 10.f;

	/** Updates per second for the remaining state of other units (health, equipment, casts). */
	UPROPERTY(config, EditAnywhere, Category = "Replication", meta = (ClampMin = "0.5", ClampMax = "30.0"))
	float UnitActorHz = 1.f;

	// ---- Rendering ------------------------------------------------------------------------

	/** Other players nearer than this keep their skeletal mesh; the rest are instances with vertex animation. */
	UPROPERTY(config, EditAnywhere, Category = "Rendering", meta = (ClampMin = "0", Units = "cm"))
	float SkeletalRadius = 2000.f;

	/** And never more than this many skeletal ones, however close they stand. */
	UPROPERTY(config, EditAnywhere, Category = "Rendering", meta = (ClampMin = "0", ClampMax = "200"))
	int32 MaxSkeletalPlayers = 25;

	/** Post process that draws the world like an anime. Everybody can turn it off in the menu. */
	UPROPERTY(config, EditAnywhere, Category = "Rendering")
	TSoftObjectPtr<class UMaterialInterface> AnimeMaterial = TSoftObjectPtr<class UMaterialInterface>(FSoftObjectPath(TEXT("/MMOModule/MMOModule/Effects/M_MMO_Anime.M_MMO_Anime")));

	// ---- Persistence ----------------------------------------------------------------------

	/**
	 * Implements IMMOPersistenceProvider. SaveGame for development, HTTP for production.
	 * Soft class so the server never hard-links a provider it will not use.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Persistence", meta = (MustImplement = "/Script/MMOModule.MMOPersistenceProvider"))
	TSoftClassPtr<UObject> PersistenceProviderClass;

	/** Where UMMOSaveGamePersistence writes, relative to the project's Saved folder, or absolute. */
	UPROPERTY(config, EditAnywhere, Category = "Persistence")
	FString SaveDirectory = TEXT("SaveGames");

	/** Copies of earlier states. Put it on another drive, and a broken one does not take the characters with it. */
	UPROPERTY(config, EditAnywhere, Category = "Persistence")
	FString BackupDirectory = TEXT("SaveGames/Backups");

	/** The state before a save is kept if the newest backup is older than this. 0 = every save. */
	UPROPERTY(config, EditAnywhere, Category = "Persistence", meta = (ClampMin = "0", Units = "min"))
	float BackupIntervalMinutes = 30.f;

	/** For every character. The oldest go first. 0 = no backups. */
	UPROPERTY(config, EditAnywhere, Category = "Persistence", meta = (ClampMin = "0", ClampMax = "1000"))
	int32 MaxBackups = 20;

	/** A character continues where it was saved, if that was on the same map. */
	UPROPERTY(config, EditAnywhere, Category = "Persistence")
	bool bRestoreLocation = true;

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

	// ---- Characters -----------------------------------------------------------------------

	/** Bodies, hair, colours and tattoos of the character creator. None = everybody keeps the mesh of the Blueprint. */
	UPROPERTY(config, EditAnywhere, Category = "Characters", meta = (AllowedClasses = "/Script/MMOModule.MMOAppearanceSet"))
	TSoftObjectPtr<class UMMOAppearanceSet> Appearances = TSoftObjectPtr<class UMMOAppearanceSet>(FSoftObjectPath(TEXT("/MMOModule/MMOModule/Characters/Human/DA_MMO_Appearances.DA_MMO_Appearances")));

	// ---- Sound ----------------------------------------------------------------------------

	/** What putting on equipment sounds like. */
	UPROPERTY(config, EditAnywhere, Category = "Sound", meta = (AllowedClasses = "/Script/MMOModule.MMOEquipSounds"))
	TSoftObjectPtr<class UMMOEquipSounds> EquipSounds = TSoftObjectPtr<class UMMOEquipSounds>(FSoftObjectPath(TEXT("/MMOModule/MMOModule/Audio/DA_MMO_EquipSounds.DA_MMO_EquipSounds")));

	/** Recordings in place of the simple sounds, several takes for each. Missing or empty = the simple ones. */
	UPROPERTY(config, EditAnywhere, Category = "Sound")
	TSoftObjectPtr<class UMMOSoundSet> SoundSet = TSoftObjectPtr<class UMMOSoundSet>(FSoftObjectPath(TEXT("/MMOModule/MMOModule/Audio/ElevenLabs/DA_MMO_SoundSet.DA_MMO_SoundSet")));

	// ---- VR -------------------------------------------------------------------------------

	/** Row struct: FMMOVRHeadsetProfile. Needs a row named "Default" as fallback. */
	UPROPERTY(config, EditAnywhere, Category = "VR", meta = (AllowedClasses = "/Script/Engine.DataTable"))
	TSoftObjectPtr<UDataTable> VRHeadsetProfiles = TSoftObjectPtr<UDataTable>(FSoftObjectPath(TEXT("/MMOModule/MMOModule/Data/DT_MMOVRHeadsetProfiles.DT_MMOVRHeadsetProfiles")));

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

	/**
	 * Walls, houses and stalls stop players, although the pawns themselves have no collision: the movement step looks for
	 * static shapes that block pawns. It is the same step on client, server and in replays.
	 */
	UPROPERTY(config, EditAnywhere, Category = "Locomotion")
	bool bWallsBlock = true;

	/** Whatever is lower than this is stepped over. */
	UPROPERTY(config, EditAnywhere, Category = "Locomotion", meta = (ClampMin = "5", ClampMax = "80", Units = "cm"))
	float StepHeight = 45.f;

	static const UMMOModuleSettings* Get() { return GetDefault<UMMOModuleSettings>(); }
};
