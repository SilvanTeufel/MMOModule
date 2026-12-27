// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Progression/MMOProgressionComponent.h"
#include "Spawning/MMOThreatComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Characters/Unit/UnitBase.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Talents/MMOTalentComponent.h"
#include "Party/MMOPartyComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Components/WeaponComponent.h"
#include "GAS/AttributeSetBase.h"
#include "Net/UnrealNetwork.h"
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
	CurrentXP += Player ? FMath::RoundToInt(Amount * (1.f + Player->GetRaceTrait(EMMORaceTrait::Experience))) : Amount;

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

void UMMOProgressionComponent::ShareXPWithParty(int32 KillXP, const AUnitBase* Victim)
{
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	UMMOPartyComponent* Party = Player && Player->HasAuthority() ? Player->GetParty() : nullptr;
	if (!Party || !Party->IsInParty() || KillXP <= 0)
	{
		return;
	}
	const int32 ShareXP = FMath::Max(1, FMath::RoundToInt(KillXP * SharedXPFraction));
	for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
	{
		UMMOProgressionComponent* MemberProg = Member && Member != Player ? Member->GetProgression() : nullptr;
		if (!MemberProg || (Victim && MemberProg->HasEngaged(Victim))
			|| FVector::DistSquared(Player->GetActorLocation(), Member->GetActorLocation()) > FMath::Square(SharedXPRange))
		{
			continue;
		}
		MemberProg->GrantXP(ShareXP); // direct grant, does not share again
	}
}

void UMMOProgressionComponent::ShareQuestKillsWithParty(int32 Count, const AUnitBase* Victim)
{
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	UMMOPartyComponent* Party = Player && Player->HasAuthority() ? Player->GetParty() : nullptr;
	if (!Party || !Party->IsInParty() || Count <= 0)
	{
		return;
	}
	for (AMMOPlayerCharacter* Member : Party->GetPartyMembers())
	{
		if (!Member || Member == Player || (Victim && Member->GetProgression() && Member->GetProgression()->HasEngaged(Victim)))
		{
			continue;
		}
		if (UMMOQuestComponent* MemberQuests = Member->GetQuests())
		{
			MemberQuests->AdvanceKillQuests(Count, Victim);
		}
	}
}

void UMMOProgressionComponent::MarkEngaged(AUnitBase* Unit)
{
	if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner())) { Player->MarkFight(); }
	if (!Unit || Unit == GetOwner() || !GetOwner()->HasAuthority() || !Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f)
	{
		return;
	}
	FEngagement& Engagement = Engaged.FindOrAdd(Unit);
	Engagement.Time = GetWorld()->GetTimeSeconds();
	Engagement.bCredited = false; // a revived opponent counts again
	if (UMMOThreatComponent* Threat = UMMOThreatComponent::Find(Unit)) { Threat->Add(Cast<AMMOPlayerCharacter>(GetOwner()), 1.f); } // noticed, even if the blow does nothing
}

bool UMMOProgressionComponent::HasEngaged(const AUnitBase* Unit) const
{
	return Engaged.Contains(const_cast<AUnitBase*>(Unit));
}

void UMMOProgressionComponent::ScanKills()
{
	const double Now = GetWorld()->GetTimeSeconds();
	TArray<AUnitBase*, TInlineAllocator<8>> Dead;
	for (auto It = Engaged.CreateIterator(); It; ++It)
	{
		AUnitBase* Unit = It->Key.Get();
		FEngagement& Engagement = It->Value;
		if (!Unit || !Unit->Attributes || Now - Engagement.Time > KillCreditSeconds)
		{
			It.RemoveCurrent(); // despawned or left alone; neither is a kill
		}
		else if (!Engagement.bCredited && Unit->Attributes->GetHealth() <= 0.f)
		{
			// The entry stays for a while: party members ask it whether this player fought the victim too.
			Engagement.bCredited = true;
			Engagement.Time = Now;
			Dead.Add(Unit);
		}
	}
	for (const AUnitBase* Victim : Dead) { CreditKill(Victim); }
}

void UMMOProgressionComponent::CreditKill(const AUnitBase* Victim)
{
	AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!Player)
	{
		return;
	}
	// Stronger ones teach more; what is far below the own level hardly anything.
	const int32 Above = Victim ? FMath::Max(1, Victim->GetCharacterLevel()) - 1 : 0;
	const int32 XP = FMath::Max(1, FMath::RoundToInt(XPPerKill * (1.f + 0.15f * Above) * (Level - Above > 6 ? 0.25f : 1.f)));
	GrantXP(XP);
	ShareXPWithParty(XP, Victim);
	if (UMMOQuestComponent* Quests = Player->GetQuests()) { Quests->AdvanceKillQuests(1, Victim); }
	ShareQuestKillsWithParty(1, Victim);
	OnKillsCredited.Broadcast(1); // achievements

	if (UWeaponComponent* Wallet = GoldPerKill > 0 ? Player->GetWeaponComponent() : nullptr)
	{
		Wallet->AddGold(FMath::RoundToInt(GoldPerKill * (1.f + 0.1f * Above)));
	}

	Player->GetProfessions()->RollMaterials(Victim ? FMath::Max(1, Victim->GetCharacterLevel()) : 1);

	// One drop per kill and party, however many of its members fought the victim.
	UMMOPartyComponent* Party = Player->GetParty();
	const bool bInParty = Party && Party->IsInParty();
	if (bInParty)
	{
		for (const AMMOPlayerCharacter* Member : Party->GetPartyMembers())
		{
			if (Member && Member->GetUniqueID() < Player->GetUniqueID() && Member->GetProgression() && Member->GetProgression()->HasEngaged(Victim))
			{
				return;
			}
		}
	}
	UMMOInventoryComponent* Inv = Player->GetInventory();
	const FName Dropped = Inv ? Inv->RollLootId() : NAME_None;
	if (Dropped.IsNone())
	{
		return;
	}
	AMMOPlayerCharacter* Recipient = bInParty ? Party->NextLootRecipient(Player->GetActorLocation(), SharedXPRange) : nullptr;
	if (!Recipient) { Recipient = Player; }
	UMMOInventoryComponent* RecvInv = Recipient->GetInventory();
	if (RecvInv && RecvInv->AddToBagById(Dropped))
	{
		UE_LOG(LogMMO, Log, TEXT("%s looted '%s' for %s (%d/%d bag)."),
			*Player->GetName(), *Dropped.ToString(), *Recipient->GetName(), RecvInv->GetBagCount(), RecvInv->GetBagCapacity());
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
	if (ScanTimer >= 0.25f)
	{
		ScanTimer = 0.f;
		ScanKills();
	}
}
