// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Core/MMOTypes.h"
#include "MMOCharacterRigComponent.generated.h"

class USpringArmComponent;
class UCameraComponent;
class AMMOPlayerCharacter;

/**
 * Third- and first-person camera presentation for a player character.
 *
 * Client-side only: it moves a camera and hides a mesh, nothing else. The server never runs
 * this — there is no local view there and no gameplay decision depends on it.
 *
 * VR is deliberately NOT handled here. EMMOViewMode::VR is served by UMMOVRRigComponent in
 * MMOModuleVR, which MMOModule must never link against (that is what keeps OpenXR off the
 * dedicated server). See UMMOViewModeSubsystem.
 */
UCLASS(ClassGroup = (MMO), meta = (BlueprintSpawnableComponent))
class MMOMODULE_API UMMOCharacterRigComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UMMOCharacterRigComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Ignores VR — that mode belongs to the VR rig. Returns false if it did not apply. */
	UFUNCTION(BlueprintCallable, Category = "MMO|View")
	bool ApplyViewMode(EMMOViewMode NewMode);

	UFUNCTION(BlueprintPure, Category = "MMO|View")
	EMMOViewMode GetViewMode() const { return CurrentMode; }

	/** Third <-> first person. Does nothing while the VR rig owns the view. */
	UFUNCTION(BlueprintCallable, Category = "MMO|View")
	void ToggleFlatViewMode();

	/** Mouse wheel / right stick. Only meaningful in third person. */
	UFUNCTION(BlueprintCallable, Category = "MMO|View")
	void AddCameraDistance(float Delta);
	/** Notches of the wheel; positive goes closer. */
	void ZoomCamera(float Notches);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|View")
	float ThirdPersonDistance = 750.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|View")
	float MinThirdPersonDistance = 150.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|View")
	float MaxThirdPersonDistance = 2200.f;

	/** One notch of the wheel changes the distance by this share, so that the steps grow with it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|View", meta = (ClampMin = "0.02", ClampMax = "0.5"))
	float ZoomStep = 0.12f;

	/** Socket the first-person camera snaps to. Empty falls back to a capsule-relative offset. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|View")
	FName FirstPersonSocket = TEXT("head");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "MMO|View")
	FVector FirstPersonOffset = FVector(0.f, 0.f, 64.f);

	/** On a mount the camera stands back farther. */
	void SetExtraDistance(float Distance);

private:
	float ExtraDistance = 0.f, WantedExtraDistance = 0.f;

	void ApplyThirdPerson();
	void ApplyFirstPerson();

	UPROPERTY() TObjectPtr<AMMOPlayerCharacter> OwnerCharacter;
	UPROPERTY() TObjectPtr<USpringArmComponent> SpringArm;
	UPROPERTY() TObjectPtr<UCameraComponent> Camera;

	EMMOViewMode CurrentMode = EMMOViewMode::ThirdPerson;
};
