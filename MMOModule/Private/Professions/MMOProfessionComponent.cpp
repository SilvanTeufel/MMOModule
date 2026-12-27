// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Professions/MMOProfessionComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/WeaponComponent.h"
#include "Engine/DataTable.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "Instances/MMOPortal.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Kismet/GameplayStatics.h"
#include "MMOLog.h"
#include "Net/UnrealNetwork.h"
#include "Professions/MMOResourceNode.h"
#include "Store/MMOVendor.h"
#include "Visual/MMOSoundSet.h"

#define LOCTEXT_NAMESPACE "MMOProfessions"

FText MMOProfessions::Name(EMMOProfession Profession)
{
	switch (Profession)
	{
	case EMMOProfession::Alchemist:   return LOCTEXT("Alchemist", "Herbalist and Alchemist");
	case EMMOProfession::Armorer:     return LOCTEXT("Armorer", "Woodcutter, Miner and Armorer");
	case EMMOProfession::Weaponsmith: return LOCTEXT("Weaponsmith", "Woodcutter, Miner and Weaponsmith");
	case EMMOProfession::Jeweler:     return LOCTEXT("Jeweler", "Woodcutter, Miner and Ringsmith");
	default:                          return LOCTEXT("NoProfession", "No profession");
	}
}

FText MMOProfessions::About(EMMOProfession Profession)
{
	switch (Profession)
	{
	case EMMOProfession::Alchemist:   return LOCTEXT("AlchemistAbout", "Gathers herbs and brews potions and elixirs.");
	case EMMOProfession::Armorer:     return LOCTEXT("ArmorerAbout", "Fells trees, mines ore and makes helmets, armor, bracers and belts.");
	case EMMOProfession::Weaponsmith: return LOCTEXT("WeaponsmithAbout", "Fells trees, mines ore and makes weapons for every class.");
	case EMMOProfession::Jeweler:     return LOCTEXT("JewelerAbout", "Fells trees, mines ore and makes rings and necklaces.");
	default:                          return FText::GetEmpty();
	}
}

bool MMOProfessions::CanDo(EMMOProfession Profession, EMMOWork Work)
{
	if (Profession == EMMOProfession::None || Work == EMMOWork::None) { return false; }
	return IsMaking(Work) || (Work == EMMOWork::Herb) == (Profession == EMMOProfession::Alchemist);
}

UMMOProfessionComponent::UMMOProfessionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false; // only while somebody works
	SetIsReplicatedByDefault(true);
}

void UMMOProfessionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UMMOProfessionComponent, Profession, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOProfessionComponent, Skill, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOProfessionComponent, Materials, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMOProfessionComponent, TimesLeft, COND_OwnerOnly);
	DOREPLIFETIME(UMMOProfessionComponent, Work);
}

void UMMOProfessionComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (Work.Node && Work.Node->GetWorker() == GetOwner()) { Work.Node->SetWorker(nullptr); }
	Super::EndPlay(Reason);
}

AMMOPlayerCharacter* UMMOProfessionComponent::GetPlayer() const { return Cast<AMMOPlayerCharacter>(GetOwner()); }

float UMMOProfessionComponent::Now() const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	return Player ? Player->GetSyncedTimeSeconds() : 0.f;
}

// ---- Materials ----------------------------------------------------------------------------------

int32 UMMOProfessionComponent::GetMaterialCount(FName ItemId) const
{
	const FMMOSupply* Found = Materials.FindByPredicate([ItemId](const FMMOSupply& S) { return S.ItemId == ItemId; });
	return Found ? Found->Count : 0;
}

void UMMOProfessionComponent::AddMaterial(FName ItemId, int32 Count)
{
	if (!GetOwner()->HasAuthority() || ItemId.IsNone() || Count <= 0) { return; }
	FMMOSupply* Entry = Materials.FindByPredicate([ItemId](const FMMOSupply& S) { return S.ItemId == ItemId; });
	if (!Entry) { Entry = &Materials.Add_GetRef({ ItemId, 0 }); }
	Entry->Count = FMath::Min<int32>(MaxStack, Entry->Count + Count);
	Client_Gained(ItemId, Count);
	if (UMMOInventoryComponent* Bag = GetPlayer()->GetInventory()) { Bag->OnBagChanged.Broadcast(); }
}

