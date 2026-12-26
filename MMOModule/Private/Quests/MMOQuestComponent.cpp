// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Quests/MMOQuestComponent.h"
#include "Quests/MMOContracts.h"
#include "Spawning/MMOMobSpawner.h"
#include "Quests/MMOQuestTextService.h"
#include "Quests/MMOQuestTextLibrary.h"
#include "Quests/MMOEscortNpc.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Store/MMOVendor.h"
#include "Progression/MMOProgressionComponent.h"
#include "Inventory/MMOInventoryComponent.h"
#include "GameModes/MMOZoneGameMode.h"
#include "GameStates/MMOZoneGameState.h"
#include "Components/WeaponComponent.h"
#include "Engine/DataTable.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Algo/Count.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

UMMOQuestComponent::UMMOQuestComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UMMOQuestComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UMMOQuestComponent, ActiveQuests, COND_OwnerOnly);
}

void UMMOQuestComponent::BeginPlay()
{
	Super::BeginPlay();
	// Server: tally quest progress off the same kill-scan that feeds XP/gold, and off bag changes.
	if (GetOwner() && GetOwner()->HasAuthority())
	{
		if (AMMOPlayerCharacter* P = GetPlayer())
		{
			if (UMMOInventoryComponent* Inv = P->GetInventory())
			{
				Inv->OnBagChanged.AddUObject(this, &UMMOQuestComponent::RefreshCollectObjectives);
			}
		}
	}
}

AMMOPlayerCharacter* UMMOQuestComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

FMMOActiveQuest* UMMOQuestComponent::FindQuest(FName QuestId)
{
	return ActiveQuests.FindByPredicate([&](const FMMOActiveQuest& Q) { return Q.QuestId == QuestId; });
}
const FMMOActiveQuest* UMMOQuestComponent::FindQuest(FName QuestId) const
{
	return ActiveQuests.FindByPredicate([&](const FMMOActiveQuest& Q) { return Q.QuestId == QuestId; });
}

FMMOActiveQuest UMMOQuestComponent::GetActiveQuestAt(int32 Index) const
{
	return ActiveQuests.IsValidIndex(Index) ? ActiveQuests[Index] : FMMOActiveQuest();
}

bool UMMOQuestComponent::HasQuest(FName QuestId) const { return FindQuest(QuestId) != nullptr; }

EMMOQuestState UMMOQuestComponent::GetQuestState(FName QuestId) const
{
	const FMMOActiveQuest* Q = FindQuest(QuestId);
	return Q ? Q->State : EMMOQuestState::Available;
}

int32 UMMOQuestComponent::GetQuestProgress(FName QuestId) const
{
	const FMMOActiveQuest* Q = FindQuest(QuestId);
	return Q ? Q->Progress : 0;
}

FMMOQuestDef UMMOQuestComponent::GetQuestDef(FName QuestId) const
{
	if (QuestTable && !QuestId.IsNone())
	{
		if (const FMMOQuestDef* Row = QuestTable->FindRow<FMMOQuestDef>(QuestId, TEXT("MMOQuest")))
		{
			FMMOQuestDef Copy = *Row;
			if (Copy.QuestId.IsNone()) { Copy.QuestId = QuestId; }
			return Copy;
		}
	}
	FMMOQuestDef Contract;
	if (UMMOContractSubsystem* Contracts = UMMOContractSubsystem::Get(this)) { Contracts->MakeQuest(QuestId, Contract); }
	return Contract;
}

bool UMMOQuestComponent::IsQuestCompleted(FName QuestId) const
{
	const FMMOActiveQuest* Q = FindQuest(QuestId);
	return Q && Q->State == EMMOQuestState::Completed;
}

bool UMMOQuestComponent::IsQuestAvailable(FName QuestId) const
{
	if (QuestId.IsNone() || HasQuest(QuestId))
	{
		return false; // already accepted or completed
	}
	const FMMOQuestDef Def = GetQuestDef(QuestId);
	if (!Def.IsValid())
	{
		return false;
	}
	if (!Def.Objective.KillTag.IsNone() && Def.bRepeatable)
	{
		const UMMOProgressionComponent* Progress = GetPlayer() ? GetPlayer()->GetProgression() : nullptr;
		const int32 Taken = Algo::CountIf(ActiveQuests, [](const FMMOActiveQuest& Q) { return UMMOContractSubsystem::IsContract(Q.QuestId); });
		if (!Progress || Progress->Level + UMMOContractSubsystem::LevelsAbove < Def.Level || Taken >= UMMOContractSubsystem::MaxActive) { return false; }
	}
	// Prerequisite chain gate.
	return Def.RequiredQuestId.IsNone() || IsQuestCompleted(Def.RequiredQuestId);
}

