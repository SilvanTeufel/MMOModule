// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Visual/MMOEffects.h"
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

namespace
{
	/** With hundreds of players around, what is far away or too much is left out. */
	constexpr double ViewDistance = 9000.0;
	constexpr int32 MaxLive = 160;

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

void UMMOEffectSubsystem::PlayCast(const UMMOAbilityVisual* Visual, AActor* Caster, float Seconds)
{
	if (Visual && Caster && IsNear(Caster->GetActorLocation()))
	{
		Add(*Visual, EMMOEffectPhase::Cast, Caster, Caster->GetActorLocation(), Caster->GetActorRotation(), Seconds, 0.f);
	}
}

void UMMOEffectSubsystem::StopCast(const AActor* Caster)
{
	for (int32 i = Live.Num() - 1; i >= 0; --i)
	{
		if (Live[i].Layer.Phase == EMMOEffectPhase::Cast && Live[i].Anchor == Caster)
		{
			Hide(Live[i]);
			Live.RemoveAtSwap(i);
		}
	}
}

void UMMOEffectSubsystem::PlayRelease(const UMMOAbilityVisual* Visual, AActor* Caster, AActor* Target, const FVector& Location, float Delay, float FlightSeconds, float Radius)
{
	if (!Visual || !Caster || !(IsNear(Caster->GetActorLocation()) || IsNear(Location))) { return; }
	Add(*Visual, EMMOEffectPhase::Release, Caster, Caster->GetActorLocation(), Caster->GetActorRotation(), 0.f, Radius);

	TSharedPtr<FFlight> Flight = MakeShared<FFlight>();
	Flight->Visual = Visual;
	Flight->Caster = Caster;
	Flight->Target = Target;
	Flight->To = Location;
	Flight->Start = GetWorld()->GetTimeSeconds() + Delay;
	Flight->Seconds = FlightSeconds;
	Flight->Radius = Radius;
	Flights.Add(Flight);
}

void UMMOEffectSubsystem::Add(const UMMOAbilityVisual& Visual, EMMOEffectPhase Phase, AActor* Anchor, const FVector& Location, const FRotator& Facing,
	float Seconds, float Radius, const TSharedPtr<FFlight>& Flight)
{
	for (const FMMOEffectLayer& Layer : Visual.Layers)
	{
		if (Layer.Phase != Phase || Live.Num() >= MaxLive) { continue; }
		++Started[int32(Phase)];
		FLive& Item = Live.AddDefaulted_GetRef();
		Item.Layer = Layer;
		Item.Anchor = Anchor;
		Item.Flight = Flight;
		Item.Fixed = Location;
		Item.Facing = Facing;
		Item.Start = GetWorld()->GetTimeSeconds() + Layer.Delay;
		Item.Seconds = FMath::Max(0.02f, Seconds > 0.f ? Seconds - Layer.Delay : Layer.Duration);
		Item.Radius = Layer.bAbilityRadius && Radius > 0.f ? Radius : Layer.DecalRadius;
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
		Light->SetLightColor(Layer.Color.GetClamped());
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
	if (Layer.Sound) { UGameplayStatics::PlaySoundAtLocation(this, Layer.Sound, At.GetLocation()); }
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
	if (Layer.bFollow || Alive <= 0.f)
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
	const float Grown = 1.f - FMath::Square(1.f - Age);
	if (Item.Mesh.IsValid())
	{
		Item.Mesh->SetWorldTransform(FTransform(Rotation, Location, FMath::Lerp(Layer.StartScale, Layer.EndScale, Grown)));
	}
	if (Item.Decal.IsValid())
	{
		Item.Decal->SetWorldTransform(FTransform(FRotator(-90.f, Item.Facing.Yaw + Layer.Spin.Yaw * Alive, 0.f), Location));
	}
	if (Item.Light.IsValid())
	{
		Item.Light->SetWorldLocation(Location);
		const bool bSteady = Layer.Phase == EMMOEffectPhase::Cast || Layer.Phase == EMMOEffectPhase::Flight;
		Item.Light->SetIntensity(Layer.LightIntensity * (bSteady ? FMath::Min(1.f, Alive * 5.f) : FMath::Square(1.f - Age)));
	}
	if (Item.Niagara.IsValid()) { Item.Niagara->SetWorldLocationAndRotation(Location, Rotation); }
	for (const TWeakObjectPtr<UMaterialInstanceDynamic>& Material : Item.Materials)
	{
		if (Material.IsValid()) { Material->SetScalarParameterValue(TEXT("Age"), Age); }
	}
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
			Flight->From = Body && Body->GetMesh() && Body->GetMesh()->DoesSocketExist(Flight->Visual->MuzzleSocket)
				? Body->GetMesh()->GetSocketLocation(Flight->Visual->MuzzleSocket) : Caster ? Caster->GetActorLocation() : Flight->To;
			Flight->At = Flight->From;
			Flight->Facing = (Flight->To - Flight->From).Rotation();
			if (Flight->Seconds > 0.f) { Add(*Flight->Visual, EMMOEffectPhase::Flight, nullptr, Flight->From, Flight->Facing, Flight->Seconds, 0.f, Flight); }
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
		Add(*Flight->Visual, EMMOEffectPhase::Impact, Target, Flight->To, Facing, 0.f, Flight->Radius);
		const FVector Ground = Target ? FeetOf(*Target) : Flight->To;
		Add(*Flight->Visual, EMMOEffectPhase::Area, nullptr, Ground, Facing, 0.f, Flight->Radius);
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
