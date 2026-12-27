// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Inventory/MMOSupplyComponent.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/AudioComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WeaponComponent.h"
#include "Engine/World.h"
#include "GAS/AttributeSetBase.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "Progression/MMOProgressionComponent.h"
#include "Sound/SoundBase.h"
#include "Status/MMOStatusComponent.h"
#include "UI/MMOIcons.h"
#include "Visual/MMOEffects.h"
#include "Visual/MMOSoundSet.h"

#define LOCTEXT_NAMESPACE "MMOSupplies"

UMMOSupplyComponent::UMMOSupplyComponent()
{
	// Only during a meal, and only on the server.
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickInterval = 0.05f;
	SetIsReplicatedByDefault(true);
}

void UMMOSupplyComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UMMOSupplyComponent, Supplies, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOSupplyComponent, PotionReady, COND_OwnerOnly);
	DOREPLIFETIME(UMMOSupplyComponent, Meal);
	DOREPLIFETIME_CONDITION(UMMOSupplyComponent, MealStart, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOSupplyComponent, MealEnd, COND_OwnerOnly);
}

AMMOPlayerCharacter* UMMOSupplyComponent::GetPlayer() const { return Cast<AMMOPlayerCharacter>(GetOwner()); }

float UMMOSupplyComponent::Now() const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	return Player ? Player->GetSyncedTimeSeconds() : 0.f;
}

// ---- What there is ------------------------------------------------------------------------------

int32 UMMOSupplyComponent::GetCount(FName ItemId) const
{
	const FMMOSupply* Found = Supplies.FindByPredicate([ItemId](const FMMOSupply& S) { return S.ItemId == ItemId; });
	return Found ? Found->Count : 0;
}

bool UMMOSupplyComponent::HasRoomFor(FName ItemId) const
{
	for (const FMMOSupply& Supply : Supplies) { if (Supply.ItemId == ItemId) { return Supply.Count < MaxCount; } }
	return Supplies.Num() < MaxKinds || Supplies.ContainsByPredicate([](const FMMOSupply& S) { return S.Count <= 0; });
}

bool UMMOSupplyComponent::Add(FName ItemId, int32 Count)
{
	if (!GetOwner()->HasAuthority() || ItemId.IsNone() || Count <= 0 || !HasRoomFor(ItemId)) { return false; }
	FMMOSupply* Entry = Supplies.FindByPredicate([ItemId](const FMMOSupply& S) { return S.ItemId == ItemId; });
	if (!Entry)
	{
		// What ran out keeps its place on the bar until somebody else needs it.
		Entry = Supplies.Num() < MaxKinds ? &Supplies.AddDefaulted_GetRef() : Supplies.FindByPredicate([](const FMMOSupply& S) { return S.Count <= 0; });
		*Entry = { ItemId, 0 };
	}
	Entry->Count = FMath::Min<int32>(MaxCount, Entry->Count + Count);
	return true;
}

bool UMMOSupplyComponent::Take(FName ItemId, int32 Count)
{
	FMMOSupply* Entry = Supplies.FindByPredicate([ItemId](const FMMOSupply& S) { return S.ItemId == ItemId; });
	if (!GetOwner()->HasAuthority() || !Entry || Count < 1 || Entry->Count < Count) { return false; }
	Entry->Count -= Count;
	return true;
}

void UMMOSupplyComponent::Restore(const TArray<FMMOSupply>& In)
{
	Supplies.Reset();
	const AMMOPlayerCharacter* Player = GetPlayer();
	for (const FMMOSupply& Supply : In)
	{
		// The item may be gone from the table since.
		if (Player && Player->GetInventory() && Player->GetInventory()->GetItemDef(Supply.ItemId).Consumable.IsValid()) { Add(Supply.ItemId, Supply.Count); }
	}
}