bool UMMOProfessionComponent::TakeMaterial(FName ItemId, int32 Count)
{
	const int32 Index = Materials.IndexOfByPredicate([ItemId](const FMMOSupply& S) { return S.ItemId == ItemId; });
	if (!GetOwner()->HasAuthority() || Count <= 0 || Index == INDEX_NONE || Materials[Index].Count < Count) { return false; }
	Materials[Index].Count -= Count;
	if (Materials[Index].Count == 0) { Materials.RemoveAt(Index); }
	return true;
}

void UMMOProfessionComponent::Client_Gained_Implementation(FName ItemId, int32 Count)
{
	Gains.Add({ ItemId, Count, GetWorld()->GetRealTimeSeconds() });
	if (Gains.Num() > 6) { Gains.RemoveAt(0); }
}

void UMMOProfessionComponent::Restore(EMMOProfession InProfession, int32 InSkill, const TArray<FMMOSupply>& InMaterials)
{
	Profession = InProfession < EMMOProfession::Count ? InProfession : EMMOProfession::None;
	Skill = uint8(FMath::Clamp<int32>(InSkill, 0, MaxSkill));
	Materials.Reset();
	const UMMOInventoryComponent* Bag = GetPlayer() ? GetPlayer()->GetInventory() : nullptr;
	for (const FMMOSupply& Each : InMaterials)
	{
		if (Each.Count > 0 && Bag && Bag->GetItemDef(Each.ItemId).bMaterial) { Materials.Add({ Each.ItemId, FMath::Min<int32>(MaxStack, Each.Count) }); }
	}
}

void UMMOProfessionComponent::RollMaterials(int32 MobLevel)
{
	const UMMOInventoryComponent* Bag = GetPlayer() ? GetPlayer()->GetInventory() : nullptr;
	if (!Bag || !Bag->ItemTable) { return; }
	Bag->ItemTable->ForeachRow<FMMOItemDef>(TEXT("MMOMaterials"), [&](const FName& Id, const FMMOItemDef& Item)
	{
		if (Item.bMaterial && Item.DropChance > 0.f && MobLevel >= Item.DropLevel && FMath::FRand() < Item.DropChance) { AddMaterial(Id, 1); }
	});
}

void UMMOProfessionComponent::Server_SellMaterial_Implementation(FName ItemId, int32 Count)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	UWeaponComponent* Wallet = Player ? Player->GetWeaponComponent() : nullptr;
	if (!Wallet || !Player->GetCurrentVendor() || Player->GetCurrentVendor()->bContractBoard) { return; }
	Count = FMath::Min(Count, GetMaterialCount(ItemId));
	if (!TakeMaterial(ItemId, Count)) { return; }
	const UMMOInventoryComponent* Bag = Player->GetInventory();
	Wallet->AddGold(FMath::Max(1, FMath::RoundToInt(Bag->GetItemDef(ItemId).Price * Bag->SellPriceFraction)) * Count);
}

// ---- Learning -----------------------------------------------------------------------------------

bool UMMOProfessionComponent::Learn(EMMOProfession New)
{
	if (!GetOwner()->HasAuthority() || New == EMMOProfession::None || New >= EMMOProfession::Count || Profession == New) { return false; }
	if (Profession != EMMOProfession::None)
	{
		GetPlayer()->Client_Notice(LOCTEXT("OnlyOne", "You already have a profession. Give it up first."));
		return false;
	}
	Profession = New;
	Skill = 0;
	return true;
}

void UMMOProfessionComponent::Server_Learn_Implementation(EMMOProfession New)
{
	if (AMMOPortal::FindNear(*GetPlayer(), EMMOPortalKind::Trainer, 200.f)) { Learn(New); }
}

void UMMOProfessionComponent::Server_Forget_Implementation()
{
	if (!AMMOPortal::FindNear(*GetPlayer(), EMMOPortalKind::Trainer, 200.f)) { return; }
	StopWork();
	Profession = EMMOProfession::None;
	Skill = 0;
}

