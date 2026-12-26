// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Quests/MMOQuestTextLibrary.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "UI/MMOSay.h"

using MMOText::Say;

namespace
{
	// Deterministic pick from a fixed list by a seed, so a quest id always yields the same phrasing.
	FText Pick(const TArray<FText>& List, uint32 Seed)
	{
		return List.Num() ? List[Seed % (uint32)List.Num()] : FText::GetEmpty();
	}
}

void UMMOQuestTextLibrary::MakeTemplateText(const FMMOQuestGenContext& Context, FText& OutTitle, FText& OutDescription)
{
	const FString Enemy = Context.EnemyLabel.IsEmpty() ? Say(NSLOCTEXT("MMOHUD", "Enemies", "enemies")) : Context.EnemyLabel;
	const FString Zone = Context.ZoneName.IsEmpty() ? Say(NSLOCTEXT("MMOHUD", "TheseParts", "these parts")) : Context.ZoneName;
	const uint32 Seed = GetTypeHash(Context.QuestId);

	// Placeholder-based phrase banks (UE5.8's checked Printf rejects a runtime-selected format string,
	// so we fill {tokens} by hand). Title + task depend on the objective type; all take the {enemy} noun.
	static const TArray<FText> KillTitles = {
		NSLOCTEXT("MMOHUD", "BountyEnemy", "Bounty: {enemy}"), NSLOCTEXT("MMOHUD", "ThePlagueOfEnemy", "The Plague of {enemy}"), NSLOCTEXT("MMOHUD", "HuntingEnemy", "Hunting {enemy}"), NSLOCTEXT("MMOHUD", "TheWrathOfEnemy", "The Wrath of {enemy}"),
	};
	static const TArray<FText> CollectTitles = {
		NSLOCTEXT("MMOHUD", "WantedEnemy", "Wanted: {enemy}"), NSLOCTEXT("MMOHUD", "GatheringEnemy", "Gathering: {enemy}"), NSLOCTEXT("MMOHUD", "ASupplyOfEnemy", "A Supply of {enemy}"), NSLOCTEXT("MMOHUD", "TheHarvestOfEnemy", "The Harvest of {enemy}"),
	};
	static const TArray<FText> TalkTitles = {
		NSLOCTEXT("MMOHUD", "AMessageForEnemy", "A Message for {enemy}"), NSLOCTEXT("MMOHUD", "AVisitToEnemy", "A Visit to {enemy}"), NSLOCTEXT("MMOHUD", "AWordWithEnemy", "A Word with {enemy}"), NSLOCTEXT("MMOHUD", "SeekOutEnemy", "Seek out {enemy}"),
	};
	static const TArray<FText> KillTasks = {
		NSLOCTEXT("MMOHUD", "DefeatCountEnemyToRestoreOrder", "Defeat {count} {enemy} to restore order."),
		NSLOCTEXT("MMOHUD", "YouAreAskedToBringDownCountEnemy", "You are asked to bring down {count} {enemy}."),
		NSLOCTEXT("MMOHUD", "DefeatCountEnemyAndPutAnEndToTheirMischief", "Defeat {count} {enemy} and put an end to their mischief."),
		NSLOCTEXT("MMOHUD", "GetRidOfCountEnemyBeforeItIsTooLate", "Get rid of {count} {enemy} before it is too late."),
	};
	static const TArray<FText> CollectTasks = {
		NSLOCTEXT("MMOHUD", "CollectCountEnemyAndBringThemBack", "Collect {count} {enemy} and bring them back."),
		NSLOCTEXT("MMOHUD", "ProcureCountEnemyForTheClient", "Procure {count} {enemy} for the client."),
		NSLOCTEXT("MMOHUD", "GatherCountEnemy", "Gather {count} {enemy}."),
		NSLOCTEXT("MMOHUD", "FindCountEnemyInTheWilderness", "Find {count} {enemy} in the wilderness."),
	};
	static const TArray<FText> TalkTasks = {
		NSLOCTEXT("MMOHUD", "SeekOutEnemyAndDeliverTheMessage", "Seek out {enemy} and deliver the message."),
		NSLOCTEXT("MMOHUD", "SpeakWithEnemy", "Speak with {enemy}."),
		NSLOCTEXT("MMOHUD", "FindEnemyAndListenToWhatTheyHaveToSay", "Find {enemy} and listen to what they have to say."),
		NSLOCTEXT("MMOHUD", "PayEnemyAVisit", "Pay {enemy} a visit."),
	};
	const bool bCollect = Context.ObjectiveType == EMMOObjectiveType::Collect;
	const bool bTalk = Context.ObjectiveType == EMMOObjectiveType::TalkTo;
	const TArray<FText>& TitleForms = bTalk ? TalkTitles : (bCollect ? CollectTitles : KillTitles);
	const TArray<FText>& TaskForms  = bTalk ? TalkTasks  : (bCollect ? CollectTasks  : KillTasks);

	static const TArray<FText> IntroForms = {
		NSLOCTEXT("MMOHUD", "ThePeopleOfZoneNeedYourHelp", "The people of {zone} need your help."),
		NSLOCTEXT("MMOHUD", "ThereIsMuchToDoInZone", "There is much to do in {zone}."),
		NSLOCTEXT("MMOHUD", "TravellersBringNewsFromZone", "Travellers bring news from {zone}."),
		NSLOCTEXT("MMOHUD", "ATaskReachesYouFromZone", "A task reaches you from {zone}."),
	};
	static const TArray<FText> RewardForms = {
		NSLOCTEXT("MMOHUD", "YourRewardGoldGold", "Your reward: {gold} gold."),
		NSLOCTEXT("MMOHUD", "GoldGoldAwaitYouAsThanks", "{gold} gold await you as thanks."),
		NSLOCTEXT("MMOHUD", "YouArePromisedGoldGold", "You are promised {gold} gold."),
	};

	auto Fill = [&](const FText& Form) -> FString
	{
		FString S = Form.ToString();
		S.ReplaceInline(TEXT("{enemy}"), *Enemy);
		S.ReplaceInline(TEXT("{zone}"), *Zone);
		S.ReplaceInline(TEXT("{count}"), *FString::FromInt(FMath::Max(1, Context.KillCount)));
		S.ReplaceInline(TEXT("{gold}"), *FString::FromInt(Context.RewardGold));
		return S;
	};

	OutTitle = FText::FromString(Fill(Pick(TitleForms, Seed)));

	FString Desc = Fill(Pick(IntroForms, Seed >> 2)) + TEXT(" ") + Fill(Pick(TaskForms, Seed >> 4));
	if (Context.RewardGold > 0)
	{
		Desc += TEXT(" ") + Fill(Pick(RewardForms, Seed >> 6));
	}
	OutDescription = FText::FromString(Desc);
}