bool UMMOSupplyComponent::GetSlotInfo(int32 Slot, FMMOSlotInfo& Out) const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const UWeaponComponent* Potions = Player ? Player->GetWeaponComponent() : nullptr;
	const int32 Index = Slot - FirstSlot;
	if (!Potions || Index < 0 || Index >= GetSlotCount()) { return false; }
	if (Index < NumPotions)
	{
		const bool bHeal = Index == 0;
		Out = { bHeal ? LOCTEXT("HealPotion", "Health Potion") : LOCTEXT("ManaPotion", "Mana Potion"), nullptr, uint8(EMMOIcon::Potion),
			bHeal ? FLinearColor(0.95f, 0.12f, 0.1f) : FLinearColor(0.15f, 0.35f, 1.f), 0.f, PotionCooldown, 0.f, bHeal ? Potions->GetHealPotions() : Potions->GetManaPotions() };
		return true;
	}
	const FMMOSupply& Supply = Supplies[Index - NumPotions];
	const FMMOItemDef Item = Player->GetInventory()->GetItemDef(Supply.ItemId);
	const bool bElixir = Item.Consumable.Kind == EMMOConsumableKind::Elixir;
	Out = { Item.DisplayName, Item.Icon, uint8(bElixir ? EMMOIcon::Potion : Item.Consumable.Kind == EMMOConsumableKind::Drink ? EMMOIcon::Drop : EMMOIcon::Leaf),
		Item.Look.Color, 0.f, bElixir ? PotionCooldown : 0.f, bElixir ? 0.f : Item.Consumable.Seconds, Supply.Count };
	return true;
}

float UMMOSupplyComponent::GetCooldownRemaining(int32 Slot) const
{
	FMMOSlotInfo Info;
	return GetSlotInfo(Slot, Info) && Info.Cooldown > 0.f ? FMath::Max(0.f, PotionReady - Now()) : 0.f;
}

TArray<FText> UMMOSupplyComponent::DescribeSlot(int32 Slot) const
{
	const int32 Index = Slot - FirstSlot;
	if (Index < 0 || Index >= GetSlotCount()) { return {}; }
	if (Index < NumPotions)
	{
		return { FText::Format(Index == 0 ? LOCTEXT("PotionHealth", "Restores {0}% health at once") : LOCTEXT("PotionMana", "Restores {0}% mana at once"), FText::AsNumber(FMath::RoundToInt(PotionAmount * 100.f))) };
	}
	return Describe(GetPlayer()->GetInventory()->GetItemDef(Supplies[Index - NumPotions].ItemId).Consumable);
}

TArray<FText> UMMOSupplyComponent::Describe(const FMMOConsumable& What)
{
	TArray<FText> Lines;
	const bool bMeal = What.Kind != EMMOConsumableKind::Elixir;
	auto Gives = [&](float Part, const FText& Name)
	{
		if (Part <= 0.f) { return; }
		const FText Percent = FText::AsNumber(FMath::RoundToInt(Part * 100.f));
		Lines.Add(bMeal ? FText::Format(LOCTEXT("Over", "{0}% {1} over {2} s"), Percent, Name, FText::AsNumber(FMath::RoundToInt(What.Seconds))) : FText::Format(LOCTEXT("AtOnce", "{0}% {1} at once"), Percent, Name));
	};
	Gives(What.Health, LOCTEXT("Health", "Health"));
	Gives(What.Mana, LOCTEXT("Mana", "Mana"));
	for (const FMMOStatusApply& Buff : What.Buffs) { Lines.Add(MMODescribeStatus(Buff)); }
	if (bMeal) { Lines.Add(LOCTEXT("Sits", "While sitting. Standing up or being hit ends it.")); }
	return Lines;
}

// ---- Using it -----------------------------------------------------------------------------------

void UMMOSupplyComponent::Restore(float Health, float Mana)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	UAttributeSetBase* A = Player ? Player->Attributes : nullptr;
	if (!A) { return; }
	if (Health > 0.f && A->GetHealth() < A->GetMaxHealth()) { UMMOGameplayAbility::ApplyEffectDamage(Player, A->GetMaxHealth() * Health, Player); }
	if (Mana > 0.f) { A->SetAttributeMana(FMath::Min(A->GetMaxMana(), A->GetMana() + A->GetMaxMana() * Mana)); }
}