bool UMMOQuestComponent::AcceptQuest(FName QuestId)
{
	return AcceptQuestInternal(QuestId, /*bBypassVendor*/false);
}

bool UMMOQuestComponent::AcceptQuestInternal(FName QuestId, bool bBypassVendor)
{
	AMMOPlayerCharacter* P = GetPlayer();
	if (!P || !P->HasAuthority() || QuestId.IsNone() || HasQuest(QuestId))
	{
		return false;
	}
	const FMMOQuestDef Def = GetQuestDef(QuestId);
	if (!Def.IsValid())
	{
		return false;
	}
	// Prerequisite must be completed (chains).
	if (!Def.RequiredQuestId.IsNone() && !IsQuestCompleted(Def.RequiredQuestId))
	{
		UE_LOG(LogMMO, Log, TEXT("Accept '%s' refused: prerequisite '%s' not done."), *QuestId.ToString(), *Def.RequiredQuestId.ToString());
		return false;
	}
	// Must be offered by the vendor in range (unless a chain step auto-accepts it).
	if (!bBypassVendor)
	{
		const AMMOVendor* Vendor = P->GetCurrentVendor();
		const bool bOffered = Vendor && (UMMOContractSubsystem::IsContract(QuestId) ? Vendor->bContractBoard && IsQuestAvailable(QuestId) : Vendor->GetQuestsForOffer().Contains(QuestId));
		if (!bOffered)
		{
			UE_LOG(LogMMO, Log, TEXT("Accept quest '%s' refused: not offered here."), *QuestId.ToString());
			return false;
		}
	}

	FMMOActiveQuest NewQuest;
	NewQuest.QuestId = QuestId;
	NewQuest.Progress = 0;
	NewQuest.State = EMMOQuestState::Active;
	if (const AMMOVendor* Giver = P->GetCurrentVendor())
	{
		NewQuest.GiverVendorId = Giver->GetVendorId(); // for the turn-in HUD marker
	}
	ActiveQuests.Add(NewQuest);
	UE_LOG(LogMMO, Log, TEXT("Accepted quest '%s' (type %d, count %d)."),
		*QuestId.ToString(), (int32)Def.Objective.Type, Def.Objective.Count);

	// Escort quests spawn their NPC now; collect objectives may already be satisfied by the bag.
	if (Def.Objective.Type == EMMOObjectiveType::Escort)
	{
		StartEscort(QuestId);
	}
	RefreshCollectObjectives();
	return true;
}

void UMMOQuestComponent::MaybeComplete(FMMOActiveQuest& Q, const FMMOQuestDef& Def)
{
	if (Q.State != EMMOQuestState::Active)
	{
		return;
	}
	const bool bBinary = Def.Objective.Type == EMMOObjectiveType::TalkTo || Def.Objective.Type == EMMOObjectiveType::Escort;
	const int32 Goal = bBinary ? 1 : FMath::Max(1, Def.Objective.Count);
	if (Q.Progress >= Goal)
	{
		Q.State = EMMOQuestState::ReadyToTurnIn;
		UE_LOG(LogMMO, Log, TEXT("Quest '%s' ready to turn in (%d/%d)."), *Q.QuestId.ToString(), Q.Progress, Goal);
	}
}

void UMMOQuestComponent::AdvanceKillQuests(int32 Count, const AActor* Victim)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Count <= 0)
	{
		return;
	}
	for (FMMOActiveQuest& Q : ActiveQuests)
	{
		if (Q.State != EMMOQuestState::Active)
		{
			continue;
		}
		const FMMOQuestDef Def = GetQuestDef(Q.QuestId);
		if (Def.Objective.Type != EMMOObjectiveType::Kill || (!Def.Objective.KillTag.IsNone() && !(Victim && Victim->ActorHasTag(Def.Objective.KillTag))))
		{
			continue;
		}
		Q.Progress = FMath::Min(Q.Progress + Count, FMath::Max(1, Def.Objective.Count));
		MaybeComplete(Q, Def);
	}
}