void UMMOProfessionComponent::GainSkill(int32 Difficulty)
{
	// The harder it is, the surer something is learned.
	const float Chance = FMath::Clamp(1.f - (int32(Skill) - Difficulty) / 30.f, 0.f, 1.f);
	if (Skill < MaxSkill && FMath::FRand() < Chance) { ++Skill; }
}

// ---- Recipes ------------------------------------------------------------------------------------

const FMMORecipe* UMMOProfessionComponent::FindRecipe(FName Id) const
{
	return RecipeTable && !Id.IsNone() ? RecipeTable->FindRow<FMMORecipe>(Id, TEXT("MMORecipes"), false) : nullptr;
}

TArray<FName> UMMOProfessionComponent::GetRecipes(EMMOProfession Of) const
{
	TArray<FName> Ids;
	if (!RecipeTable) { return Ids; }
	RecipeTable->ForeachRow<FMMORecipe>(TEXT("MMORecipes"), [&](const FName& Id, const FMMORecipe& Recipe) { if (Recipe.Profession == Of) { Ids.Add(Id); } });
	Ids.StableSort([this](const FName& A, const FName& B) { return FindRecipe(A)->Skill < FindRecipe(B)->Skill; });
	return Ids;
}

int32 UMMOProfessionComponent::CanMake(const FMMORecipe& Recipe) const
{
	int32 Times = MaxAtOnce;
	for (const FMMOSupply& Needs : Recipe.Materials) { Times = FMath::Min(Times, GetMaterialCount(Needs.ItemId) / FMath::Max(1, Needs.Count)); }
	return Times;
}

bool UMMOProfessionComponent::HasRoom(const FMMORecipe& Recipe, FText& Why) const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const UMMOInventoryComponent* Bag = Player->GetInventory();
	const FMMOItemDef Item = Bag->GetItemDef(Recipe.Result);
	if (!Item.IsValid() || Item.bMaterial) { return true; }
	const bool bRoom = Item.Consumable.IsValid() ? Player->GetSupplies()->HasRoomFor(Recipe.Result) : Bag->GetBagCount() + Recipe.Count <= Bag->GetBagCapacity();
	if (!bRoom) { Why = Item.Consumable.IsValid() ? NSLOCTEXT("MMO", "SuppliesFull", "There is no room left on the supply bar") : NSLOCTEXT("MMO", "BagFull", "Your bag is full"); }
	return bRoom;
}

// ---- Working ------------------------------------------------------------------------------------

bool UMMOProfessionComponent::IsFree(FText& Why) const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || !Player->HasAuthority() || Player->IsMMODead() || Player->IsIncapacitated() || Player->IsCasting() || IsWorking()) { return false; }
	if (Player->GetMount()) { Why = LOCTEXT("Mounted", "Dismount to do that"); return false; }
	if (Player->GetVelocity().Size() > 60.0) { Why = LOCTEXT("Moving", "Stand still to do that"); return false; }
	if (Now() - Player->GetLastFightTime() < 4.f) { Why = LOCTEXT("Fighting", "Not in the middle of a fight"); return false; }
	return true;
}

bool UMMOProfessionComponent::StartGather(AMMOResourceNode* Node)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Node || Node->IsGone() || !Player) { return false; }
	FText Why;
	if (!MMOProfessions::CanDo(Profession, Node->Kind)) { Why = Node->Kind == EMMOWork::Herb ? LOCTEXT("NeedsHerbalist", "Only herbalists know how to pick this") : LOCTEXT("NeedsSmith", "Only woodcutters and miners can do that"); }
	else if (Skill < Node->Skill) { Why = FText::Format(LOCTEXT("NeedsSkill", "Requires a skill of {0}"), FText::AsNumber(Node->Skill)); }
	else if (Node->GetWorker() && Node->GetWorker() != Player) { Why = LOCTEXT("Taken", "Somebody is already working here"); }
	else if (FVector::Dist2D(Node->GetActorLocation(), Player->GetActorLocation()) > Node->InteractRadius + 100.0) { Why = NSLOCTEXT("MMO", "TooFar", "Target is too far away"); }
	if (!Why.IsEmpty() || !IsFree(Why))
	{
		if (!Why.IsEmpty()) { Player->Client_Notice(Why); }
		return false;
	}
	Node->SetWorker(Player);
	Begin(Node->Kind, Node, NAME_None, Node->GetWorkSeconds());
	return true;
}

