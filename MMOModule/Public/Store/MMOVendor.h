// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MMOVendor.generated.h"

class USphereComponent;
class UStaticMeshComponent;
class AMMOPlayerCharacter;
class UDataTable;

/**
 * A placeable shop. A trigger sphere detects the MMO player; while inside, the player's character holds
 * this as its CurrentVendor (server-set, replicated to the owner), so the HUD can open a store panel and
 * gate purchases on actually standing here. The vendor only lists item ids for sale — prices, names and
 * rarities come from the shared DT_MMOItems, so a vendor is just a curated id list, not a second table.
 *
 * Server-authoritative: overlaps and the CurrentVendor write happen on the server; the actor replicates
 * so the owning client can resolve the pointer and read ItemsForSale (set at placement time).
 */
UCLASS()
class MMOMODULE_API AMMOVendor : public AActor
{
	GENERATED_BODY()

public:
	AMMOVendor();

	/** Shown as the store title. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor")
	FText VendorName;

	/** Stable id for TalkTo quest objectives (which vendor to reach). Optional. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor")
	FName VendorId;

	UFUNCTION(BlueprintPure, Category = "MMO|Vendor")
	FName GetVendorId() const { return VendorId; }

	/** Item ids (rows of DT_MMOItems) this vendor sells. Prices come from each item's Price field. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor")
	TArray<FName> ItemsForSale;

	/** Gold price of a single heal potion. 0 = this vendor does not sell heal potions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor")
	int32 HealPotionPrice = 0;

	/** Gold price of a single mana potion. 0 = this vendor does not sell mana potions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor")
	int32 ManaPotionPrice = 0;

	/** Interaction radius. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor")
	float InteractionRadius = 300.f;

	// ---- Quest giver -----------------------------------------------------------------------

	/** Quest definitions table (FMMOQuestDef). Needed for the editor text-bake button. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor|Quests")
	TObjectPtr<UDataTable> QuestTable;

	/** Quest ids (rows of QuestTable) this NPC offers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor|Quests")
	TArray<FName> QuestsForOffer;

	/** A quest board: offers the contracts of the map, see UMMOContractSubsystem, instead of wares. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|Vendor|Quests")
	bool bContractBoard = false;

	UFUNCTION(BlueprintPure, Category = "MMO|Vendor")
	const TArray<FName>& GetItemsForSale() const { return ItemsForSale; }

	UFUNCTION(BlueprintPure, Category = "MMO|Vendor")
	const TArray<FName>& GetQuestsForOffer() const { return QuestsForOffer; }

	/**
	 * Editor button: (re)generate Title + Description for every offered quest via the configured text
	 * mode (template / Gemini / local LLM) and write them into QuestTable, then save it. This is the
	 * "bake once in the editor" path — at runtime the baked text is then used directly.
	 */
	UFUNCTION(CallInEditor, Category = "MMO|Vendor|Quests")
	void BakeQuestTexts();

protected:
	virtual void BeginPlay() override;

	UFUNCTION()
	void OnTriggerBegin(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex, bool bFromSweep, const FHitResult& Sweep);

	UFUNCTION()
	void OnTriggerEnd(UPrimitiveComponent* OverlappedComp, AActor* OtherActor, UPrimitiveComponent* OtherComp,
		int32 OtherBodyIndex);

private:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Vendor", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<USphereComponent> Trigger;

	/** Simple body so a placed vendor is visible without extra setup. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "MMO|Vendor", meta = (AllowPrivateAccess = "true"))
	TObjectPtr<UStaticMeshComponent> Body;
};
