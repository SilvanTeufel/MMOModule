// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Visual/MMOEffects.h"
#include "Abilities/MMOGameplayAbility.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Engine.h"
#include "IXRTrackingSystem.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/DecalComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "Sound/SoundBase.h"
#include "Visual/MMOSoundSet.h"

namespace
{
	/** With hundreds of players around, what is far away or too much is left out. */
	constexpr double ViewDistance = 9000.0;
	constexpr int32 MaxLive = 260;

	void KeepClean(AActor* Actor)
	{
		// What is painted on the ground is not painted on whoever stands there.
		const ACharacter* Body = Cast<ACharacter>(Actor);
		USkeletalMeshComponent* Mesh = Body ? Body->GetMesh() : nullptr;
		if (Mesh && Mesh->bReceivesDecals) { Mesh->SetReceivesDecals(false); }
	}

	FVector FeetOf(const AActor& Actor)
	{
		return Actor.GetActorLocation() - FVector(0.0, 0.0, Actor.GetSimpleCollisionHalfHeight());
	}
}

UAnimMontage* UMMOAbilityVisual::Find(const TMap<EMMOWeaponStyle, TObjectPtr<UAnimMontage>>& Map, EMMOWeaponStyle Style)
{
	const TObjectPtr<UAnimMontage>* Found = Map.Find(Style);
	if (!Found || !*Found) { Found = Map.Find(EMMOWeaponStyle::Unarmed); }
	return Found ? Found->Get() : nullptr;
}

bool UMMOEffectSubsystem::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UMMOEffectSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UMMOEffectSubsystem, STATGROUP_Tickables);
}

bool UMMOEffectSubsystem::IsNear(const FVector& Location) const
{
	const UWorld* World = GetWorld();
	const APlayerController* PC = World && World->GetNetMode() != NM_DedicatedServer ? World->GetFirstPlayerController() : nullptr;
	if (!PC) { return false; }
	FVector View;
	FRotator Unused;
	PC->GetPlayerViewPoint(View, Unused);
	return FVector::DistSquared(View, Location) < FMath::Square(ViewDistance);
}

void UMMOEffectSubsystem::PlayCast(const UMMOAbilityVisual* Visual, AActor* Caster, float Seconds, FName Key)
{
	if (Visual && Caster && IsNear(Caster->GetActorLocation()))
	{
		Add(*Visual, EMMOEffectPhase::Cast, Caster, Caster->GetActorLocation(), Caster->GetActorRotation(), Seconds, 0.f, nullptr, Key);
	}
}

void UMMOEffectSubsystem::Warm(TConstArrayView<const UMMOAbilityVisual*> Visuals, AActor* Viewer)
{
	for (const UMMOAbilityVisual* Visual : Visuals)
	{
		if (!Visual || !Viewer) { continue; }
		for (const FMMOEffectLayer& Layer : Visual->Layers)
		{
			for (const bool bDecal : { false, true })
			{
				const UObject* Mesh = bDecal ? nullptr : Layer.Mesh.Get();
				const UObject* Material = bDecal ? Layer.Decal.Get() : Layer.Material.Get();
				if (!Material || (!bDecal && !Mesh) || Warmed.Contains({ Mesh, Material })) { continue; }
				Warmed.Add({ Mesh, Material });
				FLive& Item = Live.AddDefaulted_GetRef();
				Item.Layer.Phase = EMMOEffectPhase::Cast;
				(bDecal ? Item.Layer.Decal : Item.Layer.Material) = bDecal ? Layer.Decal : Layer.Material;
				if (!bDecal) { Item.Layer.Mesh = Layer.Mesh; }
				Item.Layer.StartScale = Item.Layer.EndScale = FVector(0.01);
				Item.Anchor = Viewer;
				Item.Fixed = Viewer->GetActorLocation();
				Item.Start = GetWorld()->GetTimeSeconds() + 0.02 * Warmed.Num(); // not all in one frame
				Item.Seconds = 2.f;
				Item.Radius = 1.f;
				Item.Key = TEXT("Warm");
			}
		}
	}
}

void UMMOEffectSubsystem::ProlongCast(const AActor* Caster, FName Key, float Seconds)
{
	const double Now = GetWorld()->GetTimeSeconds();
	for (FLive& Item : Live)
	{
		if (Item.Layer.Phase == EMMOEffectPhase::Cast && Item.Key == Key && Item.Anchor == Caster) { Item.Seconds = FMath::Max(0.02f, float(Now - Item.Start) + Seconds); }
	}
}

