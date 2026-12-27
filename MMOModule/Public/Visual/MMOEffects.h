// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Camera/CameraModifier.h"
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Items/MMOItemTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "MMOEffects.generated.h"

class UAnimMontage;
class UDecalComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UNiagaraComponent;
class UNiagaraSystem;
class UPointLightComponent;
class USoundBase;
class UStaticMesh;
class UStaticMeshComponent;

/** When, and with that where, a layer of an ability is shown. */
UENUM(BlueprintType)
enum class EMMOEffectPhase : uint8
{
	/** At the caster, for as long as the cast lasts. */
	Cast,
	/** At the caster, the moment the ability goes off. */
	Release,
	/** On the missile, from the caster to the target. */
	Flight,
	/** At the target, on arrival. */
	Impact,
	/** On the ground around the point that was hit. */
	Area
};

/**
 * One picture of an effect. Fill in whatever is wanted: a Niagara system, a mesh with a material, a decal, a light and
 * a sound can be combined freely, and everything left empty is skipped. Materials of meshes and decals receive the
 * parameters Color (vector) and Age (scalar, 0 to 1 over the duration).
 */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOEffectLayer
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") EMMOEffectPhase Phase = EMMOEffectPhase::Release;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Niagara") TObjectPtr<UNiagaraSystem> Niagara;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Mesh") TObjectPtr<UStaticMesh> Mesh;
	/** Replaces every material of the mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Mesh") TObjectPtr<UMaterialInterface> Material;

	/** Projected onto the ground and whatever stands there. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Decal") TObjectPtr<UMaterialInterface> Decal;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Decal", meta = (ClampMin = "1", Units = "cm")) float DecalRadius = 120.f;
	/** Take the size from the ability, so that the picture shows what is really hit. A mesh is then scaled for a basic shape of one metre: 1 fits exactly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Decal") bool bAbilityRadius = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Light", meta = (ClampMin = "0")) float LightIntensity = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Light", meta = (Units = "cm")) float LightRadius = 400.f;

	/** How far the camera is thrown about when this happens right beside it, in cm. Fades within 25 m. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Camera", meta = (ClampMin = "0", Units = "cm")) float Shake = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Sound") TObjectPtr<USoundBase> Sound;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") FLinearColor Color = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") FVector StartScale = FVector::OneVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") FVector EndScale = FVector::OneVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") FVector Offset = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") FRotator Rotation = FRotator::ZeroRotator;
	/** Degrees per second. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") FRotator Spin = FRotator::ZeroRotator;
	/** Turned to a different side every time, so that no two look the same. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") bool bRandomTurn = false;
	/**
	 * So many copies of the mesh, spread over the area and each standing on the ground there: spikes of ice, stones. They
	 * shoot up one after the other from the middle outwards, lean outwards, and sink back at the end. The area is that of
	 * the ability (bAbilityRadius), or a ring around the feet of whoever has the status.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Scatter", meta = (ClampMin = "0", ClampMax = "60")) int32 Scatter = 0;
	/** The part of the area in the middle that stays empty. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect|Scatter", meta = (ClampMin = "0", ClampMax = "1")) float ScatterInner = 0.25f;
	/** Only where somebody was really hit: blood. Areas show it at everybody who stands in them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") bool bNeedsBody = false;
	/** Bone or socket for Cast and Release. Empty: the middle of the body. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") FName Socket;
	/** Keep following caster, missile or target. Otherwise it stays where it began. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") bool bFollow = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect", meta = (Units = "s")) float Delay = 0.f;
	/** Cast and Flight layers last as long as the cast and the flight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect", meta = (ClampMin = "0.02", Units = "s")) float Duration = 0.5f;
};

/** How an ability looks: the movement of the body for every kind of weapon, and all effects. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOAbilityVisual : public UDataAsset
{
	GENERATED_BODY()

public:
	/** Played when the ability goes off. A weapon that is not listed uses the entry for Unarmed. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montage") TMap<EMMOWeaponStyle, TObjectPtr<UAnimMontage>> Montages;
	/** Follow one after the other when the same ability goes off several times in a row, after the one in Montages. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montage") TArray<TObjectPtr<UAnimMontage>> Combo;
	/** Loops while the ability is being cast. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Montage") TMap<EMMOWeaponStyle, TObjectPtr<UAnimMontage>> CastMontages;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects") TArray<FMMOEffectLayer> Layers;

	/** Where the missile starts. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects") FName MuzzleSocket = TEXT("hand_r");
	/** How high the missile rises above the straight line, as a part of the distance. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects") float Arc = 0.f;
	/** Comes down from the sky within this many seconds before it strikes, instead of flying from the caster. 0 = flies. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effects", meta = (ClampMin = "0", Units = "s")) float FallSeconds = 0.f;

	static UAnimMontage* Find(const TMap<EMMOWeaponStyle, TObjectPtr<UAnimMontage>>& Map, EMMOWeaponStyle Style);
};

/** Throws the camera about for a moment. Never in a headset, and not at all with MMO.CameraShake 0. */
UCLASS()
class MMOMODULE_API UMMOCameraShake : public UCameraModifier
{
	GENERATED_BODY()

public:
	static void Hit(const UWorld& World, const FVector& Location, float Strength);
	virtual bool ModifyCamera(float DeltaTime, FMinimalViewInfo& InOutPOV) override;
	float GetStrength() const { return Strength; }

private:
	float Strength = 0.f;
	float Time = 0.f;
};

