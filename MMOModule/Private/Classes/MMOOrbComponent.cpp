// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Classes/MMOOrbComponent.h"
#include "Animation/MMOAnimInstance.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Classes/MMOClassComponent.h"
#include "Classes/MMOSpells.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"
#include "Visual/MMOEffects.h"

UMMOOrbComponent::UMMOOrbComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
	PrimaryComponentTick.TickGroup = TG_PostPhysics; // after the body has moved
}

void UMMOOrbComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(UMMOOrbComponent, Orbs);
}

void UMMOOrbComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	Drop();
	Super::EndPlay(Reason);
}

AMMOPlayerCharacter* UMMOOrbComponent::GetPlayer() const
{
	return Cast<AMMOPlayerCharacter>(GetOwner());
}

const FMMOSpell* UMMOOrbComponent::BaseSpell(int32 Class, int32 Spell) const
{
	const UMMOClassData* Data = GetPlayer() && GetPlayer()->GetClasses() ? GetPlayer()->GetClasses()->GetClassData(Class) : nullptr;
	return Data ? Data->GetBase(Spell) : nullptr;
}

FLinearColor UMMOOrbComponent::Tint(int32 Class) const
{
	const UMMOClassComponent* Classes = GetPlayer() ? GetPlayer()->GetClasses() : nullptr;
	const UMMOClassData* Data = Classes ? Classes->GetClassData(Class) : nullptr;
	const int32 Branch = Data ? Classes->GetMainBranch(Class) : INDEX_NONE;
	if (!Data || !Data->Branches.IsValidIndex(Branch)) { return FLinearColor(0.f, 0.f, 0.f, 0.f); }
	// Interface colours are pale; what glows has to be stronger.
	const FLinearColor C = Data->Branches[Branch].Color;
	return FLinearColor(FMath::Pow(C.R, 1.7f), FMath::Pow(C.G, 1.7f), FMath::Pow(C.B, 1.7f), 1.f);
}

FVector UMMOOrbComponent::Place(int32 Index) const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const double Time = Player->GetSyncedTimeSeconds();
	const double Angle = FMath::DegreesToRadians(FMath::Fmod(Time * DegreesPerSecond, 360.0) + 360.0 * Index / FMath::Max<int32>(1, Orbs.Places));
	return Player->GetActorLocation() + FVector(FMath::Cos(Angle) * CircleRadius, FMath::Sin(Angle) * CircleRadius, 22.0 + 13.0 * FMath::Sin(FMath::Fmod(Time, 1000.0) * 2.4 + Index * 1.7));
}

// ---- Server ------------------------------------------------------------------------------------

void UMMOOrbComponent::Change(const FMMOOrbs& New)
{
	const FMMOOrbs Before = Orbs;
	Orbs = New;
	OnRep_Orbs(Before);
	GetOwner()->ForceNetUpdate();
}

void UMMOOrbComponent::Conjure(int32 Class, int32 Index, const FMMOSpell& Spell)
{
	FMMOOrbs New;
	New.Class = uint8(Class);
	New.Spell = uint8(Index);
	New.Count = New.Places = uint8(FMath::Clamp(Spell.Orbs, 1, 12));
	Change(New);
	Multicast_Conjure(New.Class, New.Spell);
}

void UMMOOrbComponent::Fire(AActor* Target)
{
	if (Orbs.Count == 0 || IsFiring()) { return; }
	FireAt = Target;
	bFirstShot = true;
	GetWorld()->GetTimerManager().SetTimer(FireTimer, this, &UMMOOrbComponent::Shoot, FMath::Max(0.03f, Interval), true, 0.12f);
}

void UMMOOrbComponent::Clear()
{
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(FireTimer); }
	if (Orbs.Count > 0)
	{
		FMMOOrbs New = Orbs;
		New.Count = 0;
		Change(New);
	}
}

