// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Instances/MMOInstanceSubsystem.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Combat/MMODuelComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Instances/MMOArenaComponent.h"
#include "Instances/MMOArenaInstance.h"
#include "Instances/MMODungeonInstance.h"
#include "MMOLog.h"
#include "Party/MMOPartyComponent.h"

UMMOInstanceSubsystem* UMMOInstanceSubsystem::Get(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UMMOInstanceSubsystem>() : nullptr;
}

bool UMMOInstanceSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld() && Super::ShouldCreateSubsystem(Outer);
}

TStatId UMMOInstanceSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UMMOInstanceSubsystem, STATGROUP_Tickables);
}

AMMOInstance* UMMOInstanceSubsystem::FindFree(FName Kind) const
{
	for (const TWeakObjectPtr<AMMOInstance>& Instance : Instances)
	{
		if (Instance.IsValid() && Instance->IsFree() && Instance->Kind == Kind) { return Instance.Get(); }
	}
	return nullptr;
}

AMMOArenaInstance* UMMOInstanceSubsystem::FindFreeArena() const
{
	for (const TWeakObjectPtr<AMMOInstance>& Instance : Instances)
	{
		AMMOArenaInstance* Arena = Cast<AMMOArenaInstance>(Instance.Get());
		if (Arena && Arena->IsFree()) { return Arena; }
	}
	return nullptr;
}

bool UMMOInstanceSubsystem::EnterDungeon(AMMOPlayerCharacter& Player, FName Kind, FText& OutWhy)
{
	if (Player.IsMMODead() || Player.GetInstance()) { return false; }
	if (Player.GetDuel() && Player.GetDuel()->IsDueling()) { OutWhy = NSLOCTEXT("MMO", "NotInDuel", "Nicht während eines Duells"); return false; }
	AMMODungeonInstance* Mine = nullptr;
	for (const TWeakObjectPtr<AMMOInstance>& Instance : Instances)
	{
		AMMODungeonInstance* Dungeon = Cast<AMMODungeonInstance>(Instance.Get());
		if (Dungeon && Dungeon->Kind == Kind && Dungeon->IsFor(Player)) { Mine = Dungeon; }
	}
	if (!Mine) { Mine = Cast<AMMODungeonInstance>(FindFree(Kind)); }
	if (!Mine) { OutWhy = NSLOCTEXT("MMO", "DungeonFull", "Alle Kopien dieses Dungeons sind belegt"); return false; }
	if (Mine->GetMembers().Num() >= Mine->MaxPlayers) { OutWhy = NSLOCTEXT("MMO", "DungeonCrowded", "Dieser Dungeon ist für höchstens fünf Spieler"); return false; }
	LeaveQueue(Player);
	Mine->Enter(Player, 0);
	return true;
}

bool UMMOInstanceSubsystem::CanQueue(const AMMOPlayerCharacter& Player, FText& OutWhy) const
{
	if (Player.IsMMODead() || Player.GetInstance() || !Player.GetArena()) { return false; }
	if (Player.GetDuel() && Player.GetDuel()->IsDueling()) { OutWhy = NSLOCTEXT("MMO", "NotInDuel", "Nicht während eines Duells"); return false; }
	return true;
}

bool UMMOInstanceSubsystem::JoinQueue(AMMOPlayerCharacter& Player, int32 TeamSize, FText& OutWhy)
{
	if (TeamSize < 1 || TeamSize > UMMOArenaComponent::MaxTeamSize || !CanQueue(Player, OutWhy)) { return false; }
	FEntry Entry;
	Entry.TeamSize = TeamSize;
	const UMMOPartyComponent* Party = Player.GetParty();
	if (Party && Party->IsInParty() && TeamSize > 1)
	{
		if (!Party->IsLeader()) { OutWhy = NSLOCTEXT("MMO", "LeaderQueues", "Der Gruppenanführer meldet die Gruppe an"); return false; }
		for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
		{
			if (!Member || !CanQueue(*Member, OutWhy)) { OutWhy = NSLOCTEXT("MMO", "PartyNotReady", "Ein Gruppenmitglied ist nicht bereit"); return false; }
			Entry.Players.Add(Member);
		}
		if (Entry.Players.Num() > TeamSize) { OutWhy = NSLOCTEXT("MMO", "PartyTooLarge", "Die Gruppe ist zu groß für diesen Kampf"); return false; }
	}
	else { Entry.Players.Add(&Player); }

	const AGameStateBase* State = GetWorld()->GetGameState();
	Entry.Num = Entry.Players.Num();
	Entry.Rating = 0.f;
	for (const TWeakObjectPtr<AMMOPlayerCharacter>& Member : Entry.Players)
	{
		LeaveQueue(*Member);
		UMMOArenaComponent& Arena = *Member->GetArena();
		Entry.Rating += float(Arena.GetRecord(TeamSize).Rating) / Entry.Num;
		Arena.QueuedSize = uint8(TeamSize);
		Arena.QueuedSince = State ? State->GetServerWorldTimeSeconds() : 0.0;
		Member->ForceNetUpdate();
	}
	UE_LOG(LogMMO, Log, TEXT("Arena: %s joins %dv%d with %d player(s), rating %.0f."), *Player.GetName(), TeamSize, TeamSize, Entry.Num, Entry.Rating);
	Queue.Add(MoveTemp(Entry));
	return true;
}

