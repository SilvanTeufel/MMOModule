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
	DOREPLIFETIME(UMMOOrbComponent, Rings);
}

void UMMOOrbComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	DropAll();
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

FLinearColor UMMOOrbComponent::Tint(int32 Class, const FMMOSpell& Spell) const
{
	const UMMOClassComponent* Classes = GetPlayer() ? GetPlayer()->GetClasses() : nullptr;
	const UMMOClassData* Data = Classes && Spell.bOrbsInBranchColor ? Classes->GetClassData(Class) : nullptr;
	const int32 Branch = Data ? Classes->GetMainBranch(Class) : INDEX_NONE;
	if (!Data || !Data->Branches.IsValidIndex(Branch)) { return FLinearColor(0.f, 0.f, 0.f, 0.f); }
	// Interface colours are pale; what glows has to be stronger.
	const FLinearColor C = Data->Branches[Branch].Color;
	return FLinearColor(FMath::Pow(C.R, 1.7f), FMath::Pow(C.G, 1.7f), FMath::Pow(C.B, 1.7f), 1.f);
}

int32 UMMOOrbComponent::GetCount() const
{
	int32 Num = 0;
	for (const FMMOOrbs& Ring : Rings) { Num += Ring.Count; }
	return Num;
}

FTransform UMMOOrbComponent::Place(const FMMOOrbs& Ring, int32 Index) const
{
	const AMMOPlayerCharacter* Player = GetPlayer();
	const double Time = Player->GetSyncedTimeSeconds();
	// The spell decides about the ring, so that nothing jumps when another one is used up.
	const int32 Which = Ring.Spell % MaxRings;
	const double Way = Which == 1 ? -1.0 : 1.0, Radius = CircleRadius + Which * RingDistance;
	const double Angle = Way * FMath::DegreesToRadians(FMath::Fmod(Time * DegreesPerSecond * CircleRadius / Radius, 360.0) + 360.0 * Index / FMath::Max<int32>(1, Ring.Places));
	const FVector At = Player->GetActorLocation() + FVector(FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius, 22.0 + 16.0 * (Which - 1) + 9.0 * FMath::Sin(FMath::Fmod(Time, 1000.0) * 2.4 + Index * 1.7));
	return FTransform(FRotator(0.0, FMath::RadiansToDegrees(Angle) + 90.0 * Way, 0.0), At); // the tip points along the way
}

// ---- Server ------------------------------------------------------------------------------------

void UMMOOrbComponent::Changed()
{
	OnRep_Rings();
	GetOwner()->ForceNetUpdate();
}

void UMMOOrbComponent::Conjure(int32 Class, int32 Index, const FMMOSpell& Spell)
{
	FMMOOrbs New;
	New.Class = uint8(Class);
	New.Spell = uint8(Index);
	New.Count = New.Places = uint8(FMath::Clamp(Spell.Orbs, 1, 12));
	Rings.RemoveAll([&New](const FMMOOrbs& One) { return One.Key() == New.Key(); });
	if (Rings.Num() >= MaxRings) { Rings.RemoveAt(0); }
	Rings.Add(New);
	Changed();
	Multicast_Conjure(New.Class, New.Spell);
}

bool UMMOOrbComponent::Fire(int32 Class, int32 Spell, AActor* Target)
{
	AMMOPlayerCharacter* Player = GetPlayer();
	const FMMOSpell* Known = Player ? Player->GetClasses()->GetSpell(Class, Spell) : nullptr;
	const int32 Which = Rings.IndexOfByPredicate([Class, Spell](const FMMOOrbs& One) { return One.Class == Class && One.Spell == Spell; });
	if (!Known || Which == INDEX_NONE || Rings[Which].Count == 0) { return false; }
	const int32 Index = Rings[Which].Count - 1;
	const FVector To = MMOSpells::LaunchOrb(*Player, *Known, Place(Rings[Which], Index).GetLocation(), Target);
	Multicast_Shot(uint8(Class), uint8(Spell), uint8(Index), Target, To);
	if (Index == 0) { Rings.RemoveAt(Which); }
	else { Rings[Which].Count = uint8(Index); }
	Changed();
	return true;
}

