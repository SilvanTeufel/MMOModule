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
		OutName = NSLOCTEXT("MMO", "AchFirstKill", "Erster Sieg");
		OutDesc = NSLOCTEXT("MMO", "AchFirstKillD", "Erlege deinen ersten Gegner.");
		OutTitle = NSLOCTEXT("MMO", "TitleKaempfer", "der Kaempfer");
		break;
	case EMMOAchievement::Slayer:
		OutName = NSLOCTEXT("MMO", "AchSlayer", "Schlaechter");
		OutDesc = NSLOCTEXT("MMO", "AchSlayerD", "Erlege 50 Gegner.");
		OutTitle = NSLOCTEXT("MMO", "TitleSchlaechter", "der Schlaechter");
		break;
	case EMMOAchievement::Rich:
		OutName = NSLOCTEXT("MMO", "AchRich", "Wohlhabend");
		OutDesc = NSLOCTEXT("MMO", "AchRichD", "Besitze 1000 Gold.");
		OutTitle = NSLOCTEXT("MMO", "TitleReiche", "der Reiche");
		break;
	case EMMOAchievement::Veteran:
		OutName = NSLOCTEXT("MMO", "AchVeteran", "Veteran");
		OutDesc = NSLOCTEXT("MMO", "AchVeteranD", "Erreiche Stufe 10.");
		OutTitle = NSLOCTEXT("MMO", "TitleVeteran", "der Veteran");
		break;
	case EMMOAchievement::Adventurer:
		OutName = NSLOCTEXT("MMO", "AchAdv", "Abenteurer");
		OutDesc = NSLOCTEXT("MMO", "AchAdvD", "Schliesse 3 Quests ab.");
		OutTitle = NSLOCTEXT("MMO", "TitleAbenteurer", "der Abenteurer");
		break;
	case EMMOAchievement::Duelist:
		OutName = NSLOCTEXT("MMO", "AchDuel", "Duellant");
		OutDesc = NSLOCTEXT("MMO", "AchDuelD", "Gewinne ein Duell.");
		OutTitle = NSLOCTEXT("MMO", "TitleDuellant", "der Duellant");
		break;
	default:
		break;
	}
}
