// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Animation/AnimInstance.h"
#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Items/MMOItemTypes.h"
#include "Professions/MMOProfessionTypes.h"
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
	/** Further ways to fall. One of them, or Death, is picked for every death. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TArray<TObjectPtr<UAnimSequence>> Deaths;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Stunned;
	/** How somebody stands who has just fought, by weapon. Without an entry it is the ordinary Idle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TMap<EMMOWeaponStyle, TObjectPtr<UAnimSequence>> Ready;
	/** How long that lasts after the last blow. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") float ReadySeconds = 6.f;
	/** Lies down once and stays there. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Sleep;
	/** Felling, mining, picking herbs, at the workbench. One round of the first two is one blow. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TMap<EMMOWork, TObjectPtr<UAnimSequence>> Work;
	/** Cross-legged on the ground, the right hand goes to the mouth. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Move") TObjectPtr<UAnimSequence> Eat;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Melee;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Shoot;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Hit;
	/**
	 * Flinches that are added to whatever the body is doing, so they show in the middle of a swing as well. Each holds the
	 * reference pose turned by the flinch. With any of them Hit is not used.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TArray<TObjectPtr<UAnimSequence>> Flinches;
	/** Loops until the cast ends. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimSequence> Cast;

	/** The automatic attack, for every kind of weapon. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TMap<EMMOWeaponStyle, TObjectPtr<class UMMOAbilityVisual>> Attacks;
	/** Whole body, while the character is lifted from the ground into the saddle. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimMontage> MountUp;
	/** The same from the right side of an animal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimMontage> MountUpRight;
	/** The way down from an animal. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TObjectPtr<UAnimMontage> MountDown;

	/** Blows with a turn of the whole body. The legs take part even while walking, until the turn is over. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Action") TArray<TObjectPtr<UAnimMontage>> Spins;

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
	bool IsLooping() const { return Looping != nullptr; }
	void StopLoop();

	/** For tests: what is on screen right now. */
	EMMOAction GetAction() const { return Action; }
	const UAnimSequence* GetBase() const { return Base; }
	bool IsFlinching() const { return Flinch != nullptr; }
	/** For tests: how far the feet are turned against the body, whether one of them is in the air, how far the head is turned. */
	FVector2f GetFeetYaw() const { return FVector2f(Feet[0].Yaw, Feet[1].Yaw); }
	bool IsFootDown(int32 Side) const { return Side != Stepping; }
	int32 GetStepsOnSpot() const { return NumSteps; }
	FRotator GetHeadLook() const { return FRotator(LookPitch, LookYaw, 0.f); }
	/** Keeps the ready stance for a while. */
	void MarkFight() { FightSeconds = 0.f; }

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
	bool bWorks = false, bWorked = false;
	int32 BaseChanges = 0;
	/** How long the change to the current base takes. */
	float FadeSeconds = 0.16f;
	float ActionTime = 0.f;
	float CastSeconds = 0.f;
	float ActionWeight = 0.f;
	float StandWeight = 1.f;
	float AirTime = 0.f;
	float LastHealth = 0.f;
	UPROPERTY(Transient) TObjectPtr<const UAnimSequence> Flinch;
	UPROPERTY(Transient) TObjectPtr<const UAnimSequence> Fallen;
	float FlinchTime = 0.f;
	float FlinchStrength = 1.f;
	/** Since the last blow given or taken. */
	float FightSeconds = 1000.f;
	int32 Picks = 0;
	FName UpperBody;
	UPROPERTY(Transient) TObjectPtr<UAnimMontage> Looping;
	bool bWholeBody = false;
	/** Sits on an animal and moves with its gait. */
	bool bRides = false;

	/**
	 * Turning on the spot: a foot stays on the ground where it is while the body turns above it, until it is time for a step.
	 * That fits every speed of turning and every stance, and no clip has to be made for it.
	 */
	struct FFoot
	{
		float Yaw = 0.f; // of the foot around the body, against where the pose has it. Degrees to the right.
		float From = 0.f;
		float Lift = 0.f;
	};
	FFoot Feet[2];
	static constexpr float FootIn = 16.f;
	static constexpr float FootOut = 32.f;
	int32 Stepping = INDEX_NONE;
	float StepAlpha = 0.f, StepGoal = 0.f, TurnSpeed = 0.f, LastYaw = 0.f, StillSeconds = 0.f;
	int32 NumSteps = 0;
	bool bHasYaw = false;
	void UpdateFeet(float Yaw, bool bStands, float DeltaSeconds);

	/** Head and chest towards what the player looks at. */
	float LookYaw = 0.f, LookPitch = 0.f, LookChest = 0.f;
	/** How much the legs belong to the montage, whatever the body is doing. */
	float SpinWeight = 0.f;
	bool bSpin = false;

	/** VR: where the hands are, relative to the mesh, and how far the arms have already gone there. */
	FTransform Hands[2];
	float HandWeight = 0.f;
};
