// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MMOAppearance.generated.h"

class UMMOCrowdLook;
class USkeletalMesh;
class USkeletalMeshComponent;
struct FMMORace;

/** What somebody looks like, as chosen in the character creator. Every number is a place in a list of UMMOAppearanceSet. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOAppearance
{
	GENERATED_BODY()

	/** Place in UMMOAppearanceSet::Bodies + 1. 0: nothing has been chosen yet. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Body = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Face = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Skin = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Eyes = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Hair = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 HairColor = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Beard = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Horns = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Tattoo = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 TattooColor = 0;
	/** 0 short, 4 as usual, 8 tall. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Height = 4;
	/** 0 slender, 4 as usual, 8 heavy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Build = 4;
	/** 0 as usual, 8 strong. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Muscles = 2;
	/** 0 young, 8 old. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Appearance") uint8 Age = 0;

	static constexpr uint8 Steps = 8;

	bool IsSet() const { return Body > 0; }
	bool operator==(const FMMOAppearance& Other) const { return StaticStruct()->CompareScriptStruct(this, &Other, 0); }
	bool operator!=(const FMMOAppearance& Other) const { return !(*this == Other); }
};

/** A body to choose. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOBodyForm
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") FText DisplayName;
	/** On the skeleton of the mannequin. Hair, beards and horns are material slots of it: Hair_x, Beard_x, Horns_x. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TObjectPtr<USkeletalMesh> Mesh;
	/** The same for a crowd. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body") TObjectPtr<UMMOCrowdLook> Crowd;
	/** Share of those who get a beard when nobody chooses. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Body", meta = (ClampMin = "0", ClampMax = "1")) float BeardChance = 0.f;
};

/** One of several to choose from. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOLookChoice
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") FText DisplayName;
	/** Hair, beards, horns: what comes behind Hair_, Beard_ or Horns_ in the name of the material slot. Faces: the morph target. None: bald, shaven, as modelled. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") FName Part;
	/** Beards: a dark shade on the skin. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Look") bool bStubble = false;
};

/** Everything there is to choose from in the character creator, see UMMOModuleSettings::Appearances. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOAppearanceSet : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FMMOBodyForm> Bodies;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FMMOLookChoice> Faces;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FMMOLookChoice> Hairs;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FMMOLookChoice> Beards;
	/** Only for a race with FMMORace::bHorns. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FMMOLookChoice> Horns;
	/** The first is none, the others in the order of the channels of the two tattoo textures. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FMMOLookChoice> Tattoos;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FLinearColor> Skins;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FLinearColor> Eyes;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FLinearColor> HairColors;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance") TArray<FLinearColor> TattooColors;
	/** By how much the tallest and the shortest differ from the usual height of their race. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Appearance", meta = (ClampMin = "0", ClampMax = "0.2")) float HeightRange = 0.08f;

	/** The one of the project settings, or none. */
	static const UMMOAppearanceSet* Get();

	const TArray<FLinearColor>& SkinsOf(const FMMORace* Race) const;

	/** Everything within its list, and horns only where they belong. */
	FMMOAppearance Clean(FMMOAppearance Wanted, const FMMORace* Race) const;
	/** Somebody who could live there. The same seed is the same face. Keep: this body. */
	FMMOAppearance Roll(int32 Seed, const FMMORace* Race, uint8 Keep = 0) const;

	float HeightOf(const FMMOAppearance& Look) const { return 1.f + HeightRange * (float(Look.Height) / FMMOAppearance::Steps * 2.f - 1.f); }

	/** Colours and parts for the materials, behind the equipment in the custom data of a body. */
	static constexpr int32 NumFloats = 8;
	void Pack(const FMMOAppearance& Look, const FMMORace* Race, bool bHidesHair, float (&Out)[NumFloats]) const;

	/** Turns a body on the mannequin's skeleton into this person. */
	void Apply(USkeletalMeshComponent& Mesh, const FMMOAppearance& Look, const FMMORace* Race, bool bHidesHair) const;
};