void UMMOSupplyComponent::DrinkPotion(bool bHeal)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	const UAttributeSetBase* A = Player->Attributes;
	UWeaponComponent* Potions = Player->GetWeaponComponent();
	if (!A || !Potions || Now() < PotionReady) { return; }
	if (bHeal ? A->GetHealth() >= A->GetMaxHealth() - 0.5f : A->GetMana() >= A->GetMaxMana() - 0.5f)
	{
		Player->Client_Notice(bHeal ? LOCTEXT("HealthFull", "You are at full health") : LOCTEXT("ManaFull", "You are at full mana"));
		return;
	}
	if (!(bHeal ? Potions->ConsumeHealPotion() : Potions->ConsumeManaPotion())) { Player->Client_Notice(LOCTEXT("NoPotion", "You have none left. Merchants sell it.")); return; }
	Restore(bHeal ? PotionAmount : 0.f, bHeal ? 0.f : PotionAmount);
	PotionReady = Now() + PotionCooldown;
	Multicast_Drink(bHeal ? 0 : 1);
	Player->ForceNetUpdate();
}

void UMMOSupplyComponent::UseSlot(int32 Slot)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	const int32 Index = Slot - FirstSlot;
	if (!Player || !Player->HasAuthority() || !Player->Attributes || Player->IsMMODead() || Player->IsIncapacitated() || Index < 0 || Index >= GetSlotCount()) { return; }
	if (Index < NumPotions) { DrinkPotion(Index == 0); return; }

	FMMOSupply& Supply = Supplies[Index - NumPotions];
	const FMMOItemDef Item = Player->GetInventory()->GetItemDef(Supply.ItemId);
	const FMMOConsumable& What = Item.Consumable;
	if (!What.IsValid()) { return; }
	if (Supply.Count <= 0) { Player->Client_Notice(LOCTEXT("NoPotion", "You have none left. Merchants sell it.")); return; }
	if (Player->GetProgression() && Player->GetProgression()->Level < Item.RequiredLevel)
	{
		Player->Client_Notice(FText::Format(LOCTEXT("Level", "Requires level {0}"), FText::AsNumber(Item.RequiredLevel)));
		return;
	}
	if (What.Kind == EMMOConsumableKind::Elixir)
	{
		if (Now() < PotionReady) { return; }
		--Supply.Count;
		PotionReady = Now() + PotionCooldown;
		Restore(What.Health, What.Mana);
		for (const FMMOStatusApply& Buff : What.Buffs) { UMMOStatusComponent::Apply(Player, Buff, Player); }
		Multicast_Drink(2);
		Player->ForceNetUpdate();
		return;
	}
	if (IsEating() || Player->IsCasting()) { return; }
	if (Player->GetMount()) { Player->Client_Notice(LOCTEXT("Mounted", "Dismount to do that")); return; }
	if (FMath::Abs(Player->GetVelocity().Z) > 50.0 || Player->GetVelocity().Size2D() > 50.0) { Player->Client_Notice(LOCTEXT("Moving", "Stand still to do that")); return; }
	if (Now() - Player->GetLastFightTime() < 4.f) { Player->Client_Notice(LOCTEXT("Fighting", "Not in the middle of a fight")); return; }
	--Supply.Count;
	Meal = Supply.ItemId;
	MealStart = Now();
	MealEnd = MealStart + FMath::Max(1.f, What.Seconds);
	NextBite = MealStart + 1.f;
	MealPlace = Player->GetActorLocation();
	LastHealth = Player->Attributes->GetHealth();
	SetComponentTickEnabled(true);
	OnRep_Meal();
	Player->ForceNetUpdate();
}

