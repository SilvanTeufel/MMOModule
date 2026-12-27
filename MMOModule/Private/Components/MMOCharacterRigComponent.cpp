// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Components/MMOCharacterRigComponent.h"
#include "Characters/MMOPlayerCharacter.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "MMOLog.h"

UMMOCharacterRigComponent::UMMOCharacterRigComponent()
{
	PrimaryComponentTick.bCanEverTick = true; // only while the distance changes by itself
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UMMOCharacterRigComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ExtraDistance = FMath::FInterpTo(ExtraDistance, WantedExtraDistance, DeltaTime, 3.5f);
	if (FMath::IsNearlyEqual(ExtraDistance, WantedExtraDistance, 1.f))
	{
		ExtraDistance = WantedExtraDistance;
		SetComponentTickEnabled(false);
	}
	AddCameraDistance(0.f);
}

void UMMOCharacterRigComponent::BeginPlay()
{
	Super::BeginPlay();

	OwnerCharacter = Cast<AMMOPlayerCharacter>(GetOwner());
	if (!OwnerCharacter)
	{
		UE_LOG(LogMMO, Warning, TEXT("%s is not on an AMMOPlayerCharacter; rig disabled."), *GetName());
		return;
	}

	// Presentation only. A dedicated server has no local view, and a remote client's rig would
	// be moving a camera nobody looks through.
	if (!OwnerCharacter->IsLocallyControlled())
	{
		return;
	}

	SpringArm = OwnerCharacter->GetSpringArm();
	Camera = OwnerCharacter->GetCamera();

	ApplyViewMode(CurrentMode);
}

bool UMMOCharacterRigComponent::ApplyViewMode(EMMOViewMode NewMode)
{
	if (!SpringArm || !Camera)
	{
		return false;
	}

	switch (NewMode)
	{
	case EMMOViewMode::ThirdPerson:
		CurrentMode = NewMode;
		ApplyThirdPerson();
		return true;

	case EMMOViewMode::FirstPerson:
		CurrentMode = NewMode;
		ApplyFirstPerson();
		return true;

	case EMMOViewMode::VR:
		// Not ours. UMMOVRRigComponent in MMOModuleVR owns this mode; this component cannot
		// even name that class without breaking the server's OpenXR exclusion.
		return false;

	default:
		return false;
	}
}

void UMMOCharacterRigComponent::ApplyThirdPerson()
{
	SpringArm->TargetArmLength = ThirdPersonDistance + ExtraDistance;
	SpringArm->bUsePawnControlRotation = true;
	SpringArm->bDoCollisionTest = true;
	SpringArm->AttachToComponent(OwnerCharacter->GetCapsuleComponent(),
		FAttachmentTransformRules::SnapToTargetNotIncludingScale);
	SpringArm->SetRelativeLocation(FVector(0.f, 0.f, OwnerCharacter->ScaleHeight(60.f)));

	if (USkeletalMeshComponent* Mesh = OwnerCharacter->GetMesh())
	{
		Mesh->SetOwnerNoSee(false);
	}
}

void UMMOCharacterRigComponent::ApplyFirstPerson()
{
	SpringArm->TargetArmLength = 0.f;
	SpringArm->bUsePawnControlRotation = true;
	// At arm length 0 the collision probe has nothing to solve and only causes jitter against
	// the owner's own capsule.
	SpringArm->bDoCollisionTest = false;

	USkeletalMeshComponent* Mesh = OwnerCharacter->GetMesh();
	if (Mesh && !FirstPersonSocket.IsNone() && Mesh->DoesSocketExist(FirstPersonSocket))
	{
		SpringArm->AttachToComponent(Mesh,
			FAttachmentTransformRules::SnapToTargetNotIncludingScale, FirstPersonSocket);
		SpringArm->SetRelativeLocation(FVector::ZeroVector);
	}
	else
	{
		// No head socket on this skeleton — fall back to a capsule-relative eye height rather
		// than attaching to a socket that does not exist and silently sitting at the feet.
		SpringArm->AttachToComponent(OwnerCharacter->GetCapsuleComponent(),
			FAttachmentTransformRules::SnapToTargetNotIncludingScale);
		SpringArm->SetRelativeLocation(FirstPersonOffset);
	}

	if (Mesh)
	{
		Mesh->SetOwnerNoSee(true);
	}
}

void UMMOCharacterRigComponent::ToggleFlatViewMode()
{
	if (CurrentMode == EMMOViewMode::VR)
	{
		return;
	}

	ApplyViewMode(CurrentMode == EMMOViewMode::ThirdPerson
		? EMMOViewMode::FirstPerson
		: EMMOViewMode::ThirdPerson);

	if (OwnerCharacter)
	{
		OwnerCharacter->SetViewMode(CurrentMode);
	}
}

void UMMOCharacterRigComponent::AddCameraDistance(float Delta)
{
	if (CurrentMode != EMMOViewMode::ThirdPerson || !SpringArm)
	{
		return;
	}

	ThirdPersonDistance = FMath::Clamp(ThirdPersonDistance + Delta,
		MinThirdPersonDistance, MaxThirdPersonDistance);
	SpringArm->TargetArmLength = ThirdPersonDistance + ExtraDistance;
}

void UMMOCharacterRigComponent::ZoomCamera(float Notches)
{
	AddCameraDistance(ThirdPersonDistance * (FMath::Pow(1.f + ZoomStep, -Notches) - 1.f));
}

void UMMOCharacterRigComponent::SetExtraDistance(float Distance)
{
	WantedExtraDistance = Distance;
	SetComponentTickEnabled(true);
}