void UMMOEffectSubsystem::StopCast(const AActor* Caster, FName Key)
{
	for (int32 i = Live.Num() - 1; i >= 0; --i)
	{
		if (Live[i].Layer.Phase == EMMOEffectPhase::Cast && Live[i].Key == Key && Live[i].Anchor == Caster)
		{
			Hide(Live[i]);
			Live.RemoveAtSwap(i);
		}
	}
}

void UMMOEffectSubsystem::PlayRelease(const UMMOAbilityVisual* Visual, AActor* Caster, AActor* Target, const FVector& Location, float Delay, float FlightSeconds, float Radius,
	bool bWithRelease, bool bWithArea, bool bMissed)
{
	if (!Visual || !Caster || !(IsNear(Caster->GetActorLocation()) || IsNear(Location))) { return; }
	if (bWithRelease) { Add(*Visual, EMMOEffectPhase::Release, Caster, Caster->GetActorLocation(), Caster->GetActorRotation(), 0.f, Radius); }
	if (bMissed) { return; }

	TSharedPtr<FFlight> Flight = MakeShared<FFlight>();
	Flight->bBody = Target != nullptr;
	Flight->Visual = Visual;
	Flight->Caster = Caster;
	Flight->Target = Target;
	Flight->To = Location;
	Flight->Start = GetWorld()->GetTimeSeconds() + Delay;
	Flight->Seconds = FlightSeconds;
	if (Visual->FallSeconds > 0.f)
	{
		Flight->Seconds = FMath::Min(Visual->FallSeconds, Delay + FlightSeconds);
		Flight->Start = GetWorld()->GetTimeSeconds() + Delay + FlightSeconds - Flight->Seconds;
		const FVector Back = (Caster->GetActorLocation() - Location).GetSafeNormal2D();
		Flight->From = Location + FVector(0.0, 0.0, 2600.0) + (Back.IsZero() ? -Caster->GetActorForwardVector() : Back).RotateAngleAxis(55.0, FVector::UpVector) * 1500.0;
		Flight->bFromGiven = true;
	}
	Flight->Radius = Radius;
	Flight->bArea = bWithArea;
	Flights.Add(Flight);
}

void UMMOEffectSubsystem::PlayOnce(const UMMOAbilityVisual* Visual, AActor* Caster, const FLinearColor& Tint)
{
	if (!Visual || !Caster || !IsNear(Caster->GetActorLocation())) { return; }
	Add(*Visual, EMMOEffectPhase::Release, Caster, Caster->GetActorLocation(), Caster->GetActorRotation(), 0.f, 0.f, nullptr, NAME_None, Tint);
}

void UMMOEffectSubsystem::PlayShot(const UMMOAbilityVisual* Visual, AActor* Caster, AActor* Target, const FVector& From, const FVector& To, float Seconds, const FLinearColor& Tint)
{
	if (!Visual || !Caster || !(IsNear(From) || IsNear(To))) { return; }
	TSharedPtr<FFlight> Flight = MakeShared<FFlight>();
	Flight->Visual = Visual;
	Flight->Caster = Caster;
	Flight->Target = Target;
	Flight->bBody = Target != nullptr;
	Flight->From = From;
	Flight->bFromGiven = true;
	Flight->To = To;
	Flight->Start = GetWorld()->GetTimeSeconds();
	Flight->Seconds = Seconds;
	Flight->Tint = Tint;
	Flights.Add(Flight);
}