void UMMOSupplyComponent::StopMeal()
{
	if (Meal.IsNone()) { return; }
	Meal = NAME_None;
	SetComponentTickEnabled(false);
	OnRep_Meal();
	GetOwner()->ForceNetUpdate();
}

float UMMOSupplyComponent::GetMealProgress() const
{
	return IsEating() && MealEnd > MealStart ? FMath::Clamp((Now() - MealStart) / (MealEnd - MealStart), 0.f, 1.f) : 0.f;
}

void UMMOSupplyComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || !Player->HasAuthority() || !IsEating() || !Player->Attributes) { return; }
	const float Health = Player->Attributes->GetHealth();
	if (Player->IsMMODead() || Player->IsIncapacitated() || Player->GetMount() || Player->IsCasting() || Health < LastHealth - 0.5f || Now() - Player->GetLastFightTime() < 1.f
		|| FVector::DistSquared(MealPlace, Player->GetActorLocation()) > FMath::Square(25.0))
	{
		StopMeal();
		return;
	}
	const FMMOConsumable What = Player->GetInventory()->GetItemDef(Meal).Consumable;
	const float Bites = FMath::Max(1.f, FMath::RoundToFloat(What.Seconds));
	while (NextBite <= FMath::Min(Now(), MealEnd) + 0.01f)
	{
		Restore(What.Health / Bites, What.Mana / Bites);
		NextBite += (MealEnd - MealStart) / Bites;
	}
	LastHealth = Player->Attributes->GetHealth();
	if (Now() >= MealEnd)
	{
		for (const FMMOStatusApply& Buff : What.Buffs) { UMMOStatusComponent::Apply(Player, Buff, Player); }
		StopMeal();
	}
}

// ---- What one sees ------------------------------------------------------------------------------

void UMMOSupplyComponent::OnRep_Meal()
{
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || GetNetMode() == NM_DedicatedServer) { return; }
	if (Held) { Held->DestroyComponent(); Held = nullptr; }
	if (MealSound) { MealSound->FadeOut(0.2f, 0.f); MealSound = nullptr; }
	Player->SetWeaponPutAway(IsEating());
	if (!IsEating() || !Player->GetMesh()) { return; }
	const FMMOItemDef Item = Player->GetInventory()->GetItemDef(Meal);
	if (Item.Parts.Num() && Item.Parts[0].Mesh)
	{
		Held = NewObject<UStaticMeshComponent>(Player);
		Held->SetStaticMesh(Item.Parts[0].Mesh);
		Held->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Held->SetCanEverAffectNavigation(false);
		Held->SetupAttachment(Player->GetMesh(), Item.Parts[0].Bone);
		Held->SetRelativeTransform(Item.Parts[0].Offset);
		Held->RegisterComponent();
	}
	if (USoundBase* Sound = Item.Consumable.Kind == EMMOConsumableKind::Drink ? DrinkSound : EatSound)
	{
		MealSound = UGameplayStatics::SpawnSoundAttached(UMMOSoundSet::Pick(Sound), Player->GetRootComponent());
	}
}

void UMMOSupplyComponent::Multicast_Drink_Implementation(uint8 Which)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || GetNetMode() == NM_DedicatedServer) { return; }
	UMMOEffectSubsystem* Effects = GetWorld()->GetSubsystem<UMMOEffectSubsystem>();
	const UMMOStatusVisuals* Visuals = Player->GetStatus() ? Player->GetStatus()->GetVisuals() : nullptr;
	const TObjectPtr<UMMOAbilityVisual>* Visual = Visuals && Which < 2 ? Visuals->Visuals.Find(Which == 0 ? EMMOStatus::Regen : EMMOStatus::Insight) : nullptr; // an elixir shows its own statuses
	if (Effects && Visual) { Effects->PlayCast(*Visual, Player, 1.5f, TEXT("Potion")); }
	if (PotionSound) { UGameplayStatics::PlaySoundAtLocation(this, UMMOSoundSet::Pick(PotionSound), Player->GetActorLocation()); }
}

#undef LOCTEXT_NAMESPACE
