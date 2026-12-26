// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "CoreMinimal.h"
#include "MMOLook.generated.h"

/** How much the picture looks like a drawn one. */
UENUM(BlueprintType)
enum class EMMOLook : uint8
{
	Natural,
	/** Steps in the light and stronger colours, thin lines. */
	Soft,
	/** Clear steps, painted surfaces, ink lines. */
	Anime,
	Count UMETA(Hidden)
};

/**
 * Draws the world like an anime: light in steps, painted surfaces, ink around shapes. A post process material does it
 * (UMMOModuleSettings::AnimeMaterial), so the interface and all assets stay as they are. The interface of the local player
 * creates it. The choice belongs to this computer (GameUserSettings.ini). In a headset it stays off: it would cost its time
 * twice, and lines that differ between the eyes are unpleasant.
 */
UCLASS()
class MMOMODULE_API UMMOLookComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOLookComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** The chosen look. Without a choice it is Anime. */
	static EMMOLook Get();
	static void Set(EMMOLook Look);
	static void Next();
	static FText GetLabel();

	/** Whether the material is on the screen right now. */
	bool IsShown() const { return Shown != EMMOLook::Natural; }

private:
	void Refresh();

	UPROPERTY(Transient) TObjectPtr<class APostProcessVolume> Process;
	UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> Material;
	EMMOLook Shown = EMMOLook::Natural;
};
