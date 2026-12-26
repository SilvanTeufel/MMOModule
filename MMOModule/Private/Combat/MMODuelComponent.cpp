// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Combat/MMODuelComponent.h"
#include "UI/MMOSay.h"
#include "Characters/MMOPlayerCharacter.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

UMMODuelComponent::UMMODuelComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
}

void UMMODuelComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMODuelComponent, Opponent);
	DOREPLIFETIME_CONDITION(UMMODuelComponent, PendingChallengerName, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(UMMODuelComponent, LastResult, COND_OwnerOnly);
}

AMMOPlayerCharacter* UMMODuelComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

float UMMODuelComponent::HealthFraction(const AMMOPlayerCharacter* P)
{
	if (!P || !P->Attributes)
	{
		return 1.f;
	}
	const float MaxH = P->Attributes->GetMaxHealth();
	return MaxH > 0.f ? P->Attributes->GetHealth() / MaxH : 1.f;
}

bool UMMODuelComponent::ChallengeNearest()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || IsDueling() || !GetWorld())
	{
		return false;
	}
	const FVector Origin = Me->GetActorLocation();
	float BestSq = ChallengeRange * ChallengeRange;
	AMMOPlayerCharacter* Best = nullptr;
	for (TActorIterator<AMMOPlayerCharacter> It(GetWorld()); It; ++It)
	{
		AMMOPlayerCharacter* Other = *It;
		if (Other == Me || !Other->GetDuel() || Other->GetDuel()->IsDueling() || !Cast<APlayerController>(Other->GetController()))
		{
			continue;
		}
		const float DSq = FVector::DistSquared(Origin, Other->GetActorLocation());
		if (DSq <= BestSq)
		{
			BestSq = DSq;
			Best = Other;
		}
	}
	if (!Best)
	{
		UE_LOG(LogMMO, Log, TEXT("Duel: no opponent in range."));
		return false;
	}
	UMMODuelComponent* TheirDuel = Best->GetDuel();
	TheirDuel->PendingChallenger = Me;
	const FString MyName = (Me->GetPlayerState() && !Me->GetPlayerState()->GetPlayerName().IsEmpty())
		? Me->GetPlayerState()->GetPlayerName() : Me->GetName();
	TheirDuel->PendingChallengerName = MyName;
	UE_LOG(LogMMO, Log, TEXT("Duel: %s challenged %s."), *MyName, *Best->GetName());
	return true;
}

bool UMMODuelComponent::AcceptChallenge()
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority() || PendingChallengerName.IsEmpty() || IsDueling())
	{
		return false;
	}
	AMMOPlayerCharacter* Challenger = PendingChallenger.Get();
	if (!Challenger || !Challenger->GetDuel() || Challenger->GetDuel()->IsDueling())
	{
		DeclineChallenge();
		return false;
	}
	StartDuelWith(Challenger);
	PendingChallengerName.Reset();
	PendingChallenger = nullptr;
	return true;
}

void UMMODuelComponent::DeclineChallenge()
{
	if (GetPlayer() && GetPlayer()->HasAuthority())
	{
		PendingChallengerName.Reset();
		PendingChallenger = nullptr;
	}
}

void UMMODuelComponent::StartDuelWith(AMMOPlayerCharacter* Other)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Other || !Other->GetDuel())
	{
		return;
	}
	auto HealFull = [](AMMOPlayerCharacter* P)
	{
		if (P && P->Attributes)
		{
			P->Attributes->SetAttributeHealth(P->Attributes->GetMaxHealth());
			P->Attributes->SetAttributeMana(P->Attributes->GetMaxMana());
		}
	};
	HealFull(Me);
	HealFull(Other);
	Opponent = Other;
	Other->GetDuel()->Opponent = Me;
	LastResult.Reset();
	Other->GetDuel()->LastResult.Reset();
	UE_LOG(LogMMO, Log, TEXT("Duel started: %s vs %s."), *Me->GetName(), *Other->GetName());
}

