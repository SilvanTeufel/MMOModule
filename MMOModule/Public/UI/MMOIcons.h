// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

/** Cells of the symbol sheet T_MMO_Icons, row by row, eight per row and sixteen rows. */
enum class EMMOIcon : uint8
{
	Cap, Helm, Hood, HornedHelm, Jerkin, Plate, Glove, Gauntlet,
	Necklace, Ring, Belt, PouchBelt, Sword, Staff, Bow, Gun,
	Fist, Trousers, Badge, Potion, Coin, Bag, Scroll, Star,
	Trophy, Shield, Gear, Bolt, Slash, Shockwave, Heal, HeavyShot,
	Lock, Close, Plus, Minus, Check, Arrow, Skull, Horse,
	Heart, Drop, Exclamation, Trade, Duel, Party, Eye, Target,
	Hourglass, Home, Quit, Reset, Mouse, Boot, Cross, Dot,
	Stun, Sleep, Root, Slow, Blood, Flame, Poison, Leaf,
	Bubble, Might, Swift, Crack, Thorns, Shout, Dagger, Scepter,
	SwordShield, Fireball, IceLance, FrostNova, Gust, Meteor, Whirl, Rend,
	Charge, Execute, AimedShot, FanShot, BleedArrow, RootArrow, ArrowRain, Bash,
	Wall, Quake, ShieldThrow, Backstab, BladeFan, PoisonBlade, SleepPowder, ShadowStep,
	Renew, HolyLight, Slumber, HealCircle, TopHat, Visor, Boiler, PowerArmor,
	Radius, Range, Crown, Drops, SandGlass, Orbs, Hammer, Moon,
	Guard, Vigor, Insight, Haste, Feeble, Wound, Mark, Curse,
	Aura, Wolf, Bandit, Treant, Boss, Banner, Swap, Person,
	Count
};

enum class EMMOWeaponStyle : uint8;

/** The symbol for a kind of weapon. */
EMMOIcon MMOWeaponIcon(EMMOWeaponStyle Style);
