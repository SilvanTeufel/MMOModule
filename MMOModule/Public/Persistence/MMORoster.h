// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "Characters/MMOAppearance.h"
#include "MMORoster.generated.h"

/** One line in the list of characters: enough to choose by, without loading the character itself. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOCharacterEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "MMO") FGuid Id;
	UPROPERTY(BlueprintReadOnly, Category = "MMO") FString Name;
	UPROPERTY(BlueprintReadOnly, Category = "MMO") int32 Level = 1;
	/** Index of the class, -1 = none. */
	UPROPERTY(BlueprintReadOnly, Category = "MMO") int32 ClassIndex = INDEX_NONE;
	/** Chosen at creation, see UMMOClassComponent::ChooseClass. None in characters from before there was a choice, until they are played again. */
	UPROPERTY(BlueprintReadOnly, Category = "MMO") FName ClassId;
	UPROPERTY(BlueprintReadOnly, Category = "MMO") FName RaceId;
	UPROPERTY(BlueprintReadOnly, Category = "MMO") FMMOAppearance Appearance;
	UPROPERTY(BlueprintReadOnly, Category = "MMO") FName MapName;
	/** UTC. Zero = never. */
	UPROPERTY(BlueprintReadOnly, Category = "MMO") FDateTime PlayedAt;
};

/** All characters of one account. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMORoster
{
	GENERATED_BODY()

	static constexpr int32 MaxCharacters = 10;

	UPROPERTY(BlueprintReadOnly, Category = "MMO") TArray<FMMOCharacterEntry> Characters;
	/** The one that comes into the world at the next login. */
	UPROPERTY(BlueprintReadOnly, Category = "MMO") FGuid Chosen;
	/** A character of every class has been put on the list, see UMMOModuleSettings::bCharacterPerClass. */
	UPROPERTY() bool bOffered = false;

	FMMOCharacterEntry* Find(const FGuid& Id) { return Characters.FindByPredicate([&Id](const FMMOCharacterEntry& One) { return One.Id == Id; }); }
	const FMMOCharacterEntry* Find(const FGuid& Id) const { return const_cast<FMMORoster*>(this)->Find(Id); }
	bool IsNameTaken(const FString& Name) const { return Characters.ContainsByPredicate([&Name](const FMMOCharacterEntry& One) { return One.Name.Equals(Name, ESearchCase::IgnoreCase); }); }

	/** Letters, also with accents, single spaces, hyphens and apostrophes; 3 to 16 of them. Empty = not a name. */
	static FString CleanName(const FString& Wanted);
	static FString SuggestName();
};

/** The file of a roster. */
UCLASS()
class MMOMODULE_API UMMORosterSave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() FMMORoster Roster;
};
