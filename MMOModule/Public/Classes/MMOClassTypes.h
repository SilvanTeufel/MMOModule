// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Items/MMOItemTypes.h"
#include "Status/MMOStatusTypes.h"
#include "MMOClassTypes.generated.h"

class UMMOAbilityVisual;
class UTexture2D;

/** Whom a spell reaches. */
UENUM(BlueprintType)
enum class EMMOSpellShape : uint8
{
	/** The selected enemy. */
	Enemy,
	/** The selected enemy, and from there the nearest ones within Radius, up to MaxTargets. */
	Chain,
	/** Enemies in front, within Range and Angle, up to MaxTargets. With a missile it is a fan of them. */
	Cone,
	/** Enemies within Radius around the caster. */
	AroundCaster,
	/** Enemies within Radius around the selected enemy; without one, around the caster. */
	AroundTarget,
	/** The selected friend, else the caster. */
	Friend,
	/** Friends within Radius around the caster, the caster included. */
	FriendsAround,
	/** The caster. */
	Self
};

/** How the caster moves along with the spell. */
UENUM(BlueprintType)
enum class EMMOSpellMove : uint8
{
	None,
	/** Up to the target, over the ground. */
	Charge,
	/** Right behind the target. */
	Behind,
	/** Away from where the caster looks. */
	Back
};

/** Everything about one spell. Talents change a copy of it, see UMMOClassData::Resolve. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOSpell
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell") FText DisplayName;
	/** What it does in words. The interface adds the numbers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell") FText Description;
	/** Without one the interface draws Symbol. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell") TObjectPtr<UTexture2D> Icon;
	/** Index in the symbol sheet, see EMMOIcon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell") uint8 Symbol = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell") FLinearColor Color = FLinearColor::White;
	/** Montages, meshes, materials, particles, decals, lights and sounds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Spell") TObjectPtr<UMMOAbilityVisual> Visual;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reach") EMMOSpellShape Shape = EMMOSpellShape::Enemy;
	/** Distance to the target, or length of a cone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reach", meta = (Units = "cm")) float Range = 2500.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reach", meta = (Units = "cm")) float Radius = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reach", meta = (Units = "deg")) float Angle = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reach") int32 MaxTargets = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Reach") EMMOSpellMove Move = EMMOSpellMove::None;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cost") float ManaCost = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cost", meta = (Units = "s")) float Cooldown = 1.f;
	/** 0 is instant. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Cost", meta = (Units = "s")) float CastTime = 0.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") float Damage = 0.f;
	/** This part of the weapon's damage comes on top, for damage and healing alike. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") float WeaponPart = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") float Heal = 0.f;
	/** Areas can go off several times. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect", meta = (ClampMin = "1")) int32 Pulses = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect", meta = (Units = "s")) float PulseSeconds = 0.6f;
	/** Put on everybody who is hit, or healed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") TArray<FMMOStatusApply> Statuses;
	/** Put on the caster. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") TArray<FMMOStatusApply> SelfStatuses;
	/** Pushes whoever is hit away. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect", meta = (Units = "cm")) float Knockback = 0.f;
	/** This part of the damage comes back as health. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") float LifeSteal = 0.f;
	/** Additional part of the damage against somebody below 35 % health. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") float ExecuteBonus = 0.f;
	/** Additional part of the damage from behind. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") float BehindBonus = 0.f;
	/** Takes harmful statuses off the friends it reaches. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") bool bCleanses = false;

	/**
	 * More than 0: the first use takes the cast time and the mana and calls up so many missiles, which circle the caster.
	 * Every further use is free and fires one of them at the selected enemy or straight ahead; the last one starts the
	 * cooldown. See UMMOOrbComponent. The visual needs a Flight layer.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect", meta = (ClampMin = "0", ClampMax = "12")) int32 Orbs = 0;
	/** They take the colour of the subclass. Such a visual has the gesture of the shot in its cast montages. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Effect") bool bOrbsInBranchColor = false;

	/** From the release until the blow lands or the missile leaves the hand. The montages are made for it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing", meta = (Units = "s")) float HitDelay = 0.2f;
	/** cm/s; 0 = no missile. The damage arrives with it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Timing") float FlightSpeed = 0.f;

	bool IsFriendly() const { return Shape == EMMOSpellShape::Friend || Shape == EMMOSpellShape::FriendsAround || Shape == EMMOSpellShape::Self; }
};

/** What one rank of a talent changes. */
UENUM(BlueprintType)
enum class EMMOTalentEffect : uint8
{
	/** Part of the base value more per rank, 0.1 = 10 %. */
	Damage, Heal, Radius, Range,
	/** How long statuses last, and how strong they are. */
	StatusDuration, StatusPower,
	/** Part of the base value less per rank. */
	Cooldown, CastTime, ManaCost,
	/** A number added per rank. */
	Targets, Angle, Pulses, Knockback,
	/** A part added per rank. */
	LifeSteal, Execute, Behind,
	/** Adds a status to what the spell does, or makes it stronger if it is there already. PerRank is its magnitude. */
	AddStatus, AddSelfStatus,
	/** Missiles more per rank, for spells with Orbs. */
	Orbs
};

USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOClassTalent
{
	GENERATED_BODY()

	/** For savegames. Must be unique within the class. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent") uint8 Symbol = 0;
	/** Which spell it changes; -1 all spells of the class. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent") int32 Spell = -1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent") EMMOTalentEffect Effect = EMMOTalentEffect::Damage;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent") float PerRank = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent", meta = (ClampMin = "1", ClampMax = "9")) int32 MaxRank = 3;
	/** For AddStatus and AddSelfStatus. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent") FMMOStatusApply Status;
	/** Ids of the talents that lead here: one of them must have RequiredRank, whichever way the player came. Empty: a root of the tree. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent|Tree") TArray<FName> Requires;
	/** A talent with a lower MaxRank must be full. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent|Tree", meta = (ClampMin = "1", ClampMax = "9")) int32 RequiredRank = 2;
	/** Where it is drawn: X = 0 (left) to 6 (right), in half places; Y = row from the top. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent|Tree") FIntPoint Place = FIntPoint(0, 0);
	/** In addition so many points must be spent in the branch before. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Talent|Tree") int32 NeedsPoints = 0;
};

/** A subclass with a talent tree of its own. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOClassBranch
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Branch") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Branch") FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Branch") uint8 Symbol = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Branch") FLinearColor Color = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Branch") TArray<FMMOClassTalent> Talents;
	/** Its part of the second bar: buffs and curses, up to MaxBuffs. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Branch") TArray<FMMOSpell> Buffs;
};

/** A class: five spells and three subclasses. It is chosen when a character is created. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOClassData : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	/** For savegames. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") uint8 Symbol = 0;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") FLinearColor Color = FLinearColor::White;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") TArray<EMMOWeaponStyle> WeaponStyles;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") TArray<FMMOSpell> Spells;
	/** The second bar begins with these, for every subclass; up to MaxBuffs. The current subclass adds its own. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") TArray<FMMOSpell> Buffs;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Class") TArray<FMMOClassBranch> Branches;

	/** Everything a class can cast has one number: 0-7 Spells, 8-11 Buffs, then four for each branch. */
	enum : int32 { MaxSpells = 8, MaxBuffs = 4, MaxBranches = 3, PerClass = MaxSpells + MaxBuffs * (1 + MaxBranches) };
	const FMMOSpell* GetBase(int32 Index) const;
	/** Slots of the second bar for a subclass. */
	int32 NumBuffs(int32 Branch) const;
	/** Slots 0-7 are the first bar, from 8 on the second. INDEX_NONE if there is nothing. */
	int32 IndexOfSlot(int32 Slot, int32 Branch) const;

	int32 NumTalents() const;
	/** Talents are numbered through all branches. */
	const FMMOClassTalent* GetTalent(int32 Index, int32* OutBranch = nullptr) const;
	/** Number of a talent in a branch by its id, or INDEX_NONE. */
	int32 FindTalent(int32 Branch, FName TalentId) const;
	/** The spell with the talents applied. Ranks has one entry per talent; missing ones count as 0. */
	FMMOSpell Resolve(int32 Spell, TConstArrayView<uint8> Ranks) const;
	/** What the next rank does, for the interface. */
	FText DescribeTalent(int32 Index, int32 Rank) const;
};

/** What a race is better or worse at, all the time. */
UENUM(BlueprintType)
enum class EMMORaceTrait : uint8
{
	/** Per second. */
	HealthRegen, ManaRegen,
	/** An additional part, 0.1 = 10 %. Damage counts with the weapons listed, or with all if there are none. */
	Damage, Healing, Experience,
	/** A part less. */
	DamageTaken, ControlSeconds
};

USTRUCT(BlueprintType)
struct MMOMODULE_API FMMORacePassive
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") EMMORaceTrait Type = EMMORaceTrait::HealthRegen;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") float Amount = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") TArray<EMMOWeaponStyle> Weapons;

	/** The numbers in words. */
	FText Describe() const;
};

/** A people: how tall somebody is, what they begin with, what they are good at, and two abilities of their own. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMORace
{
	GENERATED_BODY()

	/** For savegames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") FName Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") FText Description;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") uint8 Symbol = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") FLinearColor Color = FLinearColor::White;
	/** Of the body. How somebody collides and how far they reach stays the same, so nobody is harder to hit. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race", meta = (ClampMin = "0.2", ClampMax = "2")) float Scale = 1.f;
	/** Added to what everybody begins with. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") float Health = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") float Mana = 0.f;
	/** An additional part of the speed on foot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") float Speed = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") TArray<FMMORacePassive> Passives;
	/** On the first bar, behind the spells of the class. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race") TArray<FMMOSpell> Spells;

	/** Morph target of the bodies in UMMOAppearanceSet: ears, nose, chin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race|Look") FName Morph;
	/** Small folk have a larger head for their size. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race|Look", meta = (ClampMin = "0.8", ClampMax = "1.6")) float HeadSize = 1.f;
	/** Added to the build everybody chooses, 1 = from usual to heavy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race|Look", meta = (ClampMin = "-1", ClampMax = "1.5")) float Stout = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race|Look") bool bHorns = false;
	/** Colours of the skin. Empty = those of everybody. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Race|Look") TArray<FLinearColor> Skins;
};

/** All classes and races of a game. */
UCLASS(BlueprintType)
class MMOMODULE_API UMMOClassSet : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Classes") TArray<TObjectPtr<UMMOClassData>> Classes;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Races") TArray<FMMORace> Races;
};