void UMMOOrbComponent::Shoot()
{
	AMMOPlayerCharacter* Player = GetPlayer();
	const FMMOSpell* Spell = Player && Orbs.Count > 0 ? Player->GetClasses()->GetSpell(Orbs.Class, Orbs.Spell) : nullptr;
	if (!Spell || Player->IsMMODead() || Player->IsIncapacitated())
	{
		GetWorld()->GetTimerManager().ClearTimer(FireTimer); // the rest stays for later
		return;
	}
	const int32 Index = Orbs.Count - 1;
	AActor* Target = FireAt.Get();
	const FVector To = MMOSpells::LaunchOrb(*Player, *Spell, Place(Index), Target);
	Multicast_Shot(Orbs.Class, Orbs.Spell, uint8(Index), bFirstShot, Target, To);
	bFirstShot = false;
	FMMOOrbs New = Orbs;
	New.Count = uint8(Index);
	Change(New);
	if (Index == 0) { GetWorld()->GetTimerManager().ClearTimer(FireTimer); }
}

// ---- What is seen ------------------------------------------------------------------------------

void UMMOOrbComponent::OnRep_Orbs(const FMMOOrbs& Before)
{
	if (Orbs.Count > Before.Count) { Gone = MAX_int32; }
	if (Orbs.Count > 0 && (Orbs.Count > Before.Count || Orbs.Class != Before.Class || Orbs.Spell != Before.Spell)) { Build(); }
	if (Orbs.Count == 0) { Drop(); }
	SetComponentTickEnabled(Orbs.Count > 0);
}

void UMMOOrbComponent::Build()
{
	Drop();
	const FMMOSpell* Spell = GetNetMode() != NM_DedicatedServer ? BaseSpell(Orbs.Class, Orbs.Spell) : nullptr;
	if (!Spell || !Spell->Visual) { return; }
	BuiltAt = GetWorld()->GetTimeSeconds();
	const FLinearColor Color = Tint(Orbs.Class);
	for (const FMMOEffectLayer& Layer : Spell->Visual->Layers)
	{
		// They look like the missile, without the trail behind it.
		if (Layer.Phase != EMMOEffectPhase::Flight || !Layer.Mesh || !Layer.Offset.IsNearlyZero()) { continue; }
		UMaterialInstanceDynamic* Material = Layer.Material ? UMaterialInstanceDynamic::Create(Layer.Material, this) : nullptr;
		if (Material)
		{
			Material->SetVectorParameterValue(TEXT("Color"), Color.A > 0.f ? Color * Layer.Color.GetMax() : Layer.Color);
			Material->SetScalarParameterValue(TEXT("Age"), 0.4f);
		}
		for (int32 i = 0; i < Orbs.Count; ++i)
		{
			UStaticMeshComponent* Mesh = NewObject<UStaticMeshComponent>(GetOwner(), NAME_None, RF_Transient);
			Mesh->SetMobility(EComponentMobility::Movable);
			Mesh->SetUsingAbsoluteLocation(true);
			Mesh->SetUsingAbsoluteRotation(true);
			Mesh->SetUsingAbsoluteScale(true);
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->SetCastShadow(false);
			Mesh->SetReceivesDecals(false);
			Mesh->SetStaticMesh(Layer.Mesh);
			if (Material) { for (int32 m = 0; m < Mesh->GetNumMaterials(); ++m) { Mesh->SetMaterial(m, Material); } }
			Mesh->SetupAttachment(GetOwner()->GetRootComponent());
			Mesh->SetVisibility(false);
			Mesh->RegisterComponent();
			Meshes.Add(Mesh);
			Parts.Add({ i, Layer.StartScale, Layer.Spin });
		}
	}
	Light = NewObject<UPointLightComponent>(GetOwner(), NAME_None, RF_Transient);
	Light->SetMobility(EComponentMobility::Movable);
	Light->SetCastShadows(false);
	Light->SetLightColor((Color.A > 0.f ? Color : Spell->Color).GetClamped());
	Light->SetAttenuationRadius(420.f);
	Light->SetIntensity(0.f);
	Light->SetupAttachment(GetOwner()->GetRootComponent());
	Light->RegisterComponent();
}

void UMMOOrbComponent::Drop()
{
	for (UStaticMeshComponent* Mesh : Meshes) { if (IsValid(Mesh)) { Mesh->DestroyComponent(); } }
	Meshes.Reset();
	Parts.Reset();
	if (IsValid(Light)) { Light->DestroyComponent(); }
	Light = nullptr;
}