void UMMOQuestComponent::RefreshCollectObjectives()
{
	AMMOPlayerCharacter* P = GetPlayer();
	UMMOInventoryComponent* Inv = P ? P->GetInventory() : nullptr;
	if (!Inv || !GetOwner()->HasAuthority())
	{
		return;
	}
	for (FMMOActiveQuest& Q : ActiveQuests)
	{
		if (Q.State != EMMOQuestState::Active)
		{
			continue;
		}
		const FMMOQuestDef Def = GetQuestDef(Q.QuestId);
		if (Def.Objective.Type != EMMOObjectiveType::Collect)
		{
			continue;
		}
		Q.Progress = FMath::Min(Inv->CountInBag(Def.Objective.CollectItemId), FMath::Max(1, Def.Objective.Count));
		MaybeComplete(Q, Def);
	}
}

AActor* UMMOQuestComponent::GetQuestMarkerTarget(const FMMOActiveQuest& Q) const
{
	if (Q.State == EMMOQuestState::ReadyToTurnIn)
	{
		return FindVendorById(Q.GiverVendorId);
	}
	if (Q.State != EMMOQuestState::Active)
	{
		return nullptr;
	}
	const FMMOQuestDef Def = GetQuestDef(Q.QuestId);
	if (Def.Objective.Type == EMMOObjectiveType::TalkTo)
	{
		return FindVendorById(Def.Objective.TalkToVendorId);
	}
	if (Def.Objective.Type == EMMOObjectiveType::Escort)
	{
		// Prefer the live escort NPC (client-safe iteration); fall back to the destination vendor.
		if (GetWorld())
		{
			for (TActorIterator<AMMOEscortNpc> It(GetWorld()); It; ++It)
			{
				if (It->GetQuestId() == Q.QuestId) { return *It; }
			}
		}
		return FindVendorById(Def.Objective.TalkToVendorId);
	}
	if (Def.Objective.Type == EMMOObjectiveType::Kill && !Def.Objective.KillTag.IsNone())
	{
		const UMMOContractSubsystem* Contracts = UMMOContractSubsystem::Get(this);
		return Contracts ? Contracts->FindNearest(Def.Objective.KillTag, GetOwner()->GetActorLocation()) : nullptr;
	}
	return nullptr; // other Kill / Collect quests have no fixed world location
}

AMMOVendor* UMMOQuestComponent::FindVendorById(FName VendorId) const
{
	if (VendorId.IsNone() || !GetWorld())
	{
		return nullptr;
	}
	for (TActorIterator<AMMOVendor> It(GetWorld()); It; ++It)
	{
		if (It->GetVendorId() == VendorId)
		{
			return *It;
		}
	}
	return nullptr;
}

void UMMOQuestComponent::StartEscort(FName QuestId)
{
	AMMOPlayerCharacter* P = GetPlayer();
	if (!P || !P->HasAuthority() || EscortNpcs.Contains(QuestId))
	{
		return;
	}
	const FMMOQuestDef Def = GetQuestDef(QuestId);
	const AMMOVendor* Dest = FindVendorById(Def.Objective.TalkToVendorId);
	if (!Dest)
	{
		UE_LOG(LogMMO, Warning, TEXT("Escort '%s': destination vendor '%s' not found."), *QuestId.ToString(), *Def.Objective.TalkToVendorId.ToString());
		return;
	}
	// Spawn at the giver (or the player) and trail toward the destination.
	const AMMOVendor* Giver = FindVendorById(FindQuest(QuestId) ? FindQuest(QuestId)->GiverVendorId : NAME_None);
	const FVector Spawn = Giver ? Giver->GetActorLocation() : P->GetActorLocation();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AMMOEscortNpc* Npc = GetWorld()->SpawnActor<AMMOEscortNpc>(AMMOEscortNpc::StaticClass(), FTransform(Spawn), Params);
	if (Npc)
	{
		Npc->BeginEscort(P, this, QuestId, Dest->GetActorLocation());
		EscortNpcs.Add(QuestId, Npc);
	}
}

void UMMOQuestComponent::ClearEscort(FName QuestId)
{
	if (TObjectPtr<AMMOEscortNpc>* Found = EscortNpcs.Find(QuestId))
	{
		if (*Found) { (*Found)->Destroy(); }
		EscortNpcs.Remove(QuestId);
	}
}

