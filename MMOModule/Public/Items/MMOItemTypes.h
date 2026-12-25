// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "MMOItemTypes.generated.h"

class UStaticMesh;
class USkeletalMesh;

/**
 * Equipment slots. The first three are VISUAL (a mesh attaches to the body); the rest are stat-only.
 * Belt is stat-only but its ExtraBagSlots grows the inventory.
 */
UENUM(BlueprintType)
enum class EMMOEquipSlot : uint8
{
	Helmet,
	Chest,
	Gloves,
	Necklace,
	Ring1,
	Ring2,
	Belt,
	Weapon,
	None UMETA(Hidden)
};

constexpr int32 MMONumEquipSlots = int32(EMMOEquipSlot::None);

/** What the hands hold. Decides which movements an ability uses. */
UENUM(BlueprintType)
enum class EMMOWeaponStyle : uint8
{
	Unarmed,
	Sword,
	Staff,
	Bow,
	/** The weapon of the WeaponModule component, while no weapon item is worn. */
	Gun
};

/** True for slots whose item shows a mesh on the character. */
FORCEINLINE bool MMOIsVisualSlot(EMMOEquipSlot Slot)
{
	return Slot == EMMOEquipSlot::Helmet || Slot == EMMOEquipSlot::Chest || Slot == EMMOEquipSlot::Gloves;
}

/**
 * Item quality tier. Drives the name colour in the UI and is a convenient axis for loot/price scaling.
 * Ordered weakest -> strongest so comparisons and drop-weighting can use the underlying value.
 */
UENUM(BlueprintType)
enum class EMMOItemRarity : uint8
{
	Common,
	Uncommon,
	Rare,
	Epic,
	Legendary
};

/** UI colour for a rarity (the classic MMO ramp: white -> green -> blue -> purple -> orange). */
FORCEINLINE FLinearColor MMOGetRarityColor(EMMOItemRarity Rarity)
{
	switch (Rarity)
	{
	case EMMOItemRarity::Uncommon:  return FLinearColor(0.12f, 0.80f, 0.12f); // green
	case EMMOItemRarity::Rare:      return FLinearColor(0.15f, 0.45f, 0.95f); // blue
	case EMMOItemRarity::Epic:      return FLinearColor(0.64f, 0.21f, 0.93f); // purple
	case EMMOItemRarity::Legendary: return FLinearColor(0.95f, 0.55f, 0.05f); // orange
	case EMMOItemRarity::Common:
	default:                        return FLinearColor(0.85f, 0.85f, 0.85f); // off-white
	}
}

/** Short German label for a rarity (for tooltips). */
FORCEINLINE FText MMOGetRarityName(EMMOItemRarity Rarity)
{
	switch (Rarity)
	{
	case EMMOItemRarity::Uncommon:  return NSLOCTEXT("MMO", "RarityUncommon", "Ungewöhnlich");
	case EMMOItemRarity::Rare:      return NSLOCTEXT("MMO", "RarityRare", "Selten");
	case EMMOItemRarity::Epic:      return NSLOCTEXT("MMO", "RarityEpic", "Episch");
	case EMMOItemRarity::Legendary: return NSLOCTEXT("MMO", "RarityLegendary", "Legendär");
	case EMMOItemRarity::Common:
	default:                        return NSLOCTEXT("MMO", "RarityCommon", "Gewöhnlich");
	}
}

/** How a visual item's mesh is put on the character. */
UENUM(BlueprintType)
enum class EMMOEquipVisualMode : uint8
{
	/** Instanced static mesh (one instance per player), cheapest — good for rigid pieces at a socket. */
	InstancedStaticMesh,
	/** Plain static mesh component at a socket — simplest; use when ISM batching is not wanted. */
	StaticMesh,
	/** Skeletal mesh that follows the body animation via a leader pose — highest quality, heaviest. */
	SkeletalMesh,
	/** No extra mesh: the body material paints the piece on (see FMMOItemLook) and fades it in. Costs nothing per player. */
	Material
};

