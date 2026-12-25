// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Party/MMOGroupFinder.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "Instances/MMOPortal.h"
#include "Net/UnrealNetwork.h"
#include "Party/MMOPartyComponent.h"
#include "Progression/MMOProgressionComponent.h"

#define LOCTEXT_NAMESPACE "MMOGroupFinder"

const FName UMMOGroupFinderComponent::Quests(TEXT("Quests"));
const FName UMMOGroupFinderComponent::Arena(TEXT("Arena"));
const FName UMMOGroupFinderComponent::Anything(TEXT("Anything"));

UMMOGroupFinderComponent::UMMOGroupFinderComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UMMOGroupFinderComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(UMMOGroupFinderComponent, Offer, COND_OwnerOnly);
}

AMMOPlayerCharacter* UMMOGroupFinderComponent::GetPlayer() const { return Cast<AMMOPlayerCharacter>(GetOwner()); }

TArray<TPair<FName, FText>> UMMOGroupFinderComponent::GetGoals(const UWorld* World)
{
	TArray<TPair<FName, FText>> Goals;
	for (TActorIterator<AMMOPortal> It(World); It; ++It)
	{
		if (It->Kind == EMMOPortalKind::Dungeon && !Goals.ContainsByPredicate([&It](const auto& G) { return G.Key == It->Target; })) { Goals.Emplace(It->Target, It->DisplayName); }
	}
	Goals.Sort([](const auto& A, const auto& B) { return A.Key.LexicalLess(B.Key); });
	Goals.Emplace(Quests, LOCTEXT("Quests", "Aufträge"));
	Goals.Emplace(Arena, LOCTEXT("Arena", "Arena"));
	Goals.Emplace(Anything, LOCTEXT("Anything", "Alles"));
	return Goals;
}

EMMOGroupRole UMMOGroupFinderComponent::GetRole(const UMMOClassData* Class)
{
	if (Class && Class->WeaponStyles.Contains(EMMOWeaponStyle::Shield)) { return EMMOGroupRole::Tank; }
	return Class && Class->WeaponStyles.Contains(EMMOWeaponStyle::Scepter) ? EMMOGroupRole::Healer : EMMOGroupRole::Damage;
}

bool UMMOGroupFinderComponent::IsOpen() const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const UMMOPartyComponent* Party = Player ? Player->GetParty() : nullptr;
	return !Offer.IsNone() && Party && Player->GetPlayerState() && !Player->GetInstance() && (!Party->IsInParty() || Party->IsLeader())
		&& Party->GetPartyMembers().Num() < UMMOPartyComponent::MaxMembers;
}

void UMMOGroupFinderComponent::Say(const FText& Why) const
{
	if (AMMOPlayerCharacter* Player = GetPlayer(); Player && !Why.IsEmpty()) { Player->Client_Notice(Why); }
}

TArray<FMMOGroupEntry> UMMOGroupFinderComponent::Collect() const
{
	TArray<FMMOGroupEntry> Board;
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		const UMMOGroupFinderComponent* Finder = It->GetGroupFinder();
		if (!Finder || !Finder->IsOpen()) { continue; }
		FMMOGroupEntry& Entry = Board.AddDefaulted_GetRef();
		Entry.Id = It->GetPlayerState()->GetPlayerId();
		Entry.Leader = It->GetPlayerState()->GetPlayerName();
		Entry.Goal = Finder->Offer;
		Entry.Level = It->GetProgression() ? It->GetProgression()->Level : 1;
		TArray<AMMOPlayerCharacter*> Members = It->GetParty()->GetPartyMembers();
		Members.Remove(*It);
		Members.Insert(*It, 0);
		for (const AMMOPlayerCharacter* Member : Members)
		{
			const int32 Class = Member->GetClasses() ? Member->GetClasses()->GetCurrentIndex() : INDEX_NONE;
			Entry.Classes.Add(Class == INDEX_NONE ? 255 : uint8(Class));
		}
		if (Board.Num() >= 50) { break; }
	}
	return Board;
}

bool UMMOGroupFinderComponent::PutUp(FName Goal, FText& OutWhy)
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const UMMOPartyComponent* Party = Player ? Player->GetParty() : nullptr;
	if (!Party || !GetGoals(GetWorld()).ContainsByPredicate([Goal](const auto& G) { return G.Key == Goal; })) { return false; }
	if (Party->IsInParty() && !Party->IsLeader()) { OutWhy = LOCTEXT("NotLeader", "Nur der Anführer sucht Mitspieler"); return false; }
	if (Party->GetPartyMembers().Num() >= UMMOPartyComponent::MaxMembers) { OutWhy = LOCTEXT("Full", "Die Gruppe ist voll"); return false; }
	Offer = Goal;
	return true;
}