void UMMOQuestComponent::OnEscortArrived(FName QuestId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	EscortNpcs.Remove(QuestId); // the NPC destroys itself on arrival
	if (FMMOActiveQuest* Q = FindQuest(QuestId))
	{
		Q->Progress = 1;
		MaybeComplete(*Q, GetQuestDef(QuestId));
	}
}

void UMMOQuestComponent::OnEscortFailed(FName QuestId)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	EscortNpcs.Remove(QuestId);
	// Abandon the quest so it can be taken again from the start.
	ActiveQuests.RemoveAll([&](const FMMOActiveQuest& Q) { return Q.QuestId == QuestId; });
	UE_LOG(LogMMO, Log, TEXT("Escort quest '%s' abandoned (escort lost)."), *QuestId.ToString());
}

void UMMOQuestComponent::RestoreQuests(const TArray<FMMOActiveQuest>& InQuests)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	ActiveQuests = InQuests;
	// Re-evaluate collect progress and respawn escort NPCs for any in-flight escort quests.
	RefreshCollectObjectives();
	for (const FMMOActiveQuest& Q : ActiveQuests)
	{
		if (Q.State == EMMOQuestState::Active && GetQuestDef(Q.QuestId).Objective.Type == EMMOObjectiveType::Escort)
		{
			StartEscort(Q.QuestId);
		}
	}
	UE_LOG(LogMMO, Log, TEXT("Quests restored: %d active/held."), ActiveQuests.Num());
}