/** Shows UMMOAbilityVisual layers on clients. Components are reused, and nothing here has any effect on the game. */
UCLASS()
class MMOMODULE_API UMMOEffectSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Cast layers around the caster. They end with the cast, or with StopCast. Different keys do not disturb each other. */
	void PlayCast(const UMMOAbilityVisual* Visual, AActor* Caster, float Seconds, FName Key = NAME_None);
	void StopCast(const AActor* Caster, FName Key = NAME_None);
	/**
	 * Draws every mesh and decal material of these once, a centimetre large inside the viewer. The graphics card prepares
	 * a material the first time it is drawn, and until then a stand-in is seen instead.
	 */
	void Warm(TConstArrayView<const UMMOAbilityVisual*> Visuals, AActor* Viewer);
	/** They end this many seconds from now. */
	void ProlongCast(const AActor* Caster, FName Key, float Seconds);

	/**
	 * Release layers at once; the missile leaves after Delay and arrives FlightSeconds later at Target, or at Location
	 * without one. Impact and Area layers follow on arrival. Further targets of the same ability leave the parts out that
	 * belong to it as a whole. bMissed: a blow into the air, nothing arrives anywhere.
	 */
	void PlayRelease(const UMMOAbilityVisual* Visual, AActor* Caster, AActor* Target, const FVector& Location, float Delay, float FlightSeconds, float Radius,
		bool bWithRelease = true, bool bWithArea = true, bool bMissed = false);

	/** Only the release layers. A tint with alpha replaces the colours but keeps their strength. */
	void PlayOnce(const UMMOAbilityVisual* Visual, AActor* Caster, const FLinearColor& Tint);
	/** Only a missile and its arrival, from a given place. */
	void PlayShot(const UMMOAbilityVisual* Visual, AActor* Caster, AActor* Target, const FVector& From, const FVector& To, float Seconds, const FLinearColor& Tint);

	/** For tests: how many layers of a phase were started so far, and how many are visible now. */
	int32 GetNumStarted(EMMOEffectPhase Phase) const { return Started[int32(Phase)]; }
	/** Layers with bNeedsBody. */
	int32 GetNumBodies() const { return NumBodies; }
	int32 GetNumAlive() const { return Live.Num(); }

private:
	struct FFlight
	{
		TObjectPtr<const UMMOAbilityVisual> Visual;
		TWeakObjectPtr<AActor> Caster, Target;
		FVector From = FVector::ZeroVector, To = FVector::ZeroVector, At = FVector::ZeroVector;
		FRotator Facing = FRotator::ZeroRotator;
		double Start = 0.0;
		float Seconds = 0.f, Radius = 0.f;
		bool bLeft = false, bArea = true, bFromGiven = false, bBody = false;
		FLinearColor Tint = FLinearColor(0.f, 0.f, 0.f, 0.f);
	};
	struct FLive
	{
		FMMOEffectLayer Layer;
		TWeakObjectPtr<AActor> Anchor;
		TSharedPtr<FFlight> Flight;
		FVector Fixed = FVector::ZeroVector;
		FRotator Facing = FRotator::ZeroRotator;
		double Start = 0.0;
		float Seconds = 0.f, Radius = 0.f;
		bool bShown = false;
		FName Key;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		TWeakObjectPtr<UDecalComponent> Decal;
		TWeakObjectPtr<UPointLightComponent> Light;
		TWeakObjectPtr<UNiagaraComponent> Niagara;
		TArray<TWeakObjectPtr<UMaterialInstanceDynamic>, TInlineAllocator<2>> Materials;
	};

	void Add(const UMMOAbilityVisual& Visual, EMMOEffectPhase Phase, AActor* Anchor, const FVector& Location, const FRotator& Facing,
		float Seconds, float Radius, const TSharedPtr<FFlight>& Flight = nullptr, FName Key = NAME_None,
		const FLinearColor& Tint = FLinearColor(0.f, 0.f, 0.f, 0.f), int32 Bodies = 0);
	/** What bNeedsBody asks for, at everybody within the area. */
	void AddBodies(const FFlight& Flight, const FRotator& Facing);
	/** The pieces of a layer with Scatter. */
	void AddScattered(const FMMOEffectLayer& Layer, AActor* Anchor, const FVector& Center, float Seconds, float Radius, FName Key, const FLinearColor& Tint);
	void Show(FLive& Item);
	void Hide(FLive& Item);
	void Place(FLive& Item, float Age);
	bool IsNear(const FVector& Location) const;
	UMaterialInstanceDynamic* TakeMaterial(UMaterialInterface* Parent);

	TArray<FLive> Live;
	TArray<TSharedPtr<FFlight>> Flights;
	int32 Started[5] = {}, NumBodies = 0;
	/** Mesh (null for a decal) and material. */
	TSet<TPair<const UObject*, const UObject*>> Warmed;

	UPROPERTY(Transient) TObjectPtr<AActor> Holder;
	UPROPERTY(Transient) TArray<TObjectPtr<UStaticMeshComponent>> FreeMeshes;
	UPROPERTY(Transient) TArray<TObjectPtr<UDecalComponent>> FreeDecals;
	UPROPERTY(Transient) TArray<TObjectPtr<UPointLightComponent>> FreeLights;
	UPROPERTY(Transient) TArray<TObjectPtr<UMaterialInstanceDynamic>> FreeMaterials;
};
