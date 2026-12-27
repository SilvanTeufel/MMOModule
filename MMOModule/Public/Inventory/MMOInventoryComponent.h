// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Items/MMOItemTypes.h"
#include "MMOInventoryComponent.generated.h"

class UDataTable;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class USkeletalMeshComponent;
class USceneComponent;

/** Broadcast (server) whenever the bag contents change — Collect quests recompute progress from this. */
DECLARE_MULTICAST_DELEGATE(FMMOOnBagChanged);

/**
 * Character inventory + equipment.
 *
 * Ten equip slots (see EMMOEquipSlot) plus a bag whose
 * capacity is BaseBagSlots + the equipped belt's ExtraBagSlots. Equipping a visual item attaches its mesh
 * to a body socket in one of three modes (per item): an InstancedStaticMesh (cheapest — one instance per
 * player, the WeaponModule-style ISM approach), a plain StaticMesh component, or a SkeletalMesh that
 * follows the animation via a leader pose. Stat bonuses (health/mana) fold into the character's
 * DefaultMaxHealth/DefaultMaxMana so they survive death-respawn (which re-applies those), matching the
 * progression component.
 *
 * Server-authoritative: EquipItem/AddToBag run on the server; the equipped slot ids replicate so every
 * client can rebuild the visual gear (OnRep). Standalone/host see it immediately.
 *
 * NOTE: the ISM here is per-character (one instance). True cross-player batching (one shared ISM with an
 * instance per wearer, driven by a subsystem like WeaponModule's Mass placement) is the perf-optimal
 * follow-up; this sets up the pattern and is correct for a first pass.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOInventoryComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOInventoryComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** DataTable of FMMOItemDef — used to resolve ids (replication, loot). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Inventory")
	TObjectPtr<UDataTable> ItemTable;

	/** FMMOItemSet, for FMMOItemDef::SetId. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Inventory")
	TObjectPtr<UDataTable> SetTable;

	/** Bag slots before any belt bonus. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Inventory")
	int32 BaseBagSlots = 30;

	/** Chance [0..1] that a kill drops a loot item into the bag (used by the progression component). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Inventory")
	float LootDropChance = 0.4f;

	/** Fraction of an item's Price returned when selling it back to a vendor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Inventory")
	float SellPriceFraction = 0.4f;

	/** Seconds a material piece takes to appear or vanish. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Inventory")
	float LookFadeSeconds = 0.8f;

	/** Two floats each for helmet, chest, gloves and belt. The body material unpacks them. */
	static constexpr int32 NumLookFloats = 12;

	/** First custom primitive data index on the mesh. 0-3 belong to the vertex animation of the instanced double. */
	static constexpr int32 FirstLookIndex = 4;

	void GetLookData(float (&Out)[NumLookFloats]) const;

	/**
	 * Attach the meshes of everything that is worn to Body, which may belong to somebody else than the owner (the figure
	 * in the inventory window). Components are added to Out.
	 */
	void Dress(USkeletalMeshComponent& Body, TArray<TObjectPtr<USceneComponent>>& Out) const { DressIn(EquippedIds, Body, Out); }
	/** The same with other things, for somebody who does not exist yet. */
	void DressIn(const TArray<FName>& Ids, USkeletalMeshComponent& Body, TArray<TObjectPtr<USceneComponent>>& Out) const;
	/** What the body material paints for these things. */
	void GetLookDataOf(const TArray<FName>& Ids, float (&Out)[NumLookFloats]) const;
	/** The hair is under a helmet. */
	bool HidesHair(const TArray<FName>& Ids) const;
	bool HidesHair() const { return HidesHair(EquippedIds); }

	/** Not seen while both hands are busy with something else. */
	void SetWeaponHidden(bool bHidden);

	/** On the back instead of in the hands, as on a ride. */
	void SetWeaponSlung(bool bSlung);
	bool IsWeaponSlung() const { return bWeaponSlung; }
	/** Put on once when the character starts without a saved game. The rest goes into the bag. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Inventory")
	TArray<FName> StartItems;

	/** The weapon a beginner of the chosen class starts with. */
	FName FindSimplestWeapon() const;
	FName FindSimplestWeapon(TFunctionRef<bool(EMMOWeaponStyle)> Allows) const;
	/** What somebody of this class looks like with its first set, without the helmet. */
	TArray<FName> GetShowcase(const class UMMOClassData& Class) const;
	/** Server: hand out StartItems and a weapon of the class, unless something was loaded or earned before. */
	void GiveStartItems();

	// --- API (server-authoritative) ---
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool EquipItem(const FMMOItemDef& Item);

	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool EquipItemById(FName ItemId);

	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool UnequipSlot(EMMOEquipSlot Slot);

	/** Add an item to the bag. Returns false if the bag is full. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool AddToBagById(FName ItemId);

	/** Roll LootDropChance and, on success, add a random ItemTable entry to the bag. Returns the id or None. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	FName TryLootDrop();

	/** Roll a loot drop (chance + rarity weighting) and return the id WITHOUT adding it. None = no drop. */
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	FName RollLootId();

	// --- Queries ---
	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	int32 GetBagCapacity() const;

	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	int32 GetBagCount() const { return BagItemIds.Num(); }

	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	bool IsSlotEquipped(EMMOEquipSlot Slot) const;

	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	FName GetEquippedId(EMMOEquipSlot Slot) const;

	/** Current bag contents (item ids). */
	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	TArray<FName> GetBagItemIds() const { return BagItemIds; }

	/** Count how many of an item id are in the bag (for Collect quests). */
	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	int32 CountInBag(FName ItemId) const;

	/** Server: all of it or nothing, into the bag, onto the supply bar or to the materials. */
	bool Give(FName ItemId, int32 Count, FText& OutWhy);
	/** Server: the one at this place, if it still is what the client saw there. */
	bool TakeFromBag(int32 BagIndex, FName ItemId);

	/** Whether class and level allow to wear it. */
	bool SuitsClass(const FMMOItemDef& Item) const;
	int32 GetNeededLevel(const FMMOItemDef& Item) const;

	const struct FMMOItemSet* FindSet(FName SetId) const;
	/** How many pieces of a set are worn. */
	int32 CountWorn(FName SetId) const;
	/** Share of additional damage and healing from the sets that are worn. */
	float GetSetPower() const { return SetPower; }
	/** Server: every set of the class of this player into the bag, to try them out. */
	void GiveClassSets(bool bOnlyLegsAndFeet = false);

	/** Server: remove up to Count of ItemId from the bag; returns how many were removed. */
	int32 RemoveFromBag(FName ItemId, int32 Count);

	/** Fires (server) whenever BagItemIds changes. */
	FMMOOnBagChanged OnBagChanged;

	/** Look up a full item definition by id (empty ItemId if unknown). */
	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	FMMOItemDef GetItemDef(FName ItemId) const { return LookupItem(ItemId); }

	/** For tests: what was last heard. */
	EMMOEquipSound GetLastSound() const { return LastSound; }

	/** Equipped item ids, one per slot (index = (int)slot; None = empty). For persistence. */
	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	TArray<FName> GetEquippedIds() const { return EquippedIds; }

	/**
	 * Server: overwrite equipment + bag from a saved snapshot. Strips the current loadout's stats,
	 * then re-equips each saved id (which re-folds its bonus and rebuilds its visual) and restores the
	 * bag verbatim. Intended to run ONCE at load, before any in-session equip/loot.
	 */
	void RestoreState(const TArray<FName>& InEquipped, const TArray<FName>& InBag);

	/** Server: take a bag item and equip it (its slot's previous item returns to the bag). */
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool EquipFromBag(int32 BagIndex);

	/**
	 * Server: buy an item from the player's CurrentVendor. Validates the vendor sells it, the bag has
	 * room and the player's WeaponComponent Gold covers the item's Price, then spends the gold and adds
	 * the item to the bag. Returns false (no gold spent) on any failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool BuyItem(FName ItemId);

	/**
	 * Server: sell a bag item back to the player's CurrentVendor for SellPriceFraction of its Price.
	 * Requires a vendor in range. Returns false (nothing sold) on failure.
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool SellBagItem(int32 BagIndex);

	/** Gold this bag item sells for at a vendor (0 if index invalid). For the HUD. */
	UFUNCTION(BlueprintPure, Category = "MMO|Inventory")
	int32 GetSellValue(int32 BagIndex) const;

	/**
	 * Server: buy one heal (bHeal=true) or mana potion from the CurrentVendor, paying the vendor's
	 * price into the WeaponComponent potion count. Returns false if the vendor doesn't sell it or
	 * the player can't afford it.
	 */
	UFUNCTION(BlueprintCallable, Category = "MMO|Inventory")
	bool BuyPotion(bool bHeal);

	// --- Client -> server request RPCs (the HUD calls these on click) ---
	UFUNCTION(Server, Reliable)
	void Server_EquipFromBag(int32 BagIndex);

	UFUNCTION(Server, Reliable)
	void Server_UnequipSlot(EMMOEquipSlot Slot);

	UFUNCTION(Server, Reliable)
	void Server_BuyItem(FName ItemId);

	UFUNCTION(Server, Reliable)
	void Server_SellBagItem(int32 BagIndex);

	UFUNCTION(Server, Reliable)
	void Server_BuyPotion(bool bHeal);

