// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOPreviewStage.h"
#include "Animation/AnimSequence.h"
#include "Animation/MMOAnimInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassTypes.h"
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
	Body->bForceMipStreaming = true; // no player's view asks for sharp textures down here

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
	Light(TEXT("Key"), FVector(220.f, -170.f, 230.f), 34.f, FLinearColor(1.f, 0.94f, 0.86f));
	Light(TEXT("Fill"), FVector(230.f, 200.f, 110.f), 22.f, FLinearColor(0.86f, 0.92f, 1.f));
	Light(TEXT("Rim"), FVector(-190.f, 90.f, 230.f), 34.f, FLinearColor(0.72f, 0.82f, 1.f));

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

bool AMMOPreviewStage::Begin(const AMMOPlayerCharacter& Player)
{
	const double Now = GetWorld()->GetRealTimeSeconds();
	if (Now - LastPicture < 1.0 / 40.0) { return false; }
	LastPicture = Now;
	if (!Picture)
	{
		Picture = NewObject<UTextureRenderTarget2D>(this);
		Picture->InitCustomFormat(832, 1170, PF_FloatRGBA, true);
		Picture->ClearColor = FLinearColor(0.f, 0.f, 0.f, 1.f);
		Camera->TextureTarget = Picture;
		Camera->ShowOnlyActors = { this };
	}
	return Player.GetMesh() != nullptr;
}

void AMMOPreviewStage::Wear(const UMMOInventoryComponent& Gear, const TArray<FName>& Things)
{
	if (Worn == Things) { return; }
	for (USceneComponent* Piece : Pieces) { if (Piece) { Piece->DestroyComponent(); } }
	Pieces.Reset();
	Gear.DressIn(Things, *Body, Pieces);
	Worn = Things;
}

void AMMOPreviewStage::Aim(float Size, float Zoom)
{
	// The feet stay on the line; whoever is small does not become a dot.
	const float Whole = FMath::Lerp(1.f, Size, 0.6f), Near = FMath::SmoothStep(0.f, 1.f, Zoom);
	Camera->SetRelativeLocation(FVector(520.f, 0.f, FMath::Lerp(112.f * Whole, 160.f * Size, Near)));
	Camera->SetRelativeRotation(FRotator(FMath::Lerp(-2.f, 0.f, Near), 180.f, 0.f));
	Camera->FOVAngle = FMath::Lerp(18.f * Whole, 4.6f * Size, Near);
	Body->SetRelativeScale3D(FVector(Size));
	Body->SetRelativeRotation(FRotator(0.f, Yaw - 90.f, 0.f));
}

void AMMOPreviewStage::Show(const AMMOPlayerCharacter& Player)
{
	if (!Begin(Player)) { return; }
	const USkeletalMeshComponent* From = Player.GetMesh();
	const UMMOInventoryComponent* Gear = Player.GetInventory();
	UAnimSequence* Idle = Player.GetAnimSet() ? Player.GetAnimSet()->Idle : nullptr;
	const bool bHides = Gear && Gear->HidesHair();
	const UMMOAppearanceSet* Set = Player.GetAppearance().IsSet() ? UMMOAppearanceSet::Get() : nullptr;
	const bool bOther = Body->GetSkeletalMeshAsset() != From->GetSkeletalMeshAsset();
	if (bOther)
	{
		Body->EmptyOverrideMaterials();
		Body->SetSkeletalMesh(From->GetSkeletalMeshAsset());
	}
	if (Idle && (bOther || Playing != Idle)) { Body->PlayAnimation(Idle, true); Playing = Idle; }
	for (int32 i = 0; i < From->GetNumMaterials(); ++i) { Body->SetMaterial(i, From->GetMaterial(i)); }
	if (Set && (bOther || Person != Player.GetAppearance() || Folk != Player.GetRace() || bHairHidden != bHides))
	{
		Person = Player.GetAppearance();
		Folk = Player.GetRace();
		bHairHidden = bHides;
		Set->Apply(*Body, Person, Folk, bHides);
	}
	if (Gear)
	{
		float Look[UMMOInventoryComponent::NumLookFloats];
		Gear->GetLookData(Look);
		for (int32 i = 0; i < UE_ARRAY_COUNT(Look); ++i) { Body->SetCustomPrimitiveDataFloat(UMMOInventoryComponent::FirstLookIndex + i, Look[i]); }
		Wear(*Gear, Gear->GetEquippedIds());
	}
	Aim(1.f, 0.f);
	Camera->CaptureScene();
}

void AMMOPreviewStage::ShowPerson(const AMMOPlayerCharacter& Player, const FMMOAppearance& Look, const FMMORace* Race, const TArray<FName>& Things, float Zoom)
{
	const UMMOAppearanceSet* Set = UMMOAppearanceSet::Get();
	const UMMOInventoryComponent* Gear = Player.GetInventory();
	if (!Gear || !Begin(Player)) { return; }
	const bool bHides = Gear->HidesHair(Things);
	const USkeletalMesh* Before = Body->GetSkeletalMeshAsset();
	if (!Before || !Set) { Body->SetSkeletalMesh(Player.GetMesh()->GetSkeletalMeshAsset()); }
	if (Set && (Person != Look || Folk != Race || bHairHidden != bHides))
	{
		Person = Look;
		Folk = Race;
		bHairHidden = bHides;
		Set->Apply(*Body, Look, Race, bHides);
	}

	EMMOWeaponStyle Style = EMMOWeaponStyle::Unarmed;
	for (const FName Id : Things) { if (const FMMOItemDef Item = Gear->GetItemDef(Id); Item.IsValid() && Item.Slot == EMMOEquipSlot::Weapon) { Style = Item.WeaponStyle; } }
	if (const UMMOAnimSet* Anims = Player.GetAnimSet())
	{
		const TObjectPtr<UAnimSequence>* Ready = Style != EMMOWeaponStyle::Unarmed ? Anims->Ready.Find(Style) : nullptr;
		UAnimSequence* Wanted = Ready && *Ready ? Ready->Get() : Anims->Idle.Get();
		if (Wanted && (Playing != Wanted || Before != Body->GetSkeletalMeshAsset())) { Body->PlayAnimation(Wanted, true); Playing = Wanted; }
	}
	float Painted[UMMOInventoryComponent::NumLookFloats];
	Gear->GetLookDataOf(Things, Painted);
	for (int32 i = 0; i < UE_ARRAY_COUNT(Painted); ++i) { Body->SetCustomPrimitiveDataFloat(UMMOInventoryComponent::FirstLookIndex + i, Painted[i]); }
	Wear(*Gear, Things);
	Aim((Race ? Race->Scale : 1.f) * (Set ? Set->HeightOf(Look) : 1.f), Zoom);
	Camera->CaptureScene();
}