/** Surface relief a material piece uses, one channel each of the pattern texture. */
UENUM(BlueprintType)
enum class EMMOEquipPattern : uint8
{
	Leather,
	Chain,
	Plate,
	Runes
};

/** How a piece of equipment looks when the body material draws it. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOItemLook
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	FLinearColor Color = FLinearColor(0.25f, 0.13f, 0.06f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look")
	EMMOEquipPattern Pattern = EMMOEquipPattern::Leather;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0", ClampMax = "1"))
	float Metallic = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0", ClampMax = "1"))
	float Roughness = 0.7f;

	/** Makes the pattern shine in the item's colour. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Look", meta = (ClampMin = "0", ClampMax = "1"))
	float Glow = 0.f;
};

/** One mesh of an item, fixed to a bone. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOItemPart
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part") TObjectPtr<UStaticMesh> Mesh;
	/** Bone or socket of the character. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part") FName Bone;
	/** Relative to the bone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Part") FTransform Offset;
};

/**
 * One item definition (a DataTable row). Kept deliberately small: a slot, an optional visual, a couple
 * of stat bonuses, and — for belts — extra bag slots.
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOItemDef : public FTableRowBase
{
	GENERATED_BODY()

	/** Stable id used for replication and lookup. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	FName ItemId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	EMMOEquipSlot Slot = EMMOEquipSlot::Helmet;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	EMMOItemRarity Rarity = EMMOItemRarity::Common;

	/** Gold cost when bought from an AMMOVendor. 0 = not sold / free. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	int32 Price = 0;

	/** Character level required to EQUIP this item. 1 = no requirement. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item")
	int32 RequiredLevel = 1;

	// --- Visual (only used for Helmet/Chest/Gloves) ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	EMMOEquipVisualMode VisualMode = EMMOEquipVisualMode::InstancedStaticMesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	TObjectPtr<UStaticMesh> StaticMeshVisual;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	TObjectPtr<USkeletalMesh> SkeletalMeshVisual;

	/** For VisualMode Material. Works on Helmet, Chest, Gloves and Belt. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual", meta = (EditCondition = "VisualMode == EMMOEquipVisualMode::Material"))
	FMMOItemLook Look;

	/**
	 * Meshes worn on top of whatever VisualMode does, in any number and for every slot. Their materials receive the Look as
	 * custom primitive data: 0-2 colour, 3 metallic, 4 roughness, 5 glow, 6 pattern, 7 fade-in.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	TArray<FMMOItemPart> Parts;

	/** Shown in slots. Without one the interface draws a symbol that fits slot and pattern. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	TObjectPtr<UTexture2D> Icon;

	// --- Weapon ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Weapon", meta = (EditCondition = "Slot == EMMOEquipSlot::Weapon"))
	EMMOWeaponStyle WeaponStyle = EMMOWeaponStyle::Sword;

	/** Of one automatic attack. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Weapon", meta = (EditCondition = "Slot == EMMOEquipSlot::Weapon"))
	float WeaponDamage = 12.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Weapon", meta = (EditCondition = "Slot == EMMOEquipSlot::Weapon", Units = "s"))
	float WeaponInterval = 1.4f;

	/** Up to 400 cm it is a blow, beyond that something flies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Weapon", meta = (EditCondition = "Slot == EMMOEquipSlot::Weapon", Units = "cm"))
	float WeaponRange = 280.f;

	/** Socket on the character mesh to attach the visual to. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	FName AttachSocket = NAME_None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	FVector AttachOffsetLocation = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	FRotator AttachOffsetRotation = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Visual")
	FVector AttachScale = FVector::OneVector;

	// --- Stats ---
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Stats")
	float BonusHealth = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Stats")
	float BonusMana = 0.f;

	/** Belt only: extra inventory slots this item grants while equipped. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Item|Stats")
	int32 ExtraBagSlots = 0;

	bool IsValid() const { return !ItemId.IsNone(); }
};