void UMMOEffectSubsystem::Add(const UMMOAbilityVisual& Visual, EMMOEffectPhase Phase, AActor* Anchor, const FVector& Location, const FRotator& Facing,
	float Seconds, float Radius, const TSharedPtr<FFlight>& Flight, FName Key, const FLinearColor& Tint, int32 Bodies)
{
	KeepClean(Anchor);
	const AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(Anchor);
	const float Body = Player ? Player->GetBodyScale() : 1.f;
	for (const FMMOEffectLayer& Layer : Visual.Layers)
	{
		if (Layer.Phase != Phase || Live.Num() >= MaxLive || (Bodies > 0 && !Layer.bNeedsBody) || (Bodies < 0 && Layer.bNeedsBody)) { continue; }
		++Started[int32(Phase)];
		NumBodies += Layer.bNeedsBody;
		if (Layer.Scatter > 0) { AddScattered(Layer, Anchor, Anchor && Phase != EMMOEffectPhase::Area ? FeetOf(*Anchor) : Location, Seconds, Radius, Key, Tint); continue; }
		FLive& Item = Live.AddDefaulted_GetRef();
		Item.Layer = Layer;
		if (Tint.A > 0.f) { Item.Layer.Color = Tint * Layer.Color.GetMax(); }
		Item.Anchor = Anchor;
		Item.Flight = Flight;
		Item.Fixed = Location;
		Item.Facing = Facing;
		Item.Start = GetWorld()->GetTimeSeconds() + Layer.Delay;
		Item.Seconds = FMath::Max(0.02f, Seconds > 0.f ? Seconds - Layer.Delay : Layer.Duration);
		Item.Radius = Layer.bAbilityRadius && Radius > 0.f ? Radius : Layer.DecalRadius;
		Item.Key = Key;
		if (Body != 1.f && Layer.Mesh && Layer.EndScale.GetMax() < 4.0)
		{
			// Drawn for a human. What goes far beyond the body keeps its size.
			const float Size = FMath::Max(0.5f, Body);
			Item.Layer.StartScale *= Size;
			Item.Layer.EndScale *= Size;
			if (Layer.Socket.IsNone()) { Item.Layer.Offset = FVector(Layer.Offset.X * Size, Layer.Offset.Y * Size, Player->ScaleHeight(Layer.Offset.Z)); }
		}
		if (Layer.bRandomTurn) { Item.Layer.Rotation.Yaw += FMath::FRandRange(0.f, 360.f); }
		if (Layer.bAbilityRadius && Radius > 0.f && Layer.Mesh)
		{
			Item.Layer.StartScale *= Radius / 50.f;
			Item.Layer.EndScale *= Radius / 50.f;
		}
	}
}

void UMMOEffectSubsystem::AddScattered(const FMMOEffectLayer& Layer, AActor* Anchor, const FVector& Center, float Seconds, float Radius, FName Key, const FLinearColor& Tint)
{
	const float Body = Anchor ? FMath::Max(20.f, Anchor->GetSimpleCollisionRadius()) : 0.f;
	const float Reach = Layer.bAbilityRadius && Radius > 0.f ? Radius : Body > 0.f ? Body * 1.55f : Layer.DecalRadius;
	const float Size = Layer.bAbilityRadius || Body <= 0.f ? 1.f : FMath::Clamp(Body / 36.f, 0.6f, 3.f); // big ones need more ice
	const float Turn = FMath::FRandRange(0.f, 360.f);
	for (int32 i = 0; i < Layer.Scatter && Live.Num() < MaxLive; ++i)
	{
		// The golden angle spreads them evenly without any pattern to be seen.
		const float Part = FMath::Lerp(Layer.ScatterInner, 1.f, FMath::Sqrt((i + 0.5f) / Layer.Scatter)) * FMath::FRandRange(0.92f, 1.06f);
		const float Yaw = Turn + 137.508f * i + FMath::FRandRange(-9.f, 9.f);
		FVector At = Center + FRotator(0.f, Yaw, 0.f).Vector() * Part * Reach;
		FHitResult Ground;
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MMOScatter), false, Anchor);
		if (!GetWorld()->LineTraceSingleByObjectType(Ground, At + FVector(0.0, 0.0, 160.0), At - FVector(0.0, 0.0, 260.0), FCollisionObjectQueryParams(ECC_WorldStatic), Params)) { continue; } // over an abyss
		At = Ground.ImpactPoint;
		FLive& Item = Live.AddDefaulted_GetRef();
		Item.Layer = Layer;
		if (Tint.A > 0.f) { Item.Layer.Color = Tint * Layer.Color.GetMax(); }
		Item.Anchor = Anchor;
		Item.Fixed = At + FVector(0.0, 0.0, Layer.Offset.Z);
		Item.Layer.Offset = FVector::ZeroVector;
		Item.Facing = FRotator(0.f, Yaw, 0.f);
		Item.Layer.Rotation = FRotator(-FMath::FRandRange(4.f, 16.f) - 20.f * Part, FMath::FRandRange(-20.f, 20.f), FMath::FRandRange(-9.f, 9.f)) + Layer.Rotation;
		const float Grow = Size * FMath::Lerp(0.62f, 1.08f, Part) * FMath::FRandRange(0.7f, 1.3f);
		Item.Layer.StartScale *= Grow;
		Item.Layer.EndScale *= FVector(Grow, Grow, Grow * FMath::FRandRange(0.85f, 1.25f));
		const float Later = Layer.bAbilityRadius ? Part * Reach / 2600.f : FMath::FRandRange(0.f, 0.12f);
		Item.Start = GetWorld()->GetTimeSeconds() + Layer.Delay + Later;
		Item.Seconds = FMath::Max(0.2f, (Seconds > 0.f ? Seconds : Layer.Duration) - Layer.Delay - Later);
		Item.Key = Key;
	}
}

