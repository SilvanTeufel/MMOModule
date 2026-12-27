// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Characters/MMOAppearance.h"
#include "Classes/MMOClassTypes.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Inventory/MMOInventoryComponent.h"
#include "Misc/PackageName.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Settings/MMOModuleSettings.h"

const UMMOAppearanceSet* UMMOAppearanceSet::Get()
{
	const TSoftObjectPtr<UMMOAppearanceSet>& Wanted = UMMOModuleSettings::Get()->Appearances;
	if (Wanted.IsValid()) { return Wanted.Get(); }
	return !Wanted.IsNull() && FPackageName::DoesPackageExist(Wanted.GetLongPackageName()) ? Wanted.LoadSynchronous() : nullptr;
}

const TArray<FLinearColor>& UMMOAppearanceSet::SkinsOf(const FMMORace* Race) const
{
	return Race && Race->Skins.Num() ? Race->Skins : Skins;
}

FMMOAppearance UMMOAppearanceSet::Clean(FMMOAppearance Wanted, const FMMORace* Race) const
{
	const auto Within = [](uint8& Value, int32 Num) { Value = uint8(FMath::Clamp(int32(Value), 0, FMath::Max(0, Num - 1))); };
	Wanted.Body = uint8(FMath::Clamp(int32(Wanted.Body), 1, FMath::Max(1, Bodies.Num())));
	Within(Wanted.Face, Faces.Num());
	Within(Wanted.Skin, SkinsOf(Race).Num());
	Within(Wanted.Eyes, Eyes.Num());
	Within(Wanted.Hair, Hairs.Num());
	Within(Wanted.HairColor, HairColors.Num());
	Within(Wanted.Beard, Beards.Num());
	Within(Wanted.Horns, Race && Race->bHorns ? Horns.Num() : 1);
	Within(Wanted.Tattoo, Tattoos.Num());
	Within(Wanted.TattooColor, TattooColors.Num());
	for (uint8* Step : { &Wanted.Height, &Wanted.Build, &Wanted.Muscles, &Wanted.Age }) { *Step = FMath::Min(*Step, FMMOAppearance::Steps); }
	return Wanted;
}

FMMOAppearance UMMOAppearanceSet::Roll(int32 Seed, const FMMORace* Race, uint8 Keep) const
{
	FRandomStream Dice(Seed);
	Dice.FRand(); // seeds next to each other begin alike
	const auto Any = [&Dice](int32 Num) { return uint8(Num > 0 ? Dice.RandHelper(Num) : 0); };
	FMMOAppearance Out;
	Out.Body = Keep ? Keep : Any(Bodies.Num()) + 1;
	Out.Face = Any(Faces.Num());
	Out.Skin = Any(SkinsOf(Race).Num());
	Out.Eyes = Any(Eyes.Num());
	Out.Hair = Any(Hairs.Num());
	Out.HairColor = Any(HairColors.Num());
	if (Bodies.IsValidIndex(Out.Body - 1) && Dice.FRand() < Bodies[Out.Body - 1].BeardChance) { Out.Beard = Any(Beards.Num()); }
	Out.Horns = Any(Horns.Num());
	if (Dice.FRand() < 0.3f) { Out.Tattoo = Any(Tattoos.Num()); }
	Out.TattooColor = Any(TattooColors.Num());
	Out.Height = uint8(Dice.RandRange(2, 6));
	Out.Build = uint8(Dice.RandRange(2, 5));
	Out.Muscles = uint8(Dice.RandRange(0, 5));
	Out.Age = uint8(FMath::Max(0, Dice.RandRange(-4, 6)));
	return Clean(Out, Race);
}