int32 UMMOOrbComponent::GetNumShown() const
{
	TSet<int32> Shown;
	for (int32 i = 0; i < Meshes.Num(); ++i) { if (Meshes[i] && Meshes[i]->IsVisible()) { Shown.Add(Parts[i].Index); } }
	return Shown.Num();
}

void UMMOOrbComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player) { return; }
	if (Player->HasAuthority() && (Player->IsMMODead() || Player->GetClasses()->GetCurrentIndex() != Orbs.Class))
	{
		Clear(); // another weapon, another class
		return;
	}
	if (Meshes.IsEmpty()) { return; }

	const APlayerController* PC = GetWorld()->GetFirstPlayerController();
	FVector View = Player->GetActorLocation();
	FRotator Unused;
	if (PC) { PC->GetPlayerViewPoint(View, Unused); }
	const bool bNear = FVector::DistSquared(View, Player->GetActorLocation()) < FMath::Square(6000.0);
	const double Alive = GetWorld()->GetTimeSeconds() - BuiltAt;
	const int32 Left = FMath::Min<int32>(Orbs.Count, Gone);
	for (int32 i = 0; i < Meshes.Num(); ++i)
	{
		// One after the other they light up.
		const double Grown = FMath::Clamp((Alive - 0.25 - 0.07 * Parts[i].Index) * 4.0, 0.0, 1.0);
		const bool bShow = bNear && Parts[i].Index < Left && Grown > 0.0;
		if (Meshes[i]->IsVisible() != bShow) { Meshes[i]->SetVisibility(bShow); }
		if (bShow) { Meshes[i]->SetWorldTransform(FTransform((Parts[i].Spin * FMath::Fmod(Alive, 3600.0)).Quaternion(), Place(Parts[i].Index), Parts[i].Scale * Grown)); }
	}
	if (Light) { Light->SetIntensity(bNear ? 2600.f * float(FMath::Min(1.0, Alive * 2.0)) * Left / FMath::Max<int32>(1, Orbs.Places) : 0.f); }
}

void UMMOOrbComponent::Multicast_Conjure_Implementation(uint8 Class, uint8 Spell)
{
	UMMOEffectSubsystem* Effects = GetNetMode() != NM_DedicatedServer ? GetWorld()->GetSubsystem<UMMOEffectSubsystem>() : nullptr;
	const FMMOSpell* Base = BaseSpell(Class, Spell);
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Effects || !Base || !Base->Visual) { return; }
	Effects->PlayOnce(Base->Visual, Player, Tint(Class));
	if (UMMOAnimInstance* Anim = Player->GetMesh() ? Cast<UMMOAnimInstance>(Player->GetMesh()->GetAnimInstance()) : nullptr)
	{
		Anim->PlayBodyMontage(UMMOAbilityVisual::Find(Base->Visual->Montages, Player->GetWeaponStyle()), false);
	}
}

void UMMOOrbComponent::Multicast_Shot_Implementation(uint8 Class, uint8 Spell, uint8 Index, bool bFirst, AActor* Target, FVector_NetQuantize To)
{
	UMMOEffectSubsystem* Effects = GetNetMode() != NM_DedicatedServer ? GetWorld()->GetSubsystem<UMMOEffectSubsystem>() : nullptr;
	const FMMOSpell* Base = BaseSpell(Class, Spell);
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Effects || !Base || !Base->Visual) { return; }
	Gone = FMath::Min<int32>(Gone, Index);
	const FVector From = Place(Index), End = Target ? Target->GetActorLocation() : FVector(To);
	Effects->PlayShot(Base->Visual, Player, Target, From, End, Base->FlightSpeed > 0.f ? float(FVector::Dist(From, End)) / Base->FlightSpeed : 0.f, Tint(Class));
	if (UMMOAnimInstance* Anim = bFirst && Player->GetMesh() ? Cast<UMMOAnimInstance>(Player->GetMesh()->GetAnimInstance()) : nullptr)
	{
		Anim->PlayBodyMontage(UMMOAbilityVisual::Find(Base->Visual->CastMontages, Player->GetWeaponStyle()), false);
	}
}