void UMMOEffectSubsystem::AddBodies(const FFlight& Flight, const FRotator& Facing)
{
	const AActor* Caster = Flight.Caster.Get();
	if (!Caster || !Flight.Visual->Layers.ContainsByPredicate([](const FMMOEffectLayer& Layer) { return Layer.bNeedsBody; })) { return; }
	TArray<AActor*> Hits;
	UMMOGameplayAbility::GatherHostilesInRadius(this, Caster, Flight.To, Flight.Radius, Hits);
	for (int32 i = 0; i < FMath::Min(6, Hits.Num()); ++i)
	{
		Add(*Flight.Visual, EMMOEffectPhase::Impact, Hits[i], Hits[i]->GetActorLocation(), Facing, 0.f, 0.f, nullptr, NAME_None, Flight.Tint, 1);
		Add(*Flight.Visual, EMMOEffectPhase::Area, nullptr, FeetOf(*Hits[i]), Facing, 0.f, 0.f, nullptr, NAME_None, Flight.Tint, 1);
	}
}

UMaterialInstanceDynamic* UMMOEffectSubsystem::TakeMaterial(UMaterialInterface* Parent)
{
	for (int32 i = FreeMaterials.Num() - 1; i >= 0; --i)
	{
		if (FreeMaterials[i] && FreeMaterials[i]->Parent == Parent)
		{
			UMaterialInstanceDynamic* Found = FreeMaterials[i];
			FreeMaterials.RemoveAtSwap(i);
			return Found;
		}
	}
	return UMaterialInstanceDynamic::Create(Parent, this);
}

