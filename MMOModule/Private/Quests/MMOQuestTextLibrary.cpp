// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Quests/MMOQuestTextLibrary.h"

namespace
{
	// Deterministic pick from a fixed list by a seed, so a quest id always yields the same phrasing.
	const TCHAR* Pick(const TArray<const TCHAR*>& List, uint32 Seed)
	{
		return List.Num() ? List[Seed % (uint32)List.Num()] : TEXT("");
	}
}

void UMMOQuestTextLibrary::MakeTemplateText(const FMMOQuestGenContext& Context, FText& OutTitle, FText& OutDescription)
{
	const FString Enemy = Context.EnemyLabel.IsEmpty() ? TEXT("Gegner") : Context.EnemyLabel;
	const FString Zone = Context.ZoneName.IsEmpty() ? TEXT("dieser Gegend") : Context.ZoneName;
	const uint32 Seed = GetTypeHash(Context.QuestId);

	// Placeholder-based phrase banks (UE5.8's checked Printf rejects a runtime-selected format string,
	// so we fill {tokens} by hand). Title + task depend on the objective type; all take the {enemy} noun.
	static const TArray<const TCHAR*> KillTitles = {
		TEXT("Kopfgeld: {enemy}"), TEXT("Die Plage der {enemy}"), TEXT("Jagd auf {enemy}"), TEXT("Der Zorn der {enemy}"),
	};
	static const TArray<const TCHAR*> CollectTitles = {
		TEXT("Gesucht: {enemy}"), TEXT("Sammelauftrag: {enemy}"), TEXT("Vorrat an {enemy}"), TEXT("Die Ernte der {enemy}"),
	};
	static const TArray<const TCHAR*> TalkTitles = {
		TEXT("Botschaft an {enemy}"), TEXT("Besuch bei {enemy}"), TEXT("Ein Wort mit {enemy}"), TEXT("Aufsuchen: {enemy}"),
	};
	static const TArray<const TCHAR*> KillTasks = {
		TEXT("Erlege {count} {enemy}, um die Ordnung wiederherzustellen."),
		TEXT("Man bittet dich, {count} {enemy} zur Strecke zu bringen."),
		TEXT("Toete {count} {enemy} und beende ihr Unwesen."),
		TEXT("Beseitige {count} {enemy}, ehe es zu spaet ist."),
	};
	static const TArray<const TCHAR*> CollectTasks = {
		TEXT("Sammle {count} {enemy} und bringe sie zurueck."),
		TEXT("Beschaffe {count} {enemy} fuer den Auftraggeber."),
		TEXT("Trage {count} {enemy} zusammen."),
		TEXT("Finde {count} {enemy} in der Wildnis."),
	};
	static const TArray<const TCHAR*> TalkTasks = {
		TEXT("Suche {enemy} auf und ueberbringe die Nachricht."),
		TEXT("Sprich mit {enemy}."),
		TEXT("Finde {enemy} und hoere, was er zu sagen hat."),
		TEXT("Statte {enemy} einen Besuch ab."),
	};
	const bool bCollect = Context.ObjectiveType == EMMOObjectiveType::Collect;
	const bool bTalk = Context.ObjectiveType == EMMOObjectiveType::TalkTo;
	const TArray<const TCHAR*>& TitleForms = bTalk ? TalkTitles : (bCollect ? CollectTitles : KillTitles);
	const TArray<const TCHAR*>& TaskForms  = bTalk ? TalkTasks  : (bCollect ? CollectTasks  : KillTasks);

	static const TArray<const TCHAR*> IntroForms = {
		TEXT("Die Bewohner von {zone} brauchen deine Hilfe."),
		TEXT("In {zone} gibt es viel zu tun."),
		TEXT("Reisende bringen Kunde aus {zone}."),
		TEXT("Ein Auftrag erreicht dich aus {zone}."),
	};
	static const TArray<const TCHAR*> RewardForms = {
		TEXT("Dein Lohn: {gold} Gold."),
		TEXT("Als Dank winken {gold} Gold."),
		TEXT("Man verspricht dir {gold} Gold."),
	};

	auto Fill = [&](const TCHAR* Form) -> FString
	{
		FString S(Form);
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
	const FString Enemy = Context.EnemyLabel.IsEmpty() ? TEXT("Gegner") : Context.EnemyLabel;
	const FString Zone = Context.ZoneName.IsEmpty() ? TEXT("einer Waldregion") : Context.ZoneName;
	const int32 N = FMath::Max(1, Context.KillCount);
	FString Goal;
	switch (Context.ObjectiveType)
	{
	case EMMOObjectiveType::Collect: Goal = FString::Printf(TEXT("%d %s in %s sammeln"), N, *Enemy, *Zone); break;
	case EMMOObjectiveType::TalkTo:  Goal = FString::Printf(TEXT("%s in %s aufsuchen"), *Enemy, *Zone); break;
	default:                         Goal = FString::Printf(TEXT("%d %s in %s besiegen"), N, *Enemy, *Zone); break;
	}
	// Ask for a strict, easy-to-parse shape and a fixed language/length so the reply is usable as-is.
	return FString::Printf(
		TEXT("Du bist ein Questschreiber fuer ein Fantasy-MMORPG. Schreibe auf Deutsch eine kurze Quest. ")
		TEXT("Ziel: %s.%s%s ")
		TEXT("Antworte EXAKT in diesem Format, ohne Zusatz:\n")
		TEXT("Title: <max 6 Woerter>\n")
		TEXT("Description: <2 bis 3 Saetze, atmosphaerisch, passend zum Ziel, nenne die %s>"),
		*Goal,
		Context.Theme.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" Thema: %s."), *Context.Theme),
		Context.RewardGold > 0 ? *FString::Printf(TEXT(" Belohnung: %d Gold."), Context.RewardGold) : TEXT(""),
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
