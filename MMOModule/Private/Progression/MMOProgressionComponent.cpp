// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Progression/MMOProgressionComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Party/MMOPartyComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Components/WeaponComponent.h"
#include "GAS/AttributeSetBase.h"
#include "Net/UnrealNetwork.h"
#include "EngineUtils.h"
#include "MMOLog.h"

UMMOProgressionComponent::UMMOProgressionComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	SetIsReplicatedByDefault(true);
	XPToNext = XPForLevel(1);
}

void UMMOProgressionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOProgressionComponent, Level);
	DOREPLIFETIME(UMMOProgressionComponent, CurrentXP);
	DOREPLIFETIME(UMMOProgressionComponent, XPToNext);
}

void UMMOProgressionComponent::BeginPlay()
{
	Super::BeginPlay();
	XPToNext = XPForLevel(Level);
}

int32 UMMOProgressionComponent::XPForLevel(int32 InLevel) const
{
	// Gentle ramp: L1->2 = 100, then +50 per level.
	return 100 + FMath::Max(0, InLevel - 1) * 50;
}

void UMMOProgressionComponent::OnRep_Progress()
{
	// Hook for a future level-up flash / sound. The HUD polls the values each frame, so nothing needed yet.
}

void UMMOProgressionComponent::GrantXP(int32 Amount)
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Amount <= 0)
	{
		return;
	}

	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	CurrentXP += Amount;

	int32 Guard = 0;
	while (CurrentXP >= XPToNext && Guard++ < 100)
	{
		CurrentXP -= XPToNext;
		++Level;
		XPToNext = XPForLevel(Level);

		// Level-up bonuses. Raise the character's Default* fields so the startup init AND the death
		// respawn (both re-apply Default*) keep the gains — then apply them live and heal to full.
		if (Player && Player->Attributes)
		{
			Player->DefaultMaxHealth += HealthPerLevel;
			Player->DefaultMaxMana += ManaPerLevel;

			Player->Attributes->SetAttributeBaseHealth(Player->DefaultMaxHealth);
			Player->Attributes->SetAttributeMaxHealth(Player->DefaultMaxHealth);
			Player->Attributes->SetAttributeHealth(Player->DefaultMaxHealth);
			Player->Attributes->SetAttributeMaxMana(Player->DefaultMaxMana);
			Player->Attributes->SetAttributeMana(Player->DefaultMaxMana);
		}
		// Talent point for the new level (the talent fold runs on top of this level-up fold).
		if (Player && TalentPointsPerLevel > 0)
		{
			if (UMMOTalentComponent* Tal = Player->GetTalents())
			{
				Tal->GrantPoints(TalentPointsPerLevel);
			}
		}
		UE_LOG(LogMMO, Log, TEXT("%s reached level %d (maxHP %.0f, maxMana %.0f)."),
			Player ? *Player->GetName() : TEXT("Player"), Level,
			Player && Player->Attributes ? Player->Attributes->GetMaxHealth() : 0.f,
			Player && Player->Attributes ? Player->Attributes->GetMaxMana() : 0.f);
	}

	FoldedLevel = Level; // keep the fold bookkeeping in sync for RestoreState's delta math
	OnRep_Progress();
}

void UMMOProgressionComponent::RestoreState(int32 InLevel, int32 InXP)
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());

	Level = FMath::Max(1, InLevel);
	CurrentXP = FMath::Max(0, InXP);
	XPToNext = XPForLevel(Level);

	// Fold only the DELTA between the level already folded and the restored level, so this is idempotent
	// (re-running, or resetting then reloading, never double-counts). The gains match what GrantXP would
	// have added over those levels, so the startup health-init and death-respawn preserve them.
	if (Player && Player->Attributes)
	{
		const int32 DeltaLevels = Level - FoldedLevel;
		Player->DefaultMaxHealth = FMath::Max(1.f, Player->DefaultMaxHealth + DeltaLevels * HealthPerLevel);
		Player->DefaultMaxMana = FMath::Max(0.f, Player->DefaultMaxMana + DeltaLevels * ManaPerLevel);

		Player->Attributes->SetAttributeBaseHealth(Player->DefaultMaxHealth);
		Player->Attributes->SetAttributeMaxHealth(Player->DefaultMaxHealth);
		Player->Attributes->SetAttributeMaxMana(Player->DefaultMaxMana);
	}
	FoldedLevel = Level;

	UE_LOG(LogMMO, Log, TEXT("Progression restored: level %d, XP %d/%d."), Level, CurrentXP, XPToNext);
	OnRep_Progress();
}

