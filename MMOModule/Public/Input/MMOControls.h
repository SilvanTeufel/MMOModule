// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

/** Everything a key can do. Each command is one button, so any of them can sit on any key. */
enum class EMMOCommand : uint8
{
	Forward, Back, TurnLeft, TurnRight, StrafeLeft, StrafeRight, Jump, Sprint, Crouch, ViewMode,
	NextTarget, Attack, Interact, Ability1, Ability2, Ability3, Ability4, Ability5, Ability6, Ability7, Ability8,
	Inventory, QuestLog, Talents, Achievements, Guild, Store, Menu,
	PartyInvite, PartyAccept, PartyLeave, Trade, Duel, SwitchBar, Map, Professions,
	Count
};

struct FMMOCommandInfo
{
	/** Name in the settings file. */
	const TCHAR* Id;
	FText Label;
	FKey DefaultKey;
};

/** Key bindings and mouse settings of this computer. Kept in GameUserSettings.ini, never sent anywhere. */
class MMOMODULE_API FMMOControls
{
public:
	static FMMOControls& Get();
	static const FMMOCommandInfo& Info(EMMOCommand Command);

	FKey GetKey(EMMOCommand Command) const { return Keys[int32(Command)]; }
	/** "F", "Space" or "-" when unbound. */
	FString KeyText(EMMOCommand Command) const;

	/** One key does one thing: whoever had it before loses it. */
	void SetKey(EMMOCommand Command, FKey Key);
	void ResetToDefaults();
	void Save();

	bool bInvertX = false;
	bool bInvertY = false;
	float Sensitivity = 1.f;

	/** Changes with every new binding, so that each player controller knows when to rebuild its input. */
	int32 GetRevision() const { return Revision; }

	/** The left button turns the camera, selects and strikes; Escape always opens the menu. */
	static bool CanBind(const FKey& Key);

private:
	FMMOControls();
	FKey Keys[int32(EMMOCommand::Count)];
	int32 Revision = 1;
};
