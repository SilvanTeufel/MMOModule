// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "MMOAchievementTypes.generated.h"

/** The achievements a character can unlock. Each grants a title the player can wear. */
UENUM(BlueprintType)
enum class EMMOAchievement : uint8
{
	FirstKill,   // 1 kill
	Slayer,      // 50 kills
	Rich,        // 1000 gold
	Veteran,     // level 10
	Adventurer,  // 3 quests completed
	Duelist,     // win a duel
	Count        UMETA(Hidden)
};

namespace MMOAchievements
{
	constexpr int32 Num = (int32)EMMOAchievement::Count;
}

/** Name / description / granted title for an achievement (German). */
FORCEINLINE void MMOGetAchievementInfo(EMMOAchievement A, FText& OutName, FText& OutDesc, FText& OutTitle)
{
	switch (A)
	{
	case EMMOAchievement::FirstKill:
		OutName = NSLOCTEXT("MMO", "AchFirstKill", "First Victory");
		OutDesc = NSLOCTEXT("MMO", "AchFirstKillD", "Defeat your first enemy.");
		OutTitle = NSLOCTEXT("MMO", "TitleKaempfer", "the Fighter");
		break;
	case EMMOAchievement::Slayer:
		OutName = NSLOCTEXT("MMO", "AchSlayer", "Slayer");
		OutDesc = NSLOCTEXT("MMO", "AchSlayerD", "Defeat 50 enemies.");
		OutTitle = NSLOCTEXT("MMO", "TitleSchlaechter", "the Slayer");
		break;
	case EMMOAchievement::Rich:
		OutName = NSLOCTEXT("MMO", "AchRich", "Wealthy");
		OutDesc = NSLOCTEXT("MMO", "AchRichD", "Own 1000 gold.");
		OutTitle = NSLOCTEXT("MMO", "TitleReiche", "the Rich");
		break;
	case EMMOAchievement::Veteran:
		OutName = NSLOCTEXT("MMO", "AchVeteran", "Veteran");
		OutDesc = NSLOCTEXT("MMO", "AchVeteranD", "Reach level 10.");
		OutTitle = NSLOCTEXT("MMO", "TitleVeteran", "the Veteran");
		break;
	case EMMOAchievement::Adventurer:
		OutName = NSLOCTEXT("MMO", "AchAdv", "Adventurer");
		OutDesc = NSLOCTEXT("MMO", "AchAdvD", "Complete 3 quests.");
		OutTitle = NSLOCTEXT("MMO", "TitleAbenteurer", "the Adventurer");
		break;
	case EMMOAchievement::Duelist:
		OutName = NSLOCTEXT("MMO", "AchDuel", "Duelist");
		OutDesc = NSLOCTEXT("MMO", "AchDuelD", "Win a duel.");
		OutTitle = NSLOCTEXT("MMO", "TitleDuellant", "the Duelist");
		break;
	default:
		break;
	}
}
