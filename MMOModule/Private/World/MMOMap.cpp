// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "World/MMOMap.h"
#include "Actors/MinimapActor.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "MMOLog.h"

AMMOMap::AMMOMap()
{
#if WITH_EDITORONLY_DATA
	bIsSpatiallyLoaded = false;
#endif
	if (!GetRootComponent())
	{
		SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
	}
	bReplicates = false; // it is in the level on every machine
}

const AMMOMap* AMMOMap::Get(const UWorld* World)
{
	TActorIterator<AMMOMap> It(World);
	return It ? *It : nullptr;
}

bool AMMOMap::Find(const UWorld* World, UTexture*& OutPicture, FBox2D& OutBounds)
{
	const AMMOMap* Map = Get(World);
	if (Map)
	{
		const FVector2D At(Map->GetActorLocation()), Half(Map->HalfSize);
		OutPicture = Map->Picture;
		OutBounds = FBox2D(At - Half, At + Half);
		if (OutPicture) { return true; }
	}
	for (TActorIterator<AMinimapActor> It(World); It; ++It)
	{
		if (!It->GetTopographyTexture()) { continue; }
		OutPicture = It->GetTopographyTexture();
		OutBounds = FBox2D(It->MinimapMinBounds, It->MinimapMaxBounds);
		return true;
	}
	return Map != nullptr; // bounds without a picture: the places are still worth showing
}

static FAutoConsoleCommandWithWorldAndArgs GMMOMapExport(TEXT("MMO.Map.Export"),
	TEXT("MMO.Map.Export [pixels] writes a picture of the level, seen by RTSUnitTemplate's minimap, to Saved/MMOMaps. The level needs an MMOMap actor, which says what it covers."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		const AMMOMap* Map = World ? AMMOMap::Get(World) : nullptr;
		if (!Map) { UE_LOG(LogMMO, Warning, TEXT("MMO.Map.Export: there is no MMOMap actor in this level.")); return; }
		const FVector2D At(Map->GetActorLocation()), Half(Map->HalfSize);
		// Its own minimap for the moment, so that the level does not need one.
		AMinimapActor* Eye = World->SpawnActorDeferred<AMinimapActor>(AMinimapActor::StaticClass(), FTransform(Map->GetActorLocation()));
		if (!Eye) { return; }
		Eye->SetReplicates(false);
		Eye->MinimapTexSize = FMath::Clamp(Args.Num() ? FCString::Atoi(*Args[0]) : 1024, 128, 4096);
		Eye->DelayTime = 3600.f; // captured below, when the bounds are known
		Eye->FinishSpawning(FTransform(Map->GetActorLocation()));
		Eye->SetMapBounds(At - Half, At + Half);
		Eye->CaptureMapTopography();
		const int32 Size = Eye->GetTopographyPixelSize();
		TArray<FColor> Pixels = Eye->GetTopographyPixels();
		Eye->Destroy();
		if (Size <= 0 || Pixels.Num() != Size * Size) { UE_LOG(LogMMO, Warning, TEXT("MMO.Map.Export: nothing was captured.")); return; }
		for (FColor& Pixel : Pixels) { Pixel.A = 255; }
		const FString File = FPaths::ProjectSavedDir() / TEXT("MMOMaps") / World->GetMapName().Replace(TEXT("UEDPIE_0_"), TEXT("")) + TEXT(".png");
		const bool bDone = FImageUtils::SaveImageByExtension(*File, FImageView(Pixels.GetData(), Size, Size));
		UE_LOG(LogMMO, Display, TEXT("MMO.Map.Export: %s %s (%d x %d)"), bDone ? TEXT("wrote") : TEXT("could not write"), *FPaths::ConvertRelativePathToFull(File), Size, Size);
	}));