bool UMMOProfessionComponent::StartCraft(FName Id, int32 Times)
{
	const FMMORecipe* Recipe = FindRecipe(Id);
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Recipe || !Player || Recipe->Profession != Profession) { return false; }
	FText Why;
	if (Skill < Recipe->Skill) { Why = FText::Format(LOCTEXT("NeedsSkill", "Requires a skill of {0}"), FText::AsNumber(Recipe->Skill)); }
	else if (CanMake(*Recipe) < 1) { Why = LOCTEXT("NoMaterials", "You do not have the materials"); }
	else { HasRoom(*Recipe, Why); }
	if (!Why.IsEmpty() || !IsFree(Why))
	{
		if (!Why.IsEmpty()) { Player->Client_Notice(Why); }
		return false;
	}
	TimesLeft = uint8(FMath::Clamp(Times, 1, CanMake(*Recipe)));
	Begin(Profession == EMMOProfession::Alchemist ? EMMOWork::Brew : EMMOWork::Craft, nullptr, Id, FMath::Max(0.5f, Recipe->Seconds));
	return true;
}

void UMMOProfessionComponent::Server_Craft_Implementation(FName Recipe, int32 Times) { StartCraft(Recipe, Times); }
void UMMOProfessionComponent::Server_Stop_Implementation() { StopWork(); }

void UMMOProfessionComponent::Server_Fell_Implementation(FVector_NetQuantize Where)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	FTransform At;
	int32 Kind = INDEX_NONE;
	if (!Player || IsWorking() || FVector::Dist2D(Where, Player->GetActorLocation()) > 260.0) { return; }
	if (!MMOProfessions::CanDo(Profession, EMMOWork::Chop)) { Player->Client_Notice(LOCTEXT("NeedsSmith", "Only woodcutters and miners can do that")); return; }
	FText Why;
	if (!IsFree(Why)) { if (!Why.IsEmpty()) { Player->Client_Notice(Why); } return; }
	if (!AMMOResourceNode::FindTree(*GetWorld(), Where + FVector(0.0, 0.0, 80.0), 60.f, At, Kind)) { return; }
	AMMOResourceNode* Node = AMMOResourceNode::MakeTree(*GetWorld(), At, Kind);
	if (Node && !StartGather(Node)) { Node->Destroy(); } // too hard: the instance returns
}

void UMMOProfessionComponent::Begin(EMMOWork Kind, AMMOResourceNode* Node, FName Recipe, float Seconds)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	Work.Kind = Kind;
	Work.Node = Node;
	Work.Recipe = Recipe;
	Work.Start = Now();
	Work.End = Work.Start + Seconds;
	Place = Player->GetActorLocation();
	LastHealth = Player->Attributes ? Player->Attributes->GetHealth() : 0.f;
	Player->GetSupplies()->StopMeal();
	OnRep_Work();
	Player->ForceNetUpdate();
}

void UMMOProfessionComponent::StopWork()
{
	if (!IsWorking() || !GetOwner()->HasAuthority()) { return; }
	if (Work.Node && Work.Node->GetWorker() == GetOwner()) { Work.Node->SetWorker(nullptr); }
	Work = FMMOWorkState();
	TimesLeft = 0;
	OnRep_Work();
	GetOwner()->ForceNetUpdate();
}