void UMMOProgressionComponent::ShareXPWithParty(int32 KillXP)
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player || !Player->HasAuthority() || KillXP <= 0)
	{
		return;
	}
	UMMOPartyComponent* Party = Player->GetParty();
	if (!Party || !Party->IsInParty())
	{
		return; // solo — nothing to share
	}
	const int32 ShareXP = FMath::Max(1, FMath::RoundToInt(KillXP * SharedXPFraction));
	const float RangeSq = SharedXPRange * SharedXPRange;
	const FVector Origin = Player->GetActorLocation();
	for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
	{
		if (!Member || Member == Player)
		{
			continue;
		}
		if (FVector::DistSquared(Origin, Member->GetActorLocation()) > RangeSq)
		{
			continue;
		}
		if (UMMOProgressionComponent* MemberProg = Member->GetProgression())
		{
			MemberProg->GrantXP(ShareXP); // direct grant — does not re-trigger sharing
		}
	}
}

void UMMOProgressionComponent::ShareQuestKillsWithParty(int32 Count)
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player || !Player->HasAuthority() || Count <= 0)
	{
		return;
	}
	UMMOPartyComponent* Party = Player->GetParty();
	if (!Party || !Party->IsInParty())
	{
		return;
	}
	const float NearSq = KillCreditRange * KillCreditRange; // members closer than this scanned it themselves
	const FVector Origin = Player->GetActorLocation();
	for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
	{
		if (!Member || Member == Player)
		{
			continue;
		}
		if (FVector::DistSquared(Origin, Member->GetActorLocation()) <= NearSq)
		{
			continue; // near member already credited these kills via its own scan
		}
		if (UMMOQuestComponent* MemberQuests = Member->GetQuests())
		{
			MemberQuests->AdvanceKillQuests(Count);
		}
	}
}

void UMMOProgressionComponent::ScanKills()
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player)
	{
		return;
	}
	const AUnitBase* SelfUnit = Player;
	const int32 SelfTeam = SelfUnit->TeamId;
	const FVector Origin = Player->GetActorLocation();
	const float RangeSq = KillCreditRange * KillCreditRange;

	// 1) Credit kills among tracked hostiles that are now dead / gone.
	int32 Kills = 0;
	for (auto It = Tracked.CreateIterator(); It; ++It)
	{
		const AUnitBase* U = It->Get();
		if (!U || !U->Attributes || U->Attributes->GetHealth() <= 0.f)
		{
			++Kills;
			It.RemoveCurrent();
		}
	}
	if (Kills > 0)
	{
		GrantXP(Kills * XPPerKill);
		ShareXPWithParty(Kills * XPPerKill);  // party members nearby share the kill XP
		ShareQuestKillsWithParty(Kills);      // distant party-mates get shared quest progress
		OnKillsCredited.Broadcast(Kills);     // own quests (and anything else) tally from here

		// Gold: a flat reward per kill into the WeaponModule wallet (funds the vendor economy).
		if (GoldPerKill > 0)
		{
			if (UWeaponComponent* Wallet = Player->GetWeaponComponent())
			{
				Wallet->AddGold(Kills * GoldPerKill);
			}
		}

		// Loot: roll once per kill; in a party the drop is distributed (round-robin), else it is the
		// killer's. Members receive it in their own bag.
		if (UMMOInventoryComponent* Inv = Player->GetInventory())
		{
			UMMOPartyComponent* Party = Player->GetParty();
			for (int32 k = 0; k < Kills; ++k)
			{
				const FName Dropped = Inv->RollLootId();
				if (Dropped.IsNone())
				{
					continue;
				}
				AMMOPlayerCharacter* Recipient = (Party && Party->IsInParty())
					? Party->NextLootRecipient(Player->GetActorLocation(), KillCreditRange) : Player;
				UMMOInventoryComponent* RecvInv = Recipient ? Recipient->GetInventory() : Inv;
				if (RecvInv && RecvInv->AddToBagById(Dropped))
				{
					UE_LOG(LogMMO, Log, TEXT("%s looted '%s' for %s (%d/%d bag)."),
						*Player->GetName(), *Dropped.ToString(), *Recipient->GetName(), RecvInv->GetBagCount(), RecvInv->GetBagCapacity());
				}
			}
		}
	}

	// 2) Refresh the tracked set with alive hostiles in credit range.
	for (TActorIterator<AUnitBase> ActorIt(GetWorld()); ActorIt; ++ActorIt)
	{
		AUnitBase* U = *ActorIt;
		if (!U || U == Player || U->TeamId == SelfTeam || !U->Attributes || U->Attributes->GetHealth() <= 0.f)
		{
			continue;
		}
		if (FVector::DistSquared(Origin, U->GetActorLocation()) <= RangeSq)
		{
			Tracked.Add(U);
		}
	}
}

void UMMOProgressionComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	ScanTimer += DeltaTime;
	if (ScanTimer >= 0.5f)
	{
		ScanTimer = 0.f;
		ScanKills();
	}
}
