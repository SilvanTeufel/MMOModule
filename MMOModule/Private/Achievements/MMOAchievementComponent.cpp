// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Achievements/MMOAchievementComponent.h"
#include "UI/MMOSay.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Progression/MMOProgressionComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Combat/MMODuelComponent.h"
#include "Components/WeaponComponent.h"
#include "Net/UnrealNetwork.h"
#include "MMOLog.h"

UMMOAchievementComponent::UMMOAchievementComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
}

void UMMOAchievementComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOAchievementComponent, Unlocked);
	DOREPLIFETIME(UMMOAchievementComponent, ActiveTitleIndex); // to everyone: nameplates/party frames
	DOREPLIFETIME(UMMOAchievementComponent, TotalKills);
	DOREPLIFETIME(UMMOAchievementComponent, QuestsCompleted);
	DOREPLIFETIME(UMMOAchievementComponent, DuelsWon);
	DOREPLIFETIME_CONDITION(UMMOAchievementComponent, Toast, COND_OwnerOnly);
}

AMMOPlayerCharacter* UMMOAchievementComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

void UMMOAchievementComponent::EnsureSized()
{
	if (Unlocked.Num() < MMOAchievements::Num)
	{
		Unlocked.SetNumZeroed(MMOAchievements::Num);
	}
}

void UMMOAchievementComponent::BeginPlay()
{
	Super::BeginPlay();
	EnsureSized();
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	if (AMMOPlayerCharacter* P = GetPlayer())
	{
		if (UMMOProgressionComponent* Prog = P->GetProgression())
		{
			Prog->OnKillsCredited.AddUObject(this, &UMMOAchievementComponent::OnKills);
		}
		if (UMMOQuestComponent* Q = P->GetQuests())
		{
			Q->OnQuestCompleted.AddUObject(this, &UMMOAchievementComponent::OnQuestCompleted);
		}
		if (UMMODuelComponent* D = P->GetDuel())
		{
			D->OnDuelWon.AddUObject(this, &UMMOAchievementComponent::OnDuelWon);
		}
	}
}

bool UMMOAchievementComponent::IsUnlocked(EMMOAchievement A) const
{
	const int32 Idx = (int32)A;
	return Unlocked.IsValidIndex(Idx) && Unlocked[Idx] != 0;
}

void UMMOAchievementComponent::OnKills(int32 Count) { TotalKills += FMath::Max(0, Count); Recheck(); }
void UMMOAchievementComponent::OnQuestCompleted(FName /*QuestId*/) { ++QuestsCompleted; Recheck(); }
void UMMOAchievementComponent::OnDuelWon(AMMOPlayerCharacter* /*Winner*/) { ++DuelsWon; Recheck(); }

void UMMOAchievementComponent::Recheck()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	AMMOPlayerCharacter* P = GetPlayer();
	const int32 Level = (P && P->GetProgression()) ? P->GetProgression()->Level : 1;
	const int32 Gold = (P && P->GetWeaponComponent()) ? P->GetWeaponComponent()->GetGold() : 0;

	if (TotalKills >= 1)        { Unlock(EMMOAchievement::FirstKill); }
	if (TotalKills >= 50)       { Unlock(EMMOAchievement::Slayer); }
	if (Gold >= 1000)           { Unlock(EMMOAchievement::Rich); }
	if (Level >= 10)            { Unlock(EMMOAchievement::Veteran); }
	if (QuestsCompleted >= 3)   { Unlock(EMMOAchievement::Adventurer); }
	if (DuelsWon >= 1)          { Unlock(EMMOAchievement::Duelist); }
}

void UMMOAchievementComponent::Unlock(EMMOAchievement A)
{
	EnsureSized();
	const int32 Idx = (int32)A;
	if (!Unlocked.IsValidIndex(Idx) || Unlocked[Idx] != 0)
	{
		return; // already have it
	}
	Unlocked[Idx] = 1;
	FText Name, Desc, Title;
	MMOGetAchievementInfo(A, Name, Desc, Title);
	Toast = FText::FromString(MMOText::Say(NSLOCTEXT("MMOHUD", "AchievementN", "Achievement: {0}"), *Name.ToString()));
	ToastTimer = 5.f;
	// Auto-wear the first earned title so the player sees the feature immediately.
	if (ActiveTitleIndex == 255)
	{
		ActiveTitleIndex = (uint8)Idx;
	}
	UE_LOG(LogMMO, Log, TEXT("Achievement unlocked: %s (title '%s')."), *Name.ToString(), *Title.ToString());
}

FText UMMOAchievementComponent::GetActiveTitle() const
{
	if (ActiveTitleIndex >= MMOAchievements::Num)
	{
		return FText::GetEmpty();
	}
	FText Name, Desc, Title;
	MMOGetAchievementInfo((EMMOAchievement)ActiveTitleIndex, Name, Desc, Title);
	return Title;
}

void UMMOAchievementComponent::SetActiveTitle(EMMOAchievement A)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	if (A == EMMOAchievement::Count) { ActiveTitleIndex = 255; return; } // clear
	if (IsUnlocked(A))
	{
		ActiveTitleIndex = (uint8)(int32)A;
	}
}

void UMMOAchievementComponent::Server_SetActiveTitle_Implementation(EMMOAchievement A) { SetActiveTitle(A); }

void UMMOAchievementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	if (ToastTimer > 0.f)
	{
		ToastTimer -= DeltaTime;
		if (ToastTimer <= 0.f) { Toast = FText::GetEmpty(); }
	}
	// Slow poll for level/gold-based achievements (no event for those).
	PollTimer += DeltaTime;
	if (PollTimer >= 1.f)
	{
		PollTimer = 0.f;
		Recheck();
	}
}

void UMMOAchievementComponent::GetSnapshot(TArray<uint8>& OutUnlocked, int32& OutKills, int32& OutQuests, int32& OutDuels, uint8& OutTitle) const
{
	OutUnlocked = Unlocked;
	OutKills = TotalKills;
	OutQuests = QuestsCompleted;
	OutDuels = DuelsWon;
	OutTitle = ActiveTitleIndex;
}

void UMMOAchievementComponent::RestoreState(const TArray<uint8>& InUnlocked, int32 InKills, int32 InQuests, int32 InDuels, uint8 InTitle)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	Unlocked = InUnlocked;
	EnsureSized();
	TotalKills = InKills;
	QuestsCompleted = InQuests;
	DuelsWon = InDuels;
	ActiveTitleIndex = InTitle;
}