void UMMOInstanceSubsystem::LeaveQueue(AMMOPlayerCharacter& Player)
{
	for (int32 i = Queue.Num() - 1; i >= 0; --i)
	{
		if (!Queue[i].Players.Contains(&Player)) { continue; }
		// A group without one of its members is another group: all have to sign up again.
		for (const TWeakObjectPtr<AMMOPlayerCharacter>& Member : Queue[i].Players)
		{
			if (Member.IsValid() && Member->GetArena()) { Member->GetArena()->QueuedSize = 0; Member->ForceNetUpdate(); }
		}
		Queue.RemoveAt(i);
	}
}

bool UMMOInstanceSubsystem::StartPractice(AMMOPlayerCharacter& Player, FText& OutWhy)
{
	if (!CanQueue(Player, OutWhy)) { return false; }
	AMMOArenaInstance* Arena = FindFreeArena();
	if (!Arena) { OutWhy = NSLOCTEXT("MMO", "ArenaFull", "Alle Arenen sind belegt"); return false; }
	LeaveQueue(Player);
	Arena->bPractice = true;
	Arena->Teams[0] = { &Player };
	Arena->Enter(Player, 0);
	return true;
}

bool UMMOInstanceSubsystem::FindMatch(const TArray<FEntry>& Queue, int32 TeamSize, TArray<int32>& OutA, TArray<int32>& OutB)
{
	OutA.Reset();
	OutB.Reset();
	TArray<int32> Order;
	for (int32 i = 0; i < Queue.Num(); ++i) { if (Queue[i].TeamSize == TeamSize && Queue[i].Num <= TeamSize) { Order.Add(i); } }
	Order.Sort([&](int32 A, int32 B) { return Queue[A].Waited > Queue[B].Waited; });
	auto Window = [](const FEntry& E) { return 100.f + 10.f * E.Waited; };

	for (const int32 Seed : Order)
	{
		// The nearest ones in rating that both sides accept. Eight are enough and keep the search small.
		TArray<int32> Others;
		for (const int32 i : Order)
		{
			if (i != Seed && FMath::Abs(Queue[i].Rating - Queue[Seed].Rating) <= FMath::Max(Window(Queue[i]), Window(Queue[Seed]))) { Others.Add(i); }
		}
		Others.Sort([&](int32 A, int32 B) { return FMath::Abs(Queue[A].Rating - Queue[Seed].Rating) < FMath::Abs(Queue[B].Rating - Queue[Seed].Rating); });
		if (Others.Num() > 8) { Others.SetNum(8); }

		// Every way to put the others into team A, team B or neither; the most even one wins.
		int32 Ways = 1;
		for (int32 i = 0; i < Others.Num(); ++i) { Ways *= 3; }
		float Best = TNumericLimits<float>::Max();
		for (int32 Way = 0; Way < Ways; ++Way)
		{
			int32 Num[2] = { Queue[Seed].Num, 0 };
			float Sum[2] = { Queue[Seed].Rating * Queue[Seed].Num, 0.f };
			for (int32 i = 0, Rest = Way; i < Others.Num(); ++i, Rest /= 3)
			{
				if (Rest % 3 < 2) { Num[Rest % 3] += Queue[Others[i]].Num; Sum[Rest % 3] += Queue[Others[i]].Rating * Queue[Others[i]].Num; }
			}
			if (Num[0] != TeamSize || Num[1] != TeamSize) { continue; }
			const float Uneven = FMath::Abs(Sum[0] - Sum[1]) / TeamSize;
			if (Uneven >= Best) { continue; }
			Best = Uneven;
			OutA = { Seed };
			OutB.Reset();
			for (int32 i = 0, Rest = Way; i < Others.Num(); ++i, Rest /= 3) { if (Rest % 3 < 2) { (Rest % 3 == 0 ? OutA : OutB).Add(Others[i]); } }
		}
		if (OutB.Num() > 0) { return true; }
	}
	return false;
}

void UMMOInstanceSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	SinceMatch += DeltaTime;
	if (SinceMatch < 1.f || Queue.IsEmpty()) { return; }
	for (int32 i = Queue.Num() - 1; i >= 0; --i)
	{
		Queue[i].Waited += SinceMatch;
		bool bGone = false;
		AMMOPlayerCharacter* Somebody = nullptr;
		for (const TWeakObjectPtr<AMMOPlayerCharacter>& Member : Queue[i].Players)
		{
			bGone |= !Member.IsValid() || Member->GetInstance();
			if (Member.IsValid()) { Somebody = Member.Get(); }
		}
		if (bGone && Somebody) { LeaveQueue(*Somebody); }
		else if (bGone) { Queue.RemoveAt(i); }
	}
	SinceMatch = 0.f;

	for (int32 Size = 1; Size <= UMMOArenaComponent::MaxTeamSize; ++Size)
	{
		TArray<int32> Sides[2];
		AMMOArenaInstance* Arena = FindFreeArena();
		if (!Arena || !FindMatch(Queue, Size, Sides[0], Sides[1])) { continue; }
		TArray<TWeakObjectPtr<AMMOPlayerCharacter>> Teams[2];
		for (int32 Team = 0; Team < 2; ++Team) { for (const int32 i : Sides[Team]) { Teams[Team].Append(Queue[i].Players); } }
		Arena->bPractice = false;
		Arena->TeamSize = Size;
		for (int32 Team = 0; Team < 2; ++Team)
		{
			Arena->Teams[Team] = Teams[Team];
			for (const TWeakObjectPtr<AMMOPlayerCharacter>& Player : Teams[Team])
			{
				LeaveQueue(*Player);
				Arena->Enter(*Player, Team);
			}
		}
	}
}

void UMMOInstanceSubsystem::Rate(const TArray<TWeakObjectPtr<AMMOPlayerCharacter>>& A, const TArray<TWeakObjectPtr<AMMOPlayerCharacter>>& B, int32 TeamSize, int32 Winner)
{
	const TArray<TWeakObjectPtr<AMMOPlayerCharacter>>* Teams[2] = { &A, &B };
	float Mean[2] = { 0.f, 0.f };
	int32 Num[2] = { 0, 0 };
	for (int32 Team = 0; Team < 2; ++Team)
	{
		for (const TWeakObjectPtr<AMMOPlayerCharacter>& Player : *Teams[Team])
		{
			if (Player.IsValid() && Player->GetArena()) { Mean[Team] += Player->GetArena()->GetRecord(TeamSize).Rating; ++Num[Team]; }
		}
		Mean[Team] = Num[Team] ? Mean[Team] / Num[Team] : 1500.f;
	}
	const float Expected = 1.f / (1.f + FMath::Pow(10.f, (Mean[1] - Mean[0]) / 400.f)); // of team A
	const float Score = Winner < 0 ? 0.5f : Winner == 0 ? 1.f : 0.f;
	const int32 Change = FMath::RoundToInt(32.f * (Score - Expected));
	for (int32 Team = 0; Team < 2; ++Team)
	{
		for (const TWeakObjectPtr<AMMOPlayerCharacter>& Player : *Teams[Team])
		{
			if (!Player.IsValid() || !Player->GetArena()) { continue; }
			UMMOArenaComponent& Arena = *Player->GetArena();
			FMMOArenaRecord& Record = Arena.Records[TeamSize - 1];
			Arena.LastChange = Team == 0 ? Change : -Change;
			Record.Rating = FMath::Max(0, Record.Rating + Arena.LastChange);
			if (Winner >= 0) { ++(Winner == Team ? Record.Wins : Record.Losses); }
			Player->ForceNetUpdate();
		}
	}
}
