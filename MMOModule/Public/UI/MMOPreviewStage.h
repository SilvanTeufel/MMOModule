// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MMOPreviewStage.generated.h"

class AMMOPlayerCharacter;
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
	void Turn(float Degrees) { Yaw += Degrees; }

	UTextureRenderTarget2D* GetPicture() const { return Picture; }
	USkeletalMeshComponent* GetBody() const { return Body; }
	int32 GetNumPieces() const { return Pieces.Num(); }

private:
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<USkeletalMeshComponent> Body;
	UPROPERTY(VisibleAnywhere, Category = "MMO") TObjectPtr<USceneCaptureComponent2D> Camera;
	UPROPERTY(Transient) TObjectPtr<UTextureRenderTarget2D> Picture;
	UPROPERTY(Transient) TArray<TObjectPtr<USceneComponent>> Pieces;
	TArray<FName> Worn;
	float Yaw = 18.f;
	double LastPicture = 0.0;
};