void UMMOOrbComponent::Clear()
{
	if (Rings.IsEmpty()) { return; }
	Rings.Reset();
	Changed();
}

// ---- What is seen ------------------------------------------------------------------------------

void UMMOOrbComponent::OnRep_Rings()
{
	TArray<int32> Known;
	Shown.GetKeys(Known);
	for (const int32 Key : Known) { if (!Find(Key)) { Drop(Key); } }
	for (const FMMOOrbs& Ring : Rings)
	{
		FShown* Old = Shown.Find(Ring.Key());
		if (!Old || Ring.Count > Old->Count) { Drop(Ring.Key()); Build(Ring); }
		else { Old->Count = Ring.Count; }
	}
	SetComponentTickEnabled(Rings.Num() > 0);
}

void UMMOOrbComponent::Build(const FMMOOrbs& Ring)
{
	FShown& Mine = Shown.Add(Ring.Key());
	Mine.Count = Ring.Count;
	Mine.BuiltAt = GetWorld()->GetTimeSeconds();
	const FMMOSpell* Spell = GetNetMode() != NM_DedicatedServer ? BaseSpell(Ring.Class, Ring.Spell) : nullptr;
	if (!Spell || !Spell->Visual) { return; }
	const FLinearColor Color = Tint(Ring.Class, *Spell);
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
		for (int32 i = 0; i < Ring.Count; ++i)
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
			Parts.Add({ Ring.Key(), i, Layer.StartScale, Layer.Rotation, Layer.Spin });
		}
	}
	if (!IsValid(Light))
	{
		Light = NewObject<UPointLightComponent>(GetOwner(), NAME_None, RF_Transient);
		Light->SetMobility(EComponentMobility::Movable);
		Light->SetCastShadows(false);
		Light->SetAttenuationRadius(420.f);
		Light->SetIntensity(0.f);
		Light->SetupAttachment(GetOwner()->GetRootComponent());
		Light->RegisterComponent();
	}
	Light->SetLightColor((Color.A > 0.f ? Color : Spell->Color).GetClamped());
}

void UMMOOrbComponent::Drop(int32 Key)
{
	Shown.Remove(Key);
	for (int32 i = Parts.Num() - 1; i >= 0; --i)
	{
		if (Parts[i].Key != Key) { continue; }
		if (IsValid(Meshes[i])) { Meshes[i]->DestroyComponent(); }
		Meshes.RemoveAt(i);
		Parts.RemoveAt(i);
	}
	if (Shown.IsEmpty())
	{
		if (IsValid(Light)) { Light->DestroyComponent(); }
		Light = nullptr;
	}
}

void UMMOOrbComponent::DropAll()
{
	TArray<int32> Known;
	Shown.GetKeys(Known);
	for (const int32 Key : Known) { Drop(Key); }
}

int32 UMMOOrbComponent::GetNumShown() const
{
	TSet<int32> Seen;
	for (int32 i = 0; i < Meshes.Num(); ++i) { if (Meshes[i] && Meshes[i]->IsVisible()) { Seen.Add(Parts[i].Key * 100 + Parts[i].Index); } }
	return Seen.Num();
}

void UMMOOrbComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const AMMOPlayerCharacter* Player = GetPlayer();
	if (!Player) { return; }
	if (Player->HasAuthority() && (Player->IsMMODead() || Rings.ContainsByPredicate([Now = Player->GetClasses()->GetCurrentIndex()](const FMMOOrbs& One) { return One.Class != Now; })))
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
	const double Now = GetWorld()->GetTimeSeconds();
	float Bright = 0.f;
	for (int32 i = 0; i < Meshes.Num(); ++i)
	{
		const FMMOOrbs* Ring = Find(Parts[i].Key);
		const FShown* Mine = Shown.Find(Parts[i].Key);
		if (!Ring || !Mine) { continue; }
		// One after the other they light up.
		const double Alive = Now - Mine->BuiltAt, Grown = FMath::Clamp((Alive - 0.12 - 0.09 * Parts[i].Index) * 4.0, 0.0, 1.0);
		const bool bShow = bNear && Parts[i].Index < FMath::Min<int32>(Ring->Count, Mine->Gone) && Grown > 0.0;
		if (Meshes[i]->IsVisible() != bShow) { Meshes[i]->SetVisibility(bShow); }
		if (!bShow) { continue; }
		const FTransform At = Place(*Ring, Parts[i].Index);
		Meshes[i]->SetWorldTransform(FTransform(At.GetRotation() * (Parts[i].Turn + Parts[i].Spin * FMath::Fmod(Alive, 3600.0)).Quaternion(), At.GetLocation(), Parts[i].Scale * Grown));
		Bright = FMath::Min(1.f, Bright + 0.2f * float(Grown));
	}
	if (Light) { Light->SetIntensity(2600.f * Bright); }
}

void UMMOOrbComponent::Multicast_Conjure_Implementation(uint8 Class, uint8 Spell)
{
	UMMOEffectSubsystem* Effects = GetNetMode() != NM_DedicatedServer ? GetWorld()->GetSubsystem<UMMOEffectSubsystem>() : nullptr;
	const FMMOSpell* Base = BaseSpell(Class, Spell);
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Effects || !Base || !Base->Visual) { return; }
	UMMOAnimInstance* Anim = Player->GetMesh() ? Cast<UMMOAnimInstance>(Player->GetMesh()->GetAnimInstance()) : nullptr;
	Effects->StopCast(Player); // some of them are cast first
	if (Anim) { Anim->StopLoop(); }
	Effects->PlayOnce(Base->Visual, Player, Tint(Class, *Base));
	if (Anim && Base->CastTime <= 0.f) { Anim->PlayBodyMontage(UMMOAbilityVisual::Find(Base->bOrbsInBranchColor ? Base->Visual->Montages : Base->Visual->CastMontages, Player->GetWeaponStyle()), false); }
}

void UMMOOrbComponent::Multicast_Shot_Implementation(uint8 Class, uint8 Spell, uint8 Index, AActor* Target, FVector_NetQuantize To)
{
	UMMOEffectSubsystem* Effects = GetNetMode() != NM_DedicatedServer ? GetWorld()->GetSubsystem<UMMOEffectSubsystem>() : nullptr;
	const FMMOSpell* Base = BaseSpell(Class, Spell);
	AMMOPlayerCharacter* Player = GetPlayer();
	if (!Effects || !Base || !Base->Visual) { return; }
	const FMMOOrbs* Ring = Find(Class * 100 + Spell);
	if (FShown* Mine = Shown.Find(Class * 100 + Spell)) { Mine->Gone = FMath::Min<int32>(Mine->Gone, Index); }
	if (!Base->bOrbsInBranchColor) { Effects->PlayOnce(Base->Visual, Player, Tint(Class, *Base)); }
	const FVector From = Ring ? Place(*Ring, Index).GetLocation() : Player->GetActorLocation() + FVector(0.0, 0.0, 30.0), End = Target ? Target->GetActorLocation() : FVector(To);
	Effects->PlayShot(Base->Visual, Player, Target, From, End, Base->FlightSpeed > 0.f ? float(FVector::Dist(From, End)) / Base->FlightSpeed : 0.f, Tint(Class, *Base));
	if (UMMOAnimInstance* Anim = Player->GetMesh() ? Cast<UMMOAnimInstance>(Player->GetMesh()->GetAnimInstance()) : nullptr)
	{
		Anim->PlayBodyMontage(UMMOAbilityVisual::Find(Base->bOrbsInBranchColor ? Base->Visual->CastMontages : Base->Visual->Montages, Player->GetWeaponStyle()), false);
	}
}