FString UMMOQuestTextLibrary::BuildLLMPrompt(const FMMOQuestGenContext& Context)
{
	const FString Enemy = Context.EnemyLabel.IsEmpty() ? Say(NSLOCTEXT("MMOHUD", "Enemies", "enemies")) : Context.EnemyLabel;
	const FString Zone = Context.ZoneName.IsEmpty() ? Say(NSLOCTEXT("MMOHUD", "AForestRegion", "a forest region")) : Context.ZoneName;
	const int32 N = FMath::Max(1, Context.KillCount);
	FString Goal;
	switch (Context.ObjectiveType)
	{
	case EMMOObjectiveType::Collect: Goal = FString::Printf(TEXT("collect %d %s in %s"), N, *Enemy, *Zone); break;
	case EMMOObjectiveType::TalkTo:  Goal = FString::Printf(TEXT("visit %s in %s"), *Enemy, *Zone); break;
	default:                         Goal = FString::Printf(TEXT("defeat %d %s in %s"), N, *Enemy, *Zone); break;
	}
	// Ask for a strict, easy-to-parse shape and a fixed language/length so the reply is usable as-is.
	return FString::Printf(
		TEXT("You write quests for a fantasy MMORPG. Write one short quest in %s. ")
		TEXT("Objective: %s.%s%s ")
		TEXT("Answer EXACTLY in this format, with nothing added:\n")
		TEXT("Title: <at most 6 words>\n")
		TEXT("Description: <2 to 3 atmospheric sentences that fit the objective and mention the %s>"),
		*FInternationalization::Get().GetCurrentLanguage()->GetEnglishName(),
		*Goal,
		Context.Theme.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" Theme: %s."), *Context.Theme),
		Context.RewardGold > 0 ? *FString::Printf(TEXT(" Reward: %d gold."), Context.RewardGold) : TEXT(""),
		*Enemy);
}

bool UMMOQuestTextLibrary::ParseLLMText(const FString& Reply, FText& OutTitle, FText& OutDescription)
{
	FString Title, Desc;
	FString Working = Reply;
	Working.ReplaceInline(TEXT("\r"), TEXT(""));

	TArray<FString> Lines;
	Working.ParseIntoArray(Lines, TEXT("\n"), true);
	for (const FString& Raw : Lines)
	{
		FString Line = Raw.TrimStartAndEnd();
		if (Line.StartsWith(TEXT("Title:")))
		{
			Title = Line.RightChop(6).TrimStartAndEnd();
		}
		else if (Line.StartsWith(TEXT("Description:")))
		{
			Desc = Line.RightChop(12).TrimStartAndEnd();
		}
		else if (!Desc.IsEmpty())
		{
			Desc += TEXT(" ") + Line; // description wrapped onto extra lines
		}
	}

	// Strip markdown emphasis the model sometimes adds.
	auto Clean = [](FString& S)
	{
		S.ReplaceInline(TEXT("**"), TEXT(""));
		S.ReplaceInline(TEXT("*"), TEXT(""));
		S.ReplaceInline(TEXT("\""), TEXT(""));
	};
	Clean(Title);
	Clean(Desc);

	if (Title.IsEmpty() && Desc.IsEmpty())
	{
		return false;
	}
	if (!Title.IsEmpty()) { OutTitle = FText::FromString(Title); }
	if (!Desc.IsEmpty())  { OutDescription = FText::FromString(Desc); }
	return true;
}