private:
	/** Replicated equipped item id per slot (index = (int)slot; None = empty). */
	UPROPERTY(ReplicatedUsing = OnRep_Equipped)
	TArray<FName> EquippedIds;

	/** Replicated (owner only) bag contents. */
	UPROPERTY(Replicated)
	TArray<FName> BagItemIds;

	UFUNCTION()
	void OnRep_Equipped();

	FMMOItemDef LookupItem(FName ItemId) const;
	void ApplyStats(const FMMOItemDef& Item, bool bAdd);
	void RebuildVisuals();
	/** Server: health and mana of the sets follow what is worn. */
	void RefreshSetBonus();
	float SetHealth = 0.f, SetMana = 0.f, SetPower = 0.f;
	USkeletalMeshComponent* GetCharacterMesh() const;

	/** Ensure EquippedIds is sized to hold every slot. */
	void EnsureEquippedSized();

	/** Meshes on the character (rebuilt from EquippedIds). */
	UPROPERTY(Transient)
	TArray<TObjectPtr<USceneComponent>> VisualComps;
	TArray<FName> DressedIds;
	void PlayChangeSound(const USceneComponent& Where);
	EMMOEquipSound LastSound = EMMOEquipSound::Auto;
	/** New meshes appear bit by bit. */
	struct FHeldPart { TWeakObjectPtr<USceneComponent> Part; FName Bone; FTransform Offset; };
	TArray<FHeldPart> HeldParts;
	bool bWeaponSlung = false;
	float PartsFade = 1.f;

	/** One painted-on piece. While Item differs from what is equipped it fades out, then the new one fades in. */
	struct FLookState
	{
		FName Item;
		FMMOItemLook Look;
		float Fade = 0.f;
	};
	FLookState Looks[NumLookFloats / 2];

	/** Moves every look towards what is equipped; true once nothing changes any more. */
	bool StepLooks(float DeltaTime);

	/** True after the first OnRep/BeginPlay visual build so we don't double-apply. */
	bool bVisualsBuilt = false;
};