void UMMOQuestComponent::OnReachedVendor(AMMOVendor* Vendor)
{
	if (!Vendor || !GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	for (FMMOActiveQuest& Q : ActiveQuests)
	{
		if (Q.State != EMMOQuestState::Active)
		{
			continue;
		}
		const FMMOQuestDef Def = GetQuestDef(Q.QuestId);
		if (Def.Objective.Type == EMMOObjectiveType::TalkTo && Def.Objective.TalkToVendorId == Vendor->GetVendorId()
			&& !Vendor->GetVendorId().IsNone())
		{
			Q.Progress = 1;
			MaybeComplete(Q, Def);
		}
	}
}

bool UMMOQuestComponent::TurnInQuest(FName QuestId, int32 RewardChoice)
{
	AMMOPlayerCharacter* P = GetPlayer();
	if (!P || !P->HasAuthority())
	{
		return false;
	}
	FMMOActiveQuest* Q = FindQuest(QuestId);
	if (!Q || Q->State != EMMOQuestState::ReadyToTurnIn)
	{
		return false;
	}
	if (!P->GetCurrentVendor())
	{
		UE_LOG(LogMMO, Log, TEXT("Turn in '%s' refused: not at a giver."), *QuestId.ToString());
		return false;
	}
	const FMMOQuestDef Def = GetQuestDef(QuestId);
	if (!Def.IsValid() || (UMMOContractSubsystem::IsContract(QuestId) && !P->GetCurrentVendor()->bContractBoard)) { return false; }

	// Resolve the reward item: a chosen one from RewardItemChoices, else the fixed RewardItemId.
	FName RewardItem = Def.RewardItemId;
	if (Def.RewardItemChoices.Num() > 0)
	{
		if (!Def.RewardItemChoices.IsValidIndex(RewardChoice))
		{
			UE_LOG(LogMMO, Log, TEXT("Turn in '%s' refused: needs a valid reward choice (0..%d)."),
				*QuestId.ToString(), Def.RewardItemChoices.Num() - 1);
			return false; // the player must pick one
		}
		RewardItem = Def.RewardItemChoices[RewardChoice];
	}

	if (UMMOInventoryComponent* Inv = P->GetInventory())
	{
		// Collect quests consume the gathered items on hand-in.
		if (Def.Objective.Type == EMMOObjectiveType::Collect && !Def.Objective.CollectItemId.IsNone())
		{
			Inv->RemoveFromBag(Def.Objective.CollectItemId, FMath::Max(1, Def.Objective.Count));
		}
		if (!RewardItem.IsNone())
		{
			Inv->AddToBagById(RewardItem);
		}
	}
	if (Def.RewardGold > 0)
	{
		if (UWeaponComponent* Wallet = P->GetWeaponComponent()) { Wallet->AddGold(Def.RewardGold); }
	}
	if (Def.RewardXP > 0)
	{
		if (UMMOProgressionComponent* Prog = P->GetProgression()) { Prog->GrantXP(Def.RewardXP); }
	}

	Q->State = EMMOQuestState::Completed;
	if (Def.bRepeatable) { ActiveQuests.RemoveAll([QuestId](const FMMOActiveQuest& One) { return One.QuestId == QuestId; }); }
	OnQuestCompleted.Broadcast(QuestId); // achievements tally from here
	UE_LOG(LogMMO, Log, TEXT("Quest '%s' completed: +%d gold, +%d XP%s."),
		*QuestId.ToString(), Def.RewardGold, Def.RewardXP,
		RewardItem.IsNone() ? TEXT("") : *FString::Printf(TEXT(", item '%s'"), *RewardItem.ToString()));

	// Chain: auto-accept the next quest (bypasses the vendor-offer gate).
	if (!Def.NextQuestId.IsNone() && AcceptQuestInternal(Def.NextQuestId, /*bBypassVendor*/true))
	{
		UE_LOG(LogMMO, Log, TEXT("Chain: auto-accepted next quest '%s'."), *Def.NextQuestId.ToString());
	}
	return true;
}

void UMMOQuestComponent::MMO_DebugCreditKills(int32 Count) { AdvanceKillQuests(Count); }

void UMMOQuestComponent::Server_AcceptQuest_Implementation(FName QuestId) { AcceptQuest(QuestId); }
void UMMOQuestComponent::Server_TurnInQuest_Implementation(FName QuestId, int32 RewardChoice) { TurnInQuest(QuestId, RewardChoice); }

FMMOQuestGenContext UMMOQuestComponent::MakeGenContext(const FMMOQuestDef& Def) const
{
	FMMOQuestGenContext Ctx;
	Ctx.QuestId = Def.QuestId;
	Ctx.ObjectiveType = Def.Objective.Type;
	Ctx.KillCount = Def.Objective.Count;
	Ctx.EnemyLabel = Def.Objective.EnemyLabel.ToString();
	Ctx.Theme = Def.Theme.ToString();
	Ctx.RewardGold = Def.RewardGold;
	if (const AMMOZoneGameState* Zone = GetWorld() ? GetWorld()->GetGameState<AMMOZoneGameState>() : nullptr) { Ctx.ZoneName = Zone->ZoneDisplayName; }
	return Ctx;
}

void UMMOQuestComponent::EnsureText(FName QuestId)
{
	if (QuestId.IsNone() || CachedTitles.Contains(QuestId) || TextRequested.Contains(QuestId))
	{
		return;
	}
	const FMMOQuestDef Def = GetQuestDef(QuestId);
	if (!Def.IsValid())
	{
		return;
	}
	TextRequested.Add(QuestId);

	UMMOQuestTextService* Service = UMMOQuestTextService::Get(this);
	if (!Service)
	{
		return; // GetQuestTitle falls back to the def/template meanwhile
	}
	const FMMOQuestGenContext Ctx = MakeGenContext(Def);
	TWeakObjectPtr<UMMOQuestComponent> WeakThis(this);
	Service->GenerateText(Ctx, FOnMMOQuestTextReady::CreateLambda(
		[WeakThis, QuestId](bool /*bSuccess*/, const FText& Title, const FText& Desc)
		{
			if (UMMOQuestComponent* Self = WeakThis.Get())
			{
				Self->CachedTitles.Add(QuestId, Title);
				Self->CachedDescriptions.Add(QuestId, Desc);
			}
		}));
}

FText UMMOQuestComponent::GetQuestTitle(FName QuestId)
{
	const FMMOQuestDef Def = GetQuestDef(QuestId);
	if (!Def.Title.IsEmpty())
	{
		return Def.Title; // baked/authored text wins
	}
	if (const FText* Cached = CachedTitles.Find(QuestId))
	{
		return *Cached;
	}
	EnsureText(QuestId);
	// Immediate template placeholder while any async generation is in flight.
	FText T, D;
	UMMOQuestTextLibrary::MakeTemplateText(MakeGenContext(Def), T, D);
	return T;
}

FText UMMOQuestComponent::GetQuestDescription(FName QuestId)
{
	const FMMOQuestDef Def = GetQuestDef(QuestId);
	if (!Def.Description.IsEmpty())
	{
		return Def.Description;
	}
	if (const FText* Cached = CachedDescriptions.Find(QuestId))
	{
		return *Cached;
	}
	EnsureText(QuestId);
	FText T, D;
	UMMOQuestTextLibrary::MakeTemplateText(MakeGenContext(Def), T, D);
	return D;
}
