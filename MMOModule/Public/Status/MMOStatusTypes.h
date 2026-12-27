// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "MMOStatusTypes.generated.h"

class UMMOAbilityVisual;

/** What can be the matter with a unit for a while. The meaning of the magnitude is given with each. */
UENUM(BlueprintType)
enum class EMMOStatus : uint8
{
	/** Cannot do anything. */
	Stun,
	/** Lies down and cannot do anything, until it loses health. */
	Sleep,
	/** Cannot walk, but fight. */
	Root,
	/** Walks slower. Magnitude: the part taken away, 0 to 0.95. */
	Slow,
	/** Loses health every second. Magnitude: damage per second and stack. Each attacker has their own. */
	Bleed,
	Burn,
	Poison,
	/** Gets health back every second. Magnitude: per second and stack. */
	Regen,
	/** Takes damage in place of health. Magnitude: how much. */
	Shield,
	/** Deals more damage. Magnitude: the additional part. */
	Might,
	/** Walks faster. Magnitude: the additional part. */
	Swift,
	/** Takes more damage. Magnitude: the additional part. */
	Weak,
	/** Whoever stands near while it is hurt is hurt as well. Magnitude: the part returned. */
	Thorns,
	/** A mob attacks whoever has put this on it. */
	Taunt,
	/** Takes less damage. Magnitude: the part taken away. */
	Guard,
	/** Players: more maximum health. Magnitude: the additional part. */
	Vigor,
	/** Players: gets mana back. Magnitude: per second. */
	Insight,
	/** Players: attacks and abilities are ready sooner. Magnitude: the additional part of speed. */
	Haste,
	/** Deals less damage. Magnitude: the part taken away. */
	Feeble,
	/** Healing does less. Magnitude: the part taken away. */
	Wound,
	Count UMETA(Hidden)
};

/** One status an ability puts on somebody. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOStatusApply
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") EMMOStatus Type = EMMOStatus::Bleed;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status", meta = (ClampMin = "0.1", Units = "s")) float Seconds = 4.f;
	/** See EMMOStatus. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") float Magnitude = 0.f;
	/** Putting it on again adds a stack up to this number. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status", meta = (ClampMin = "1", ClampMax = "20")) int32 MaxStacks = 1;
	/** Shown instead of the usual effect of this status: ice around the feet where others are held by roots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Status") TObjectPtr<UMMOAbilityVisual> Visual;
};

/** What everybody may know about a status: enough to draw it. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOStatusView
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Status") EMMOStatus Type = EMMOStatus::Stun;
	/** In the server's seconds, see AGameStateBase::GetServerWorldTimeSeconds. */
	UPROPERTY(BlueprintReadOnly, Category = "Status") float EndTime = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Status") float Duration = 0.f;
	/** For speeds, which the owning client has to know to predict its own movement. */
	UPROPERTY(BlueprintReadOnly, Category = "Status") float Magnitude = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Status") uint8 Stacks = 1;
	/** See FMMOStatusApply::Visual. */
	UPROPERTY(BlueprintReadOnly, Category = "Status") TObjectPtr<UMMOAbilityVisual> Visual;

	bool operator==(const FMMOStatusView& Other) const
	{
		return Type == Other.Type && EndTime == Other.EndTime && Duration == Other.Duration && Magnitude == Other.Magnitude && Stacks == Other.Stacks && Visual == Other.Visual;
	}
};

/** Name, symbol and colour of a status in the interface. */
struct FMMOStatusInfo
{
	FText Name;
	/** Index in the symbol sheet, see EMMOIcon. */
	uint8 Symbol = 0;
	FLinearColor Color = FLinearColor::White;
	bool bHarmful = true;
};
MMOMODULE_API const FMMOStatusInfo& MMOGetStatusInfo(EMMOStatus Status);
/** 45 s, 12 min, 2 h. */
MMOMODULE_API FText MMOFormatSeconds(float Seconds);
/** One line with the numbers. */
MMOMODULE_API FText MMODescribeStatus(const FMMOStatusApply& Status);

/** One status in a savegame. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOSavedStatus
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadWrite, Category = "Status") FMMOStatusApply Status;
};

/** Effects of statuses: layers of the phase Impact once when it is put on, those of the phase Cast for as long as it lasts. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOStatusVisuals : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Effects") TMap<EMMOStatus, TObjectPtr<UMMOAbilityVisual>> Visuals;
};