void UMMOEffectSubsystem::Show(FLive& Item)
{
	Item.bShown = true;
	const FMMOEffectLayer& Layer = Item.Layer;
	if (!Holder)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		Holder = GetWorld()->SpawnActor<AActor>(Params);
		USceneComponent* Root = NewObject<USceneComponent>(Holder);
		Holder->SetRootComponent(Root);
		Root->RegisterComponent();
	}
	auto Take = [this](auto& Free, auto Setup)
	{
		using T = std::remove_pointer_t<decltype(ToRawPtr(Free[0]))>;
		while (Free.Num())
		{
			if (T* Old = Free.Pop(EAllowShrinking::No); IsValid(Old)) { return Old; }
		}
		T* Made = NewObject<T>(Holder);
		Setup(*Made);
		Made->SetupAttachment(Holder->GetRootComponent());
		Made->RegisterComponent();
		return Made;
	};
	auto Paint = [this, &Item](UMaterialInterface* Parent)
	{
		UMaterialInstanceDynamic* Material = TakeMaterial(Parent);
		Material->SetVectorParameterValue(TEXT("Color"), Item.Layer.Color);
		Item.Materials.Add(Material);
		return Material;
	};

	if (Layer.Mesh)
	{
		UStaticMeshComponent* Mesh = Take(FreeMeshes, [](UStaticMeshComponent& C)
		{
			C.SetMobility(EComponentMobility::Movable);
			C.SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C.SetCanEverAffectNavigation(false);
			C.SetCastShadow(false);
			C.SetReceivesDecals(false);
		});
		Mesh->EmptyOverrideMaterials();
		Mesh->SetStaticMesh(Layer.Mesh);
		if (Layer.Material)
		{
			UMaterialInstanceDynamic* Material = Paint(Layer.Material);
			for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i) { Mesh->SetMaterial(i, Material); }
		}
		Item.Mesh = Mesh;
	}
	if (Layer.Decal)
	{
		UDecalComponent* Decal = Take(FreeDecals, [](UDecalComponent& C) { C.SetMobility(EComponentMobility::Movable); C.FadeScreenSize = 0.002f; });
		Decal->DecalSize = FVector(160.0, Item.Radius, Item.Radius);
		Decal->SetDecalMaterial(Paint(Layer.Decal));
		Item.Decal = Decal;
	}
	if (Layer.LightIntensity > 0.f)
	{
		UPointLightComponent* Light = Take(FreeLights, [](UPointLightComponent& C) { C.SetMobility(EComponentMobility::Movable); C.SetCastShadows(false); });
		// The glow of a fire is no coloured lamp: paler than the flames, and without a shine on the floor, which would show as a hard disc.
		const FLinearColor Glow = Layer.Color.GetClamped();
		Light->SetLightColor(FMath::Lerp(Glow, FLinearColor(1.f, 0.9f, 0.8f) * Glow.GetMax(), 0.4f));
		Light->SetSpecularScale(0.f);
		Light->SetSourceRadius(30.f);
		Light->SetAttenuationRadius(Layer.LightRadius);
		Item.Light = Light;
	}
	Place(Item, 0.f);
	if (Item.Mesh.IsValid()) { Item.Mesh->SetVisibility(true); }
	if (Item.Decal.IsValid()) { Item.Decal->SetVisibility(true); }
	if (Item.Light.IsValid()) { Item.Light->SetVisibility(true); }

	const FTransform At = Item.Mesh.IsValid() ? Item.Mesh->GetComponentTransform() : FTransform(Item.Facing, Item.Fixed);
	if (Layer.Niagara)
	{
		UNiagaraComponent* Niagara = UNiagaraFunctionLibrary::SpawnSystemAtLocation(GetWorld(), Layer.Niagara, At.GetLocation(), Item.Facing + Layer.Rotation,
			Layer.StartScale, true, true, ENCPoolMethod::ManualRelease);
		if (Niagara)
		{
			Niagara->SetVariableLinearColor(TEXT("User.Color"), Layer.Color);
			Item.Niagara = Niagara;
		}
	}
	if (Layer.Shake > 0.f) { UMMOCameraShake::Hit(*GetWorld(), At.GetLocation(), Layer.Shake); }
	if (Layer.Sound)
	{
		float Pitch = 1.f;
		USoundBase* Heard = UMMOSoundSet::Pick(Layer.Sound, &Pitch);
		UGameplayStatics::PlaySoundAtLocation(this, Heard, At.GetLocation(), 1.f, Pitch);
	}
}

void UMMOEffectSubsystem::Hide(FLive& Item)
{
	if (Item.Mesh.IsValid()) { Item.Mesh->SetVisibility(false); FreeMeshes.Add(Item.Mesh.Get()); }
	if (Item.Decal.IsValid()) { Item.Decal->SetVisibility(false); FreeDecals.Add(Item.Decal.Get()); }
	if (Item.Light.IsValid()) { Item.Light->SetVisibility(false); FreeLights.Add(Item.Light.Get()); }
	if (Item.Niagara.IsValid())
	{
		// What is already in the air may still burn out.
		Item.Niagara->ReleaseToPool();
	}
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Material : Item.Materials)
	{
		if (Material.IsValid()) { FreeMaterials.Add(Material.Get()); }
	}
}

