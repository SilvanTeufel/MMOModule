// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

// MMO.Test.Creator goes through the character creator: every race with both bodies, every haircut, beard, pair of horns and tattoo,
// then every class. Nobody is made. The same looks are put on the player and compared with what the mesh really shows.

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Characters/MMOAppearance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Containers/Ticker.h"
#include "Controller/MMOPlayerController.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/IConsoleManager.h"
#include "InputKeyEventArgs.h"
#include "MMOLog.h"
#include "MMOTestRun.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "UI/MMOHUD.h"

namespace MMOCreatorTest
{
	struct FStep { FString Name; TArray<FString> Boxes; TFunction<bool()> Check; };
	static TArray<FStep> GSteps;
	static int32 GAt = 0, GStage = 0;
	static double GSince = 0.0;
	static bool GShots = false;

	static AMMOPlayerController* PC()
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (World && (Context.WorldType == EWorldType::Game || Context.WorldType == EWorldType::PIE)) { return Cast<AMMOPlayerController>(World->GetFirstPlayerController()); }
		}
		return nullptr;
	}
	static AMMOPlayerCharacter* Me() { return PC() ? Cast<AMMOPlayerCharacter>(PC()->GetPawn()) : nullptr; }
	static AMMOHUD* Hud() { return PC() ? Cast<AMMOHUD>(PC()->GetHUD()) : nullptr; }

	/** Hair, beards and horns the mesh of the player shows at its finest level. */
	static TSet<FString> Shown()
	{
		TSet<FString> Out;
		USkeletalMeshComponent* Mesh = Me()->GetMesh();
		const USkeletalMesh* Asset = Mesh->GetSkeletalMeshAsset();
		const FSkeletalMeshRenderData* Data = Asset ? Asset->GetResourceForRendering() : nullptr;
		if (!Data || !Data->LODRenderData.Num()) { return Out; }
		for (const FSkelMeshRenderSection& Section : Data->LODRenderData[0].RenderSections)
		{
			const FString Slot = Asset->GetMaterials()[Section.MaterialIndex].MaterialSlotName.ToString();
			if ((Slot.StartsWith(TEXT("Hair_")) || Slot.StartsWith(TEXT("Beard_")) || Slot.StartsWith(TEXT("Horns_"))) && Mesh->IsMaterialSectionShown(Section.MaterialIndex, 0)) { Out.Add(Slot); }
		}
		return Out;
	}

	static void Build()
	{
		GSteps.Empty();
		const UMMOAppearanceSet& Set = *UMMOAppearanceSet::Get();
		const TArray<FMMORace>& Races = Me()->GetClasses()->ClassSet->Races;
		const auto Add = [](const FString& Name, TArray<FString> Boxes, TFunction<bool()> Check) { GSteps.Add({ Name, MoveTemp(Boxes), MoveTemp(Check) }); };
		const auto Wear = []() { Me()->SetRace(Hud()->GetPickedRace()->Id); Me()->SetAppearance(Hud()->GetPickedLook()); };
		for (int32 r = 0; r < Races.Num(); ++r)
		{
			for (int32 b = 0; b < Set.Bodies.Num(); ++b)
			{
				Add(FString::Printf(TEXT("%s, %s"), *Races[r].Id.ToString(), *Set.Bodies[b].DisplayName.ToString()), { FString::Printf(TEXT("chars_race_%d"), r), FString::Printf(TEXT("chars_body_%d"), b) }, [r, b, &Races, &Set, Wear]()
				{
					Wear();
					const FMMOAppearance& Look = Me()->GetAppearance();
					const FMMORace& Race = Races[r];
					const bool bMorph = Race.Morph.IsNone() || Me()->GetMesh()->GetMorphTarget(Race.Morph) == 1.f;
					MMOTestRun::Check(bMorph && Me()->GetMesh()->GetSkeletalMeshAsset() == Set.Bodies[b].Mesh && Look.Body == b + 1 && (Look.Horns == 0 || Race.bHorns), FString::Printf(TEXT("Creator: %s %d"), *Race.Id.ToString(), b),
						FString::Printf(TEXT("%s, Morph %s %d, Hoerner %d"), *GetNameSafe(Me()->GetMesh()->GetSkeletalMeshAsset()), *Race.Morph.ToString(), bMorph, Look.Horns));
					return true;
				});
			}
		}
		const int32 Horned = Races.IndexOfByPredicate([](const FMMORace& One) { return One.bHorns; });
		Add(TEXT("Aussehen"), { FString::Printf(TEXT("chars_race_%d"), FMath::Max(0, Horned)), TEXT("chars_body_1"), TEXT("chars_step_01") }, []() { return true; });
		const auto Each = [&](const TCHAR* Field, const TArray<FMMOLookChoice>& From, const TCHAR* Prefix)
		{
			for (int32 i = 0; i < From.Num(); ++i)
			{
				const FString Part = Prefix && !From[i].Part.IsNone() ? FString(Prefix) + From[i].Part.ToString() : FString();
				Add(FString::Printf(TEXT("%s %d"), Field, i), { FString::Printf(TEXT("chars_look_%s_%d"), Field, i) }, [Part, Field, i, Prefix, Wear]()
				{
					Wear();
					const TSet<FString> Is = Shown();
					int32 Same = 0;
					for (const FString& One : Is) { Same += Prefix && One.StartsWith(Prefix); }
					MMOTestRun::Check(!Prefix || (Part.IsEmpty() ? Same == 0 : Same == 1 && Is.Contains(Part)), FString::Printf(TEXT("Creator: %s %d"), Field, i), FString::Join(Is.Array(), TEXT(" ")));
					return true;
				});
			}
		};
		Each(TEXT("face"), Set.Faces, nullptr);
		Each(TEXT("hair"), Set.Hairs, TEXT("Hair_"));
		Each(TEXT("beard"), Set.Beards, TEXT("Beard_"));
		if (Horned != INDEX_NONE) { Each(TEXT("horns"), Set.Horns, TEXT("Horns_")); }
		Each(TEXT("tattoo"), Set.Tattoos, nullptr);
		for (const TCHAR* Field : { TEXT("build"), TEXT("muscles"), TEXT("age"), TEXT("height") }) { for (const int32 v : { 0, 8 }) { Add(FString::Printf(TEXT("%s %d"), Field, v), { FString::Printf(TEXT("chars_look_%s_%d"), Field, v) }, []() { return true; }); } }
		Add(TEXT("Klassen"), { TEXT("chars_step_02") }, []() { return true; });
		for (int32 c = 0; c < Me()->GetClasses()->NumClasses(); ++c) { Add(FString::Printf(TEXT("Klasse %d"), c), { FString::Printf(TEXT("chars_class_%d"), c) }, []() { return true; }); }
	}

	static bool Tick(float)
	{
		const double Time = FPlatformTime::Seconds() - GSince;
		if (!Me() || !Hud() || !Me()->GetClasses() || !Me()->GetClasses()->ClassSet || Time > 30.0)
		{
			if (Time < 30.0) { return true; }
			MMOTestRun::Check(false, TEXT("Creator"), TEXT("keine Figur"));
			MMOTestRun::End();
			return false;
		}
		const auto Go = [](int32 Stage) { GStage = Stage; GSince = FPlatformTime::Seconds(); };
		if (GStage == 0)
		{
			if (Time < 5.0) { return true; }
			if (!UMMOAppearanceSet::Get()) { MMOTestRun::Check(false, TEXT("Creator"), TEXT("kein Aussehen in den Einstellungen")); MMOTestRun::End(); return false; }
			Build();
			Hud()->ToggleCharacters();
			Hud()->NotifyHitBoxClick(TEXT("chars_new"));
			MMOTestRun::Check(Hud()->IsCreating(), TEXT("Creator offen"), FString::Printf(TEXT("%d Schritte"), GSteps.Num()));
			GAt = 0;
			Go(1);
			return true;
		}
		if (GStage == 1)
		{
			if (Time < 0.2) { return true; }
			if (!GSteps.IsValidIndex(GAt))
			{
				Hud()->NotifyHitBoxClick(TEXT("chars_cancel"));
				MMOTestRun::Check(!Hud()->IsCreating(), TEXT("Creator abgebrochen"), FString());
				MMOTestRun::End();
				return false;
			}
			for (const FString& Box : GSteps[GAt].Boxes) { Hud()->NotifyHitBoxClick(FName(Box)); }
			Go(2);
			return true;
		}
		if (GStage == 2)
		{
			if (Time < (GShots ? 1.3 : 0.15)) { return true; }
			GSteps[GAt].Check();
			if (GShots) { UE_LOG(LogMMO, Display, TEXT("MMO_SHOT %s"), *GSteps[GAt].Name); PC()->ConsoleCommand(TEXT("Shot showui")); }
			++GAt;
			Go(1);
		}
		return true;
	}

	static FAutoConsoleCommand GTest(TEXT("MMO.Test.Creator"), TEXT("Goes through the character creator. 'shots' takes pictures."), FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
	{
		MMOTestRun::Begin();
		GShots = Args.Contains(TEXT("shots"));
		GStage = 0;
		GSince = FPlatformTime::Seconds();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick));
	}));
}

#endif
