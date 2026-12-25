// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Instances/MMOArenaInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/WeaponComponent.h"
#include "GAS/AttributeSetBase.h"
#include "GameFramework/GameStateBase.h"
#include "Instances/MMOInstanceSubsystem.h"
#include "MMOLog.h"
#include "Net/UnrealNetwork.h"
#include "Status/MMOStatusComponent.h"

namespace
{
	const FName PracticeTag(TEXT("MMOArenaPractice"));

	double ServerTime(const UObject* Context)
	{
		const AGameStateBase* State = Context->GetWorld() ? Context->GetWorld()->GetGameState() : nullptr;
		return State ? State->GetServerWorldTimeSeconds() : 0.0;
	}

	void Refresh(AMMOPlayerCharacter& Player)
	{
		if (Player.GetStatus()) { Player.GetStatus()->Clear(false); }
		if (Player.Attributes)
		{
			Player.Attributes->SetAttributeHealth(Player.Attributes->GetMaxHealth());
			Player.Attributes->SetAttributeMana(Player.Attributes->GetMaxMana());
		}
	}
}

void AMMOArenaInstance::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AMMOArenaInstance, Phase);
	DOREPLIFETIME(AMMOArenaInstance, PhaseEnd);
	DOREPLIFETIME(AMMOArenaInstance, Winner);
	DOREPLIFETIME(AMMOArenaInstance, bPractice);
}

bool AMMOArenaInstance::AreFoes(const AMMOPlayerCharacter& A, const AMMOPlayerCharacter& B) const
{
	return Phase == EMMOArenaPhase::Fight && A.GetInstanceTeam() != B.GetInstanceTeam();
}

float AMMOArenaInstance::OnMemberDied(AMMOPlayerCharacter& Player)
{
	return Phase == EMMOArenaPhase::Fight ? -1.f : 1.f;
}

float AMMOArenaInstance::GetSecondsLeft() const
{
	return float(FMath::Max(0.0, PhaseEnd - ServerTime(this)));
}

void AMMOArenaInstance::SetPhase(EMMOArenaPhase NewPhase, float Seconds)
{
	Phase = NewPhase;
	PhaseEnd = ServerTime(this) + Seconds;
	ForceNetUpdate();
}

void AMMOArenaInstance::OnTaken()
{
	Winner = -1;
	bEngaged = false;
	SetPhase(EMMOArenaPhase::Countdown, CountdownSeconds);
}

void AMMOArenaInstance::OnReleased()
{
	// Everybody ran away before the end.
	if (Phase == EMMOArenaPhase::Fight || Phase == EMMOArenaPhase::Countdown) { Finish(-1); }
	Phase = EMMOArenaPhase::Waiting;
	bPractice = false;
	TeamSize = 0;
	Teams[0].Reset();
	Teams[1].Reset();
}

float AMMOArenaInstance::Judge(int32 Team, int32& OutStanding) const
{
	float Sum = 0.f;
	OutStanding = 0;
	for (const AMMOPlayerCharacter* Member : Members)
	{
		if (IsValid(Member) && Member->GetInstanceTeam() == Team && !Member->IsMMODead() && Member->Attributes)
		{
			++OutStanding;
			Sum += Member->Attributes->GetHealth() / FMath::Max(1.f, Member->Attributes->GetMaxHealth());
		}
	}
	return Sum;
}

void AMMOArenaInstance::Finish(int32 InWinner)
{
	Winner = InWinner;
	SetPhase(EMMOArenaPhase::Over, OverSeconds);
	UE_LOG(LogMMO, Log, TEXT("Arena %s: winner is team %d%s."), *GetName(), Winner, bPractice ? TEXT(" (practice)") : TEXT(""));
	if (bPractice) { return; }
	if (TeamSize > 0) { UMMOInstanceSubsystem::Rate(Teams[0], Teams[1], TeamSize, Winner); }
	if (Winner >= 0)
	{
		for (const TWeakObjectPtr<AMMOPlayerCharacter>& Player : Teams[Winner])
		{
			if (Player.IsValid() && Player->GetWeaponComponent()) { Player->GetWeaponComponent()->AddGold(WinnerGold); }
		}
	}
}

void AMMOArenaInstance::Step(float Seconds)
{
	const bool bTimeUp = GetSecondsLeft() <= 0.f;
	switch (Phase)
	{
	case EMMOArenaPhase::Countdown:
		for (AMMOPlayerCharacter* Member : Members)
		{
			// Nobody crosses the line early.
			if (IsValid(Member) && FVector::Dist2D(Member->GetActorLocation(), GetEntry(*Member).GetLocation()) > 700.0) { Member->TeleportServer(GetEntry(*Member).GetLocation()); }
		}
		if (bTimeUp)
		{
			for (AMMOPlayerCharacter* Member : Members) { if (IsValid(Member)) { Refresh(*Member); } }
			if (bPractice && Entries.Num() > 1) { SpawnMobs(PracticeClass, Entries[1].GetLocation(), 1, 0.f, 6000.f, PracticeTag); }
			SetPhase(EMMOArenaPhase::Fight, FightSeconds);
		}
		break;
	case EMMOArenaPhase::Fight:
	{
		int32 Standing[2];
		const float Health[2] = { Judge(0, Standing[0]), Judge(1, Standing[1]) };
		if (bPractice)
		{
			Standing[1] = CountMobs(PracticeTag);
			bEngaged |= Standing[1] > 0;
			if (!bEngaged && !bTimeUp) { break; } // still coming to life
		}
		if (Standing[0] == 0 || Standing[1] == 0) { Finish(Standing[0] == Standing[1] ? -1 : Standing[0] > 0 ? 0 : 1); }
		else if (bTimeUp) { Finish(FMath::IsNearlyEqual(Health[0], Health[1], 0.05f) || bPractice ? -1 : Health[0] > Health[1] ? 0 : 1); }
		break;
	}
	case EMMOArenaPhase::Over:
		if (bTimeUp)
		{
			const TArray<TObjectPtr<AMMOPlayerCharacter>> Now = Members;
			for (AMMOPlayerCharacter* Member : Now) { if (IsValid(Member)) { Leave(*Member); Refresh(*Member); } }
		}
		break;
	default:
		break;
	}
}