void UMMOEffectSubsystem::Place(FLive& Item, float Age)
{
	const FMMOEffectLayer& Layer = Item.Layer;
	const float Alive = Age * Item.Seconds;
	if (Layer.Phase == EMMOEffectPhase::Cast && Item.Seconds > 4.f)
	{
		// What stays for long comes and goes within a second, and does not change in between.
		Age = FMath::Min(0.5f * FMath::Min(1.f, Alive), 1.f) + 0.5f * (1.f - FMath::Clamp(Item.Seconds - Alive, 0.f, 1.f));
	}
	if (Layer.Scatter == 0 && (Layer.bFollow || Alive <= 0.f))
	{
		if (Item.Flight)
		{
			Item.Fixed = Item.Flight->At;
			Item.Facing = Item.Flight->Facing;
		}
		else if (const AActor* Anchor = Item.Anchor.Get())
		{
			Item.Facing = FRotator(0.f, Anchor->GetActorRotation().Yaw, 0.f);
			const ACharacter* Body = Cast<ACharacter>(Anchor);
			const USkeletalMeshComponent* Mesh = Body ? Body->GetMesh() : nullptr;
			if (Layer.Phase == EMMOEffectPhase::Area) {} // stays on the ground where it hit
			else if (Mesh && !Layer.Socket.IsNone() && Mesh->DoesSocketExist(Layer.Socket)) { Item.Fixed = Mesh->GetSocketLocation(Layer.Socket); }
			else { Item.Fixed = Layer.Decal && !Layer.Mesh ? FeetOf(*Anchor) : Anchor->GetActorLocation(); }
		}
	}
	const FVector Location = Item.Fixed + Item.Facing.RotateVector(Layer.Offset);
	const FQuat Rotation = Item.Facing.Quaternion() * (Layer.Rotation + Layer.Spin * Alive).Quaternion();
	// Fast at first, like everything that bursts.
	float Grown = 1.f - FMath::Square(1.f - Age), Sunk = 0.f;
	if (Layer.Scatter > 0)
	{
		// Up within a blink, a little too far, and at the end back into the ground.
		const float Up = FMath::Clamp(Alive / 0.17f, 0.f, 1.f);
		Grown = 1.f - FMath::Cube(1.f - Up) + 0.12f * FMath::Sin(Up * UE_PI);
		Sunk = FMath::Square(1.f - FMath::Clamp((Item.Seconds - Alive) / 0.7f, 0.f, 1.f));
	}
	if (Item.Mesh.IsValid())
	{
		FVector Scale = FMath::Lerp(Layer.StartScale, Layer.EndScale, Grown);
		Scale *= FVector(1.f - 0.45f * Sunk, 1.f - 0.45f * Sunk, 1.f - 0.97f * Sunk);
		Item.Mesh->SetWorldTransform(FTransform(Rotation, Location, Scale));
	}
	if (Item.Decal.IsValid())
	{
		Item.Decal->SetWorldTransform(FTransform(FRotator(-90.f, Item.Facing.Yaw + Layer.Rotation.Yaw + Layer.Spin.Yaw * Alive, 0.f), Location));
	}
	if (Item.Light.IsValid())
	{
		Item.Light->SetWorldLocation(Location);
		const bool bSteady = Layer.Phase == EMMOEffectPhase::Cast || Layer.Phase == EMMOEffectPhase::Flight;
		const float Flicker = 1.f + 0.14f * FMath::Sin(Alive * 41.f) * FMath::Sin(Alive * 17.f + 1.f);
		Item.Light->SetIntensity(Layer.LightIntensity * Flicker * (bSteady ? FMath::Min(1.f, Alive * 5.f) : FMath::Square(1.f - Age)));
	}
	if (Item.Niagara.IsValid()) { Item.Niagara->SetWorldLocationAndRotation(Location, Rotation); }
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Material : Item.Materials)
	{
		if (Material.IsValid()) { Material->SetScalarParameterValue(TEXT("Age"), Age); }
	}
}

static TAutoConsoleVariable<float> CVarCameraShake(TEXT("MMO.CameraShake"), 1.f, TEXT("How strongly impacts shake the camera. 0 turns it off."));

void UMMOCameraShake::Hit(const UWorld& World, const FVector& Location, float NewStrength)
{
	APlayerController* PC = World.GetFirstPlayerController();
	APlayerCameraManager* Camera = PC && PC->IsLocalController() ? PC->PlayerCameraManager.Get() : nullptr;
	if (!Camera || (GEngine->XRSystem.IsValid() && GEngine->XRSystem->IsHeadTrackingAllowed())) { return; }
	const APawn* Pawn = PC->GetPawn();
	const double Away = FVector::Dist(Pawn ? Pawn->GetActorLocation() : Camera->GetCameraLocation(), Location);
	const float Felt = NewStrength * CVarCameraShake.GetValueOnGameThread() * FMath::Square(1.f - FMath::Clamp(float(Away) / 2500.f, 0.f, 1.f));
	if (Felt < 0.2f) { return; }
	UMMOCameraShake* Shake = Cast<UMMOCameraShake>(Camera->FindCameraModifierByClass(StaticClass()));
	if (!Shake) { Shake = Cast<UMMOCameraShake>(Camera->AddNewCameraModifier(StaticClass())); }
	if (Shake) { Shake->Strength = FMath::Min(30.f, FMath::Max(Shake->Strength, Felt)); }
}

