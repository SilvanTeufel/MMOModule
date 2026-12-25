// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Animation/AnimInstance.h"
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Items/MMOItemTypes.h"
#include "MMOAnimInstance.generated.h"

class UAnimMontage;
class UAnimSequence;

/** A short movement of the upper body, or of the whole body while standing. */
UENUM(BlueprintType)
enum class EMMOAction : uint8 { None, Melee, Shoot, Hit, Cast };

/** The sequences of one kind of body. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOAnimSet : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Idle;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Walk;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Run;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Jump;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Fall;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Sit;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Death;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Stunned;
	/** Lies down once and stays there. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Sleep;
	/** Cross-legged on the ground, the right hand goes to the mouth. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Eat;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Melee;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Shoot;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Hit;
	/** Loops until the cast ends. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Cast;

	/** The automatic attack, for every kind of weapon. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TMap<EMMOWeaponStyle, TObjectPtr<class UMMOAbilityVisual>> Attacks;
	/** Whole body, while the character is lifted from the ground into the saddle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimMontage> MountUp;

	/** Ground speed in cm/s at which the feet do not slide. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") float WalkSpeed = 237.f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") float RunSpeed = 522.f;
	/** Actions start here; everything below keeps walking. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") FName UpperBody = TEXT("spine_01");
};

/**
 * Animates an AMMOPlayerCharacter from what the locomotion processor writes: speed, direction, height, mount, death,
 * cast. The usual mannequin Blueprint wants an acceleration and a movement mode from the CharacterMovementComponent,
 * and those never change here.
 */
UCLASS(Transient)
class MMOMODULE_API UMMOAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** A cast goes on until the next action, or None, ends it. */
	void PlayAction(EMMOAction NewAction);

	/** Moves the upper body, and the legs too while standing. Any slot name will do. A looping one ends with StopLoop. */
	void PlayBodyMontage(UAnimMontage* Montage, bool bLoop);
	void StopLoop();

	/** For tests: what is on screen right now. */
	EMMOAction GetAction() const { return Action; }
	const UAnimSequence* GetBase() const { return Base; }

	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;

private:
	friend struct FMMOAnimProxy;
	const UAnimSequence* SequenceOf(const UMMOAnimSet& Set, EMMOAction Which) const;

	UPROPERTY(Transient) TObjectPtr<const UAnimSequence> Base;
	UPROPERTY(Transient) TObjectPtr<const UAnimSequence> ActionSequence;
	EMMOAction Action = EMMOAction::None;
	float BaseTime = 0.f;
	bool bBaseLoops = true;
	int32 BaseChanges = 0;
	/** How long the change to the current base takes. */
	float FadeSeconds = 0.16f;
	float ActionTime = 0.f;
	float CastSeconds = 0.f;
	float ActionWeight = 0.f;
	float StandWeight = 1.f;
	float AirTime = 0.f;
	float LastHealth = 0.f;
	FName UpperBody;
	UPROPERTY(Transient) TObjectPtr<UAnimMontage> Looping;
	bool bWholeBody = false;

	/** VR: where the hands are, relative to the mesh, and how far the arms have already gone there. */
	FTransform Hands[2];
	float HandWeight = 0.f;
};