void UMMOProfessionComponent::Finish()
{
	AMMOPlayerCharacter* Player = GetPlayer();
	if (AMMOResourceNode* Node = Work.Node)
	{
		const int32 Difficulty = Node->Skill;
		StopWork();
		Node->Harvest(*Player);
		GainSkill(Difficulty);
		return;
	}
	const FName Id = Work.Recipe;
	const FMMORecipe* Recipe = FindRecipe(Id);
	FText Why;
	if (!Recipe || CanMake(*Recipe) < 1 || !HasRoom(*Recipe, Why)) { if (!Why.IsEmpty()) { Player->Client_Notice(Why); } StopWork(); return; }
	for (const FMMOSupply& Needs : Recipe->Materials) { TakeMaterial(Needs.ItemId, Needs.Count); }
	if (UWeaponComponent* Potions = Player->GetWeaponComponent())
	{
		if (Recipe->HealPotions > 0) { Potions->AddHealPotions(Recipe->HealPotions); }
		if (Recipe->ManaPotions > 0) { Potions->AddManaPotions(Recipe->ManaPotions); }
	}
	for (int32 i = 0; i < Recipe->Count && !Recipe->Result.IsNone(); ++i) { Player->GetInventory()->AddToBagById(Recipe->Result); }
	if (!Recipe->Result.IsNone()) { Client_Gained(Recipe->Result, Recipe->Count); }
	UE_LOG(LogMMO, Log, TEXT("%s made %s (skill %d)."), *Player->GetName(), *Id.ToString(), Skill);
	GainSkill(Recipe->Skill);
	const int32 Left = int32(TimesLeft) - 1;
	StopWork();
	if (Left > 0 && CanMake(*Recipe) > 0) { StartCraft(Id, Left); }
}

float UMMOProfessionComponent::GetProgress() const
{
	return IsWorking() && Work.End > Work.Start ? FMath::Clamp((Now() - Work.Start) / (Work.End - Work.Start), 0.f, 1.f) : 0.f;
}

float UMMOProfessionComponent::GetSecondsLeft() const
{
	return IsWorking() ? FMath::Max(0.f, Work.End - Now()) : 0.f;
}

FText UMMOProfessionComponent::GetWorkName() const
{
	if (MMOProfessions::IsMaking(Work.Kind))
	{
		const FMMORecipe* Recipe = FindRecipe(Work.Recipe);
		if (Recipe && !Recipe->Result.IsNone()) { return GetPlayer()->GetInventory()->GetItemDef(Recipe->Result).DisplayName; }
		return Recipe && Recipe->HealPotions > 0 ? NSLOCTEXT("MMOHUD", "HealthPotion", "Health Potion") : NSLOCTEXT("MMOHUD", "ManaPotion", "Mana Potion");
	}
	return Work.Kind == EMMOWork::Chop ? LOCTEXT("Chopping", "Felling the tree") : Work.Kind == EMMOWork::Mine ? LOCTEXT("Mining", "Mining ore") : LOCTEXT("Picking", "Gathering herbs");
}

void UMMOProfessionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(DeltaTime, TickType, TickFunction);
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || !IsWorking()) { SetComponentTickEnabled(false); return; }

	// Every machine counts the blows itself.
	if (GetNetMode() != NM_DedicatedServer && Work.Kind != EMMOWork::Herb)
	{
		const int32 Due = FMath::Max(0, FMath::FloorToInt((Now() - Work.Start) / StrikeSeconds + 1.f - StrikeAt));
		if (Due > StrikesShown)
		{
			StrikesShown = Due;
			if (Work.Node) { Work.Node->ShowStrike(Player->GetActorLocation()); }
			const TObjectPtr<USoundBase>* Sound = StrikeSounds.Find(Work.Kind);
			if (Sound && *Sound) { UGameplayStatics::PlaySoundAtLocation(this, UMMOSoundSet::Pick(*Sound), Player->GetActorLocation() + Player->GetActorForwardVector() * 80.0, 1.f, FMath::FRandRange(0.92f, 1.08f)); }
		}
	}

	if (!Player->HasAuthority()) { return; }
	const float Health = Player->Attributes ? Player->Attributes->GetHealth() : 0.f;
	if (Player->IsMMODead() || Player->IsIncapacitated() || Player->GetMount() || Player->IsCasting() || Player->GetSupplies()->IsEating() || Health < LastHealth - 0.5f
		|| FVector::DistSquared(Place, Player->GetActorLocation()) > FMath::Square(30.0) || (!MMOProfessions::IsMaking(Work.Kind) && (!Work.Node || Work.Node->IsGone())))
	{
		StopWork();
		return;
	}
	LastHealth = Health;
	if (Now() >= Work.End) { Finish(); }
}