void UMMOAppearanceSet::Pack(const FMMOAppearance& Look, const FMMORace* Race, bool bHidesHair, float (&Out)[NumFloats]) const
{
	// The root, else dark skin would have three shades. Whole numbers below 2^24 survive a float exactly.
	const auto Color = [](const TArray<FLinearColor>& From, int32 Index)
	{
		const FLinearColor C = From.IsValidIndex(Index) ? From[Index] : FLinearColor(0.5f, 0.5f, 0.5f);
		const auto Bits = [](float V) { return FMath::RoundToInt(FMath::Sqrt(FMath::Clamp(V, 0.f, 1.f)) * 255.f); };
		return float(Bits(C.R) * 65536 + Bits(C.G) * 256 + Bits(C.B));
	};
	const bool bHair = Hairs.IsValidIndex(Look.Hair) && !Hairs[Look.Hair].Part.IsNone();
	Out[0] = Color(SkinsOf(Race), Look.Skin);
	Out[1] = Color(HairColors, Look.HairColor);
	Out[2] = Color(Eyes, Look.Eyes);
	Out[3] = Color(TattooColors, Look.TattooColor);
	Out[4] = float(Look.Tattoo + (Beards.IsValidIndex(Look.Beard) && Beards[Look.Beard].bStubble ? 8 : 0) + (bHair ? 16 : 0));
	Out[5] = float((bHidesHair ? 0 : Look.Hair) + Look.Beard * 16 + Look.Horns * 256);
	Out[6] = Out[7] = 0.f;
}

void UMMOAppearanceSet::Apply(USkeletalMeshComponent& Mesh, const FMMOAppearance& Look, const FMMORace* Race, bool bHidesHair) const
{
	USkeletalMesh* Body = Bodies.IsValidIndex(Look.Body - 1) ? Bodies[Look.Body - 1].Mesh : nullptr;
	if (!Body) { return; }
	if (Mesh.GetSkeletalMeshAsset() != Body)
	{
		Mesh.EmptyOverrideMaterials(); // those of the body before
		Mesh.SetSkeletalMesh(Body, false);
	}

	const auto PartOf = [](const TArray<FMMOLookChoice>& List, int32 Index, const TCHAR* Prefix) { return List.IsValidIndex(Index) && !List[Index].Part.IsNone() ? FString(Prefix) + List[Index].Part.ToString() : FString(); };
	const FString Shown[] = { bHidesHair ? FString() : PartOf(Hairs, Look.Hair, TEXT("Hair_")), PartOf(Beards, Look.Beard, TEXT("Beard_")), PartOf(Horns, Look.Horns, TEXT("Horns_")) };
	const TArray<FSkeletalMaterial>& Slots = Body->GetMaterials();
	if (const FSkeletalMeshRenderData* Data = Body->GetResourceForRendering())
	{
		for (int32 Lod = 0; Lod < Data->LODRenderData.Num(); ++Lod)
		{
			const auto& Sections = Data->LODRenderData[Lod].RenderSections;
			for (int32 i = 0; i < Sections.Num(); ++i)
			{
				const FString Slot = Slots.IsValidIndex(Sections[i].MaterialIndex) ? Slots[Sections[i].MaterialIndex].MaterialSlotName.ToString() : FString();
				if (Slot.StartsWith(TEXT("Hair_")) || Slot.StartsWith(TEXT("Beard_")) || Slot.StartsWith(TEXT("Horns_")))
				{
					Mesh.ShowMaterialSection(Sections[i].MaterialIndex, i, Slot == Shown[0] || Slot == Shown[1] || Slot == Shown[2], Lod);
				}
			}
		}
	}

	Mesh.ClearMorphTargets();
	const auto Morph = [&Mesh](FName Name, float Weight) { if (!Name.IsNone() && Weight != 0.f) { Mesh.SetMorphTarget(Name, Weight, false); } };
	const auto Part = [](uint8 Step) { return float(Step) / FMMOAppearance::Steps; };
	Morph(Faces.IsValidIndex(Look.Face) ? Faces[Look.Face].Part : FName(), 1.f);
	Morph(TEXT("Heavy"), Part(Look.Build) * 2.f - 1.f + (Race ? Race->Stout : 0.f));
	Morph(TEXT("Strong"), Part(Look.Muscles));
	Morph(TEXT("Old"), Part(Look.Age));
	if (Race) { Morph(Race->Morph, 1.f); Morph(TEXT("Head"), Race->HeadSize - 1.f); }

	float Data[NumFloats];
	Pack(Look, Race, bHidesHair, Data);
	for (int32 i = 0; i < NumFloats; ++i) { Mesh.SetCustomPrimitiveDataFloat(UMMOInventoryComponent::FirstLookIndex + UMMOInventoryComponent::NumLookFloats + i, Data[i]); }
}