bool UMMOGroupFinderComponent::Join(int32 Id, FText& OutWhy)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player || !Player->GetParty()) { return false; }
	if (Player->GetParty()->IsInParty()) { OutWhy = LOCTEXT("InParty", "Du bist schon in einer Gruppe"); return false; }
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		const UMMOGroupFinderComponent* Finder = It->GetGroupFinder();
		if (*It == Player || !Finder || !Finder->IsOpen() || It->GetPlayerState()->GetPlayerId() != Id) { continue; }
		if (!Player->GetParty()->Join(**It)) { break; }
		Offer = NAME_None;
		const FText Name = FText::FromString(Player->GetPlayerState() ? Player->GetPlayerState()->GetPlayerName() : Player->GetName());
		for (AMMOPlayerCharacter* Member : It->GetParty()->GetPartyMembers())
		{
			if (Member != Player) { Member->Client_Notice(FText::Format(LOCTEXT("Joined", "{0} ist der Gruppe beigetreten"), Name)); }
		}
		return true;
	}
	OutWhy = LOCTEXT("Gone", "Diese Gruppe sucht nicht mehr");
	return false;
}

bool UMMOGroupFinderComponent::Search(FName Goal, FText& OutWhy)
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const UMMOPartyComponent* Party = Player ? Player->GetParty() : nullptr;
	if (!Party) { return false; }
	if (!Party->IsInParty() && Player->GetClasses())
	{
		const UMMOClassComponent& Classes = *Player->GetClasses();
		const EMMOGroupRole Mine = GetRole(Classes.GetCurrentClass());
		const FMMOGroupEntry* Best = nullptr;
		int32 BestScore = 0;
		const TArray<FMMOGroupEntry> Board = Collect();
		for (const FMMOGroupEntry& Entry : Board)
		{
			if ((Entry.Goal != Goal && Goal != Anything && Entry.Goal != Anything) || Entry.Id == Player->GetPlayerState()->GetPlayerId()) { continue; }
			int32 Same = 0;
			for (const uint8 Class : Entry.Classes) { Same += GetRole(Classes.GetClassData(Class == 255 ? INDEX_NONE : Class)) == Mine; }
			// One tank and one healer are enough; of the others there is room for three. Then: the fuller the better.
			const bool bNeeded = Same < (Mine == EMMOGroupRole::Damage ? UMMOPartyComponent::MaxMembers - 2 : 1);
			const int32 Score = 1 + (bNeeded ? 100 : 0) + (Entry.Goal == Goal ? 20 : 0) + Entry.Classes.Num();
			if (Score > BestScore) { Best = &Entry; BestScore = Score; }
		}
		if (Best && Join(Best->Id, OutWhy)) { return true; }
	}
	OutWhy = FText();
	return PutUp(Goal, OutWhy);
}

static bool AtBoard(const AMMOPlayerCharacter* Player) { return Player && AMMOPortal::FindNear(*Player, EMMOPortalKind::GroupBoard, 300.f); }

void UMMOGroupFinderComponent::Server_Offer_Implementation(FName Goal)
{
	FText Why;
	if (AtBoard(GetPlayer()) && !PutUp(Goal, Why)) { Say(Why); }
}

void UMMOGroupFinderComponent::Server_Withdraw_Implementation() { Offer = NAME_None; }

void UMMOGroupFinderComponent::Server_Join_Implementation(int32 Id)
{
	FText Why;
	if (AtBoard(GetPlayer()) && !Join(Id, Why)) { Say(Why); }
}

void UMMOGroupFinderComponent::Server_Search_Implementation(FName Goal)
{
	FText Why;
	if (AtBoard(GetPlayer()) && !Search(Goal, Why)) { Say(Why); }
}

void UMMOGroupFinderComponent::Server_Read_Implementation()
{
	if (AtBoard(GetPlayer())) { Client_Board(Collect()); }
}

void UMMOGroupFinderComponent::Client_Board_Implementation(const TArray<FMMOGroupEntry>& Board) { Entries = Board; }

#undef LOCTEXT_NAMESPACE
