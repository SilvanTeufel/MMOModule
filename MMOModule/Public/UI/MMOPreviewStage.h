// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Characters/MMOAppearance.h"
#include "GameFramework/Actor.h"
#include "MMOPreviewStage.generated.h"

class AMMOPlayerCharacter;
class UMMOInventoryComponent;
class USceneCaptureComponent2D;
class USkeletalMeshComponent;
class UTextureRenderTarget2D;

/**
 * A figure that wears what the player wears, photographed into a texture for the inventory window. Local to the client,
 * far below the world, with its own light. It takes pictures only while somebody asks for them.
 */
UCLASS(NotPlaceable, Transient)
class MMOMODULE_API AMMOPreviewStage : public AActor
{
	GENERATED_BODY()

public:
	AMMOPreviewStage();

	/** Dress like Player and take a picture. */
	void Show(const AMMOPlayerCharacter& Player);
	/** Somebody who does not exist yet, in these things. Zoom: 0 the whole figure, 1 the face. The items come from Player. */
	void ShowPerson(const AMMOPlayerCharacter& Player, const struct FMMOAppearance& Look, const struct FMMORace* Race, const TArray<FName>& Things, float Zoom);
	void Turn(float Degrees) { Yaw += Degrees; }

	UTextureRenderTarget2D* GetPicture() const { return Picture; }
	USkeletalMeshComponent* GetBody() const { return Body; }
	int32 GetNumPieces() const { return Pieces.Num(); }

private:
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<USceneCaptureComponent2D> Camera;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Picture;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> Pieces;
	/** False: there has just been a picture. */
	bool Begin(const AMMOPlayerCharacter& Player);
	void Wear(const UMMOInventoryComponent& Gear, const TArray<FName>& Things);
	void Aim(float Size, float Zoom);
	TArray<FName> Worn;
	/** What has been put on last, to do it only once. */
	FMMOAppearance Person;
	const FMMORace* Folk = nullptr;
	bool bHairHidden = false;
	UPROPERTY(Transient) TObjectPtr<class UAnimSequence> Playing;
	float Yaw = -14.f;
	double LastPicture = 0.0;
};