// ---- What one sees ------------------------------------------------------------------------------

void UMMOProfessionComponent::OnRep_Work()
{
	SetComponentTickEnabled(IsWorking());
	StrikesShown = 0;
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || GetNetMode() == NM_DedicatedServer) { return; }
	if (!IsWorking() && Shown != EMMOWork::None && Shown != EMMOWork::Chop && Player->IsLocallyControlled() && DoneSound && Now() >= ShownEnd - 0.3f) { UGameplayStatics::PlaySound2D(this, UMMOSoundSet::Pick(DoneSound), 0.6f); }
	ShownEnd = Work.End; // broken off before that: no sound of success
	if (Shown == Work.Kind) { return; }
	Shown = Work.Kind;
	if (Held) { Held->DestroyComponent(); Held = nullptr; }
	if (Bench) { Bench->DestroyComponent(); Bench = nullptr; }
	if (const TObjectPtr<UStaticMesh>* Stand = Benches.Find(Work.Kind); Stand && *Stand && Player->GetMesh())
	{
		// On the ground in front, where the hammer comes down.
		FVector At = Player->GetActorLocation() + Player->GetActorForwardVector() * 78.0;
		FHitResult Hit;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MMOBench), false, Player);
		if (GetWorld()->LineTraceSingleByObjectType(Hit, At + FVector(0.0, 0.0, 60.0), At - FVector(0.0, 0.0, 250.0), FCollisionObjectQueryParams(ECC_WorldStatic), Params)) { At = Hit.ImpactPoint; }
		Bench = NewObject<UStaticMeshComponent>(Player);
		Bench->SetStaticMesh(*Stand);
		Bench->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Bench->SetCanEverAffectNavigation(false);
		Bench->SetUsingAbsoluteLocation(true);
		Bench->SetUsingAbsoluteRotation(true);
		Bench->SetUsingAbsoluteScale(true);
		Bench->SetupAttachment(Player->GetRootComponent());
		Bench->SetRelativeLocationAndRotation(At, FRotator(0.0, Player->GetActorRotation().Yaw, 0.0));
		Bench->RegisterComponent();
	}
	Player->SetWeaponPutAway(IsWorking());
	const FMMOItemPart* Tool = Tools.Find(Work.Kind);
	if (!Tool || !Tool->Mesh || !Player->GetMesh()) { return; }
	Held = NewObject<UStaticMeshComponent>(Player);
	Held->SetStaticMesh(Tool->Mesh);
	Held->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Held->SetCanEverAffectNavigation(false);
	Held->SetReceivesDecals(false);
	Held->SetupAttachment(Player->GetMesh(), Tool->Bone);
	Held->SetRelativeTransform(Tool->Offset);
	Held->RegisterComponent();
	const float Look[] = { 0.42f, 0.44f, 0.48f, 0.9f, 0.35f, 0.f, 0.f, 1.f };
	for (int32 i = 0; i < UE_ARRAY_COUNT(Look); ++i) { Held->SetCustomPrimitiveDataFloat(i, Look[i]); }
}

bool UMMOProfessionComponent::FindTree(FVector& Out)
{
	const double Time = GetWorld()->GetRealTimeSeconds();
	if (Time - TreeChecked > 0.2)
	{
		TreeChecked = Time;
		FTransform At;
		int32 Kind = INDEX_NONE;
		const AMMOPlayerCharacter* Player = GetPlayer();
		bTree = Player && !IsWorking() && MMOProfessions::CanDo(Profession, EMMOWork::Chop) && AMMOResourceNode::FindTree(*GetWorld(), Player->GetActorLocation(), 125.f, At, Kind);
		if (bTree) { Tree = At.GetLocation(); }
	}
	Out = Tree;
	return bTree;
}

#undef LOCTEXT_NAMESPACE