void UMMODuelComponent::EndDuel(AMMOPlayerCharacter* Winner)
{
	AMMOPlayerCharacter* Me = GetPlayer();
	AMMOPlayerCharacter* Opp = Opponent;
	if (!Me || !Opp)
	{
		return;
	}
	auto HealFull = [](AMMOPlayerCharacter* P)
	{
		if (P && P->Attributes)
		{
			P->Attributes->SetAttributeHealth(P->Attributes->GetMaxHealth());
			P->Attributes->SetAttributeMana(P->Attributes->GetMaxMana());
		}
	};
	auto Banner = [Winner](AMMOPlayerCharacter* P, AMMOPlayerCharacter* Foe)
	{
		if (!P || !P->GetDuel()) { return; }
		if (!Winner)            { P->GetDuel()->LastResult = MMOText::Say(NSLOCTEXT("MMOHUD", "DuelCancelled", "Duel cancelled.")); }
		else if (Winner == P)   { P->GetDuel()->LastResult = MMOText::Say(NSLOCTEXT("MMOHUD", "YouDefeatedN", "You defeated {0}!"), *Foe->GetName()); }
		else                    { P->GetDuel()->LastResult = MMOText::Say(NSLOCTEXT("MMOHUD", "NDefeatedYou", "{0} defeated you."), *Foe->GetName()); }
		P->GetDuel()->ResultClearTimer = 6.f;
	};

	// Clear both sides first so nothing re-triggers, then heal + banner + fire the win event.
	Opponent = nullptr;
	if (Opp->GetDuel()) { Opp->GetDuel()->Opponent = nullptr; }
	HealFull(Me);
	HealFull(Opp);
	Banner(Me, Opp);
	Banner(Opp, Me);

	if (Winner && Winner->GetDuel())
	{
		Winner->GetDuel()->OnDuelWon.Broadcast(Winner);
	}
	UE_LOG(LogMMO, Log, TEXT("Duel ended: winner %s."), Winner ? *Winner->GetName() : TEXT("(draw)"));
}

void UMMODuelComponent::ForfeitDuel()
{
	if (GetPlayer() && GetPlayer()->HasAuthority() && IsDueling())
	{
		EndDuel(Opponent); // forfeiting hands the win to the opponent
	}
}

void UMMODuelComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	AMMOPlayerCharacter* Me = GetPlayer();
	if (!Me || !Me->HasAuthority())
	{
		return;
	}

	if (ResultClearTimer > 0.f)
	{
		ResultClearTimer -= DeltaTime;
		if (ResultClearTimer <= 0.f) { LastResult.Reset(); }
	}

	if (!IsDueling())
	{
		return;
	}
	AMMOPlayerCharacter* Opp = Opponent;
	// Only the lower-address side drives resolution so EndDuel runs once, not on both components.
	if (Me > Opp)
	{
		return;
	}
	if (!Opp || !Opp->GetDuel() || Opp->GetDuel()->GetOpponent() != Me)
	{
		EndDuel(nullptr); // opponent gone
		return;
	}
	// Leash: too far apart -> cancel.
	if (FVector::Dist(Me->GetActorLocation(), Opp->GetActorLocation()) > LeashRange)
	{
		EndDuel(nullptr);
		return;
	}
	// Defeat: whoever is at/under the threshold loses; the other wins.
	const float MyFrac = HealthFraction(Me);
	const float OppFrac = HealthFraction(Opp);
	if (OppFrac <= DuelEndThreshold && MyFrac > DuelEndThreshold)
	{
		EndDuel(Me);
	}
	else if (MyFrac <= DuelEndThreshold && OppFrac > DuelEndThreshold)
	{
		EndDuel(Opp);
	}
	else if (MyFrac <= DuelEndThreshold && OppFrac <= DuelEndThreshold)
	{
		EndDuel(nullptr); // both low -> draw
	}
}

void UMMODuelComponent::Server_ChallengeNearest_Implementation() { ChallengeNearest(); }
void UMMODuelComponent::Server_AcceptChallenge_Implementation() { AcceptChallenge(); }
void UMMODuelComponent::Server_DeclineChallenge_Implementation() { DeclineChallenge(); }
void UMMODuelComponent::Server_ForfeitDuel_Implementation() { ForfeitDuel(); }
