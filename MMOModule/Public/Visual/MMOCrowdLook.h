// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MMOCrowdLook.generated.h"

class UStaticMesh;

/**
 * The cheap double of a skeletal character: a static mesh whose material plays baked vertex animation
 * (AnimToTexture, auto play). Frame ranges are first and last frame in the baked texture.
 *
 * Per-instance custom data: 0-3 time offset, play rate, first and last frame; 4-11 the equipment look, in the
 * same slots the skeletal mesh uses as custom primitive data. One material therefore dresses both.
 */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOCrowdLook : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	TObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	FIntPoint Idle = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	FIntPoint Walk = FIntPoint::ZeroValue;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	FIntPoint Run = FIntPoint::ZeroValue;

	/** On a mount. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	FIntPoint Sit = FIntPoint::ZeroValue;

	/** One blow. Empty: idle is shown. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	FIntPoint Attack = FIntPoint::ZeroValue;

	/** Played once; the last frame stays until the body is gone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	FIntPoint Death = FIntPoint::ZeroValue;

	/** Frames per second the texture was baked with. */
	static constexpr float SampleRate = 30.f;

	/** Off where the skeletal original casts none either. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	bool bCastShadow = true;

	/** Above this speed the run is shown instead of the walk. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Crowd")
	float RunAbove = 500.f;
};