bool UMMOCameraShake::ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV)
{
	if (Strength < 0.05f) { Strength = 0.f; return false; }
	Time += DeltaTime;
	const FVector Off(0.0, FMath::PerlinNoise1D(Time * 17.f) * Strength, FMath::PerlinNoise1D(Time * 19.f + 50.f) * Strength);
	InOutPOV.Location += InOutPOV.Rotation.RotateVector(Off);
	InOutPOV.Rotation.Roll += FMath::PerlinNoise1D(Time * 13.f + 90.f) * Strength * 0.07f;
	InOutPOV.Rotation.Pitch += FMath::PerlinNoise1D(Time * 15.f + 130.f) * Strength * 0.05f;
	Strength *= FMath::Exp(-7.f * DeltaTime);
	return false;
}

void UMMOEffectSubsystem::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const double Now = GetWorld()->GetTimeSeconds();

	for (int32 i = Flights.Num() - 1; i >= 0; --i)
	{
		const TSharedPtr<FFlight> Flight = Flights[i];
		if (Now < Flight->Start) { continue; }
		AActor* Target = Flight->Target.Get();
		if (Target) { Flight->To = Target->GetActorLocation(); }
		if (!Flight->bLeft)
		{
			Flight->bLeft = true;
			const AActor* Caster = Flight->Caster.Get();
			const ACharacter* Body = Cast<ACharacter>(Caster);
			if (!Flight->bFromGiven)
			{
				Flight->From = Body && Body->GetMesh() && Body->GetMesh()->DoesSocketExist(Flight->Visual->MuzzleSocket)
					? Body->GetMesh()->GetSocketLocation(Flight->Visual->MuzzleSocket) : Caster ? Caster->GetActorLocation() : Flight->To;
			}
			Flight->At = Flight->From;
			Flight->Facing = (Flight->To - Flight->From).Rotation();
			if (Flight->Seconds > 0.f) { Add(*Flight->Visual, EMMOEffectPhase::Flight, nullptr, Flight->From, Flight->Facing, Flight->Seconds, 0.f, Flight, NAME_None, Flight->Tint); }
		}
		const float Alpha = Flight->Seconds > 0.f ? float(Now - Flight->Start) / Flight->Seconds : 1.f;
		if (Alpha < 1.f)
		{
			const FVector Before = Flight->At;
			Flight->At = FMath::Lerp(Flight->From, Flight->To, double(Alpha));
			Flight->At.Z += 4.0 * Alpha * (1.0 - Alpha) * Flight->Visual->Arc * FVector::Dist(Flight->From, Flight->To);
			if (FVector::DistSquared(Before, Flight->At) > 1.0) { Flight->Facing = (Flight->At - Before).Rotation(); }
			continue;
		}
		const FRotator Facing(0.f, (Flight->To - Flight->From).Rotation().Yaw, 0.f);
		Add(*Flight->Visual, EMMOEffectPhase::Impact, Target, Flight->To, Facing, 0.f, Flight->Radius, nullptr, NAME_None, Flight->Tint, Flight->bBody ? 0 : -1);
		FVector Ground = Target ? FeetOf(*Target) : Flight->To;
		FHitResult Floor;
		if (!Target && GetWorld()->LineTraceSingleByObjectType(Floor, Flight->To + FVector(0.0, 0.0, 20.0), Flight->To - FVector(0.0, 0.0, 220.0), FCollisionObjectQueryParams(ECC_WorldStatic)))
		{
			Ground = Floor.ImpactPoint; // abilities name the middle of a body, what lies on the ground belongs on it
		}
		if (Flight->bArea) { Add(*Flight->Visual, EMMOEffectPhase::Area, nullptr, Ground, Facing, 0.f, Flight->Radius, nullptr, NAME_None, Flight->Tint, Flight->bBody ? 0 : -1); }
		if (Flight->bArea && !Flight->bBody && Flight->Radius > 0.f) { AddBodies(*Flight, Facing); }
		Flights.RemoveAtSwap(i);
	}

	for (int32 i = Live.Num() - 1; i >= 0; --i)
	{
		FLive& Item = Live[i];
		if (Now < Item.Start) { continue; }
		const float Age = float(Now - Item.Start) / Item.Seconds;
		if (Age >= 1.f)
		{
			if (!Item.bShown) { Show(Item); } // shorter than a frame
			Hide(Item);
			Live.RemoveAtSwap(i);
			continue;
		}
		if (!Item.bShown) { Show(Item); }
		Place(Item, Age);
	}
}
