// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOPreviewStage.h"
#include "Animation/AnimSequence.h"
#include "Animation/MMOAnimInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/PointLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Inventory/MMOInventoryComponent.h"

AMMOPreviewStage::AMMOPreviewStage()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));

	Body = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(RootComponent);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;
	Body->SetCastShadow(true);

	auto Light = [this](const TCHAR* Name, const FVector& At, float Intensity, const FLinearColor& Color)
	{
		UPointLightComponent* Made = CreateDefaultSubobject<UPointLightComponent>(Name);
		Made->SetupAttachment(RootComponent);
		Made->SetRelativeLocation(At);
		Made->SetIntensityUnits(ELightUnits::Candelas);
		Made->SetIntensity(Intensity);
		Made->SetLightColor(Color);
		Made->SetAttenuationRadius(900.f);
		Made->SetCastShadows(false);
	};
	Light(TEXT("Key"), FVector(220.f, -170.f, 230.f), 30.f, FLinearColor(1.f, 0.93f, 0.82f));
	Light(TEXT("Fill"), FVector(230.f, 200.f, 110.f), 12.f, FLinearColor(0.65f, 0.78f, 1.f));
	Light(TEXT("Rim"), FVector(-190.f, 90.f, 230.f), 40.f, FLinearColor(0.55f, 0.7f, 1.f));

	Camera = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Camera"));
	Camera->SetupAttachment(RootComponent);
	Camera->SetRelativeLocationAndRotation(FVector(520.f, 0.f, 112.f), FRotator(-2.f, 180.f, 0.f));
	Camera->FOVAngle = 18.f;
	Camera->bCaptureEveryFrame = false;
	Camera->bCaptureOnMovement = false;
	Camera->bAlwaysPersistRenderingState = true;
	Camera->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Camera->CaptureSource = ESceneCaptureSource::SCS_SceneColorHDR; // the only one with a usable alpha
	Camera->ShowFlags.SetAtmosphere(false);
	Camera->ShowFlags.SetFog(false);
	Camera->ShowFlags.SetVolumetricFog(false);
	Camera->ShowFlags.SetCloud(false);
	Camera->ShowFlags.SetMotionBlur(false);
	Camera->ShowFlags.SetLumenGlobalIllumination(false);
	Camera->ShowFlags.SetLumenReflections(false);
	Camera->ShowFlags.SetEyeAdaptation(false);
}

void AMMOPreviewStage::Show(const AMMOPlayerCharacter& Player)
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now - LastPicture < 1.0 / 40.0) { return; }
	LastPicture = Now;

	if (!Picture)
	{
		Picture = NewObject<UTextureRenderTarget2D>(this);
		Picture->InitCustomFormat(640, 900, PF_FloatRGBA, true);
		Picture->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
		Camera->TextureTarget = Picture;
		Camera->ShowOnlyActors = { this };
	}
	const USkeletalMeshComponent* From = Player.GetMesh();
	const UMMOInventoryComponent* Gear = Player.GetInventory();
	if (From && Body->GetSkeletalMeshAsset() != From->GetSkeletalMeshAsset())
	{
		Body->SetSkeletalMesh(From->GetSkeletalMeshAsset());
		if (Player.GetAnimSet() && Player.GetAnimSet()->Idle) { Body->PlayAnimation(Player.GetAnimSet()->Idle, true); }
	}
	if (From)
	{
		for (int32 i = 0; i < From->GetNumMaterials(); ++i) { Body->SetMaterial(i, From->GetMaterial(i)); }
	}
	if (Gear)
	{
		float Look[UMMOInventoryComponent::NumLookFloats];
		Gear->GetLookData(Look);
		for (int32 i = 0; i < UE_ARRAY_COUNT(Look); ++i) { Body->SetCustomPrimitiveDataFloat(UMMOInventoryComponent::FirstLookIndex + i, Look[i]); }
		if (Worn != Gear->GetEquippedIds())
		{
			for (USceneComponent* Piece : Pieces) { if (Piece) { Piece->DestroyComponent(); } }
			Pieces.Reset();
			Gear->Dress(*Body, Pieces);
			Worn = Gear->GetEquippedIds();
		}
	}
	Body->SetRelativeRotation(FRotator(0.f, Yaw - 90.f, 0.f));
	Camera->CaptureScene();
}
