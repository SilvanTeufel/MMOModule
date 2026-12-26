// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Input/MMOControls.h"
#include "Misc/ConfigCacheIni.h"
#include "UI/MMOSay.h"

using MMOText::Say;

namespace
{
	const TCHAR* Section = TEXT("MMOModule.Controls");
}

const FMMOCommandInfo& FMMOControls::Info(EMMOCommand Command)
{
	// Same order as the enum.
	static const FMMOCommandInfo Table[] =
	{
		{ TEXT("Forward"), NSLOCTEXT("MMOHUD", "Forward", "Forward"), EKeys::W },
		{ TEXT("Back"), NSLOCTEXT("MMOHUD", "Backward", "Backward"), EKeys::S },
		{ TEXT("TurnLeft"), NSLOCTEXT("MMOHUD", "TurnLeft", "Turn left"), EKeys::A },
		{ TEXT("TurnRight"), NSLOCTEXT("MMOHUD", "TurnRight", "Turn right"), EKeys::D },
		{ TEXT("StrafeLeft"), NSLOCTEXT("MMOHUD", "StrafeLeft", "Strafe left"), EKeys::Q },
		{ TEXT("StrafeRight"), NSLOCTEXT("MMOHUD", "StrafeRight", "Strafe right"), EKeys::E },
		{ TEXT("Jump"), NSLOCTEXT("MMOHUD", "JumpAscend", "Jump / ascend"), EKeys::SpaceBar },
		{ TEXT("Sprint"), NSLOCTEXT("MMOHUD", "Sprint", "Sprint"), EKeys::LeftShift },
		{ TEXT("Crouch"), NSLOCTEXT("MMOHUD", "SlowDescend", "Slow / descend"), EKeys::LeftControl },
		{ TEXT("ViewMode"), NSLOCTEXT("MMOHUD", "FirstPerson", "First person"), EKeys::V },
		{ TEXT("NextTarget"), NSLOCTEXT("MMOHUD", "NextTarget", "Next target"), EKeys::Tab },
		{ TEXT("Attack"), NSLOCTEXT("MMOHUD", "AttackTarget", "Attack target"), EKeys::RightMouseButton },
		{ TEXT("Interact"), NSLOCTEXT("MMOHUD", "Interact", "Interact"), EKeys::F },
		{ TEXT("Ability1"), NSLOCTEXT("MMOHUD", "Ability1", "Ability 1"), EKeys::One },
		{ TEXT("Ability2"), NSLOCTEXT("MMOHUD", "Ability2", "Ability 2"), EKeys::Two },
		{ TEXT("Ability3"), NSLOCTEXT("MMOHUD", "Ability3", "Ability 3"), EKeys::Three },
		{ TEXT("Ability4"), NSLOCTEXT("MMOHUD", "Ability4", "Ability 4"), EKeys::Four },
		{ TEXT("Ability5"), NSLOCTEXT("MMOHUD", "Ability5", "Ability 5"), EKeys::Five },
		{ TEXT("Ability6"), NSLOCTEXT("MMOHUD", "Ability6", "Ability 6"), EKeys::Six },
		{ TEXT("Ability7"), NSLOCTEXT("MMOHUD", "Ability7", "Ability 7"), EKeys::Seven },
		{ TEXT("Ability8"), NSLOCTEXT("MMOHUD", "Ability8", "Ability 8"), EKeys::Eight },
		{ TEXT("Inventory"), NSLOCTEXT("MMOHUD", "Inventory", "Inventory"), EKeys::I },
		{ TEXT("QuestLog"), NSLOCTEXT("MMOHUD", "QuestLog", "Quest log"), EKeys::J },
		{ TEXT("Talents"), NSLOCTEXT("MMOHUD", "Talents", "Talents"), EKeys::K },
		{ TEXT("Achievements"), NSLOCTEXT("MMOHUD", "Achievements", "Achievements"), EKeys::N },
		{ TEXT("Guild"), NSLOCTEXT("MMOHUD", "Guild", "Guild"), EKeys::O },
		{ TEXT("Store"), NSLOCTEXT("MMOHUD", "Merchant", "Merchant"), EKeys::B },
		{ TEXT("Menu"), NSLOCTEXT("MMOHUD", "Menu", "Menu"), EKeys::F10 },
		{ TEXT("PartyInvite"), NSLOCTEXT("MMOHUD", "InviteToParty", "Invite to party"), EKeys::P },
		{ TEXT("PartyAccept"), NSLOCTEXT("MMOHUD", "AcceptInvitation", "Accept invitation"), EKeys::Y },
		{ TEXT("PartyLeave"), NSLOCTEXT("MMOHUD", "LeaveParty", "Leave party"), EKeys::U },
		{ TEXT("Trade"), NSLOCTEXT("MMOHUD", "RequestTrade", "Request trade"), EKeys::H },
		{ TEXT("Duel"), NSLOCTEXT("MMOHUD", "ChallengeToADuel", "Challenge to a duel"), EKeys::G },
		{ TEXT("SwitchBar"), NSLOCTEXT("MMOHUD", "SwitchAbilityBar", "Switch ability bar"), EKeys::X },
		{ TEXT("Map"), NSLOCTEXT("MMOHUD", "Map", "Map"), EKeys::M },
		{ TEXT("Professions"), NSLOCTEXT("MMOHUD", "Profession", "Profession"), EKeys::L },
	};
	static_assert(UE_ARRAY_COUNT(Table) == int32(EMMOCommand::Count));
	static const FMMOCommandInfo Nothing = { TEXT("None"), FText(), FKey() };
	if (!ensureMsgf(Command < EMMOCommand::Count, TEXT("No such command: %d"), int32(Command))) { return Nothing; }
	return Table[int32(Command)];
}

FMMOControls& FMMOControls::Get()
{
	static FMMOControls Instance;
	return Instance;
}

FMMOControls::FMMOControls()
{
	for (int32 i = 0; i < int32(EMMOCommand::Count); ++i)
	{
		const FMMOCommandInfo& Command = Info(EMMOCommand(i));
		Keys[i] = Command.DefaultKey;
		FString Name;
		if (GConfig && GConfig->GetString(Section, Command.Id, Name, GGameUserSettingsIni))
		{
			const FKey Key(*Name);
			if (Name == TEXT("None") || Key.IsValid()) { Keys[i] = Key; }
		}
	}
	if (GConfig)
	{
		GConfig->GetBool(Section, TEXT("InvertX"), bInvertX, GGameUserSettingsIni);
		GConfig->GetBool(Section, TEXT("InvertY"), bInvertY, GGameUserSettingsIni);
		GConfig->GetFloat(Section, TEXT("Sensitivity"), Sensitivity, GGameUserSettingsIni);
		Sensitivity = FMath::Clamp(Sensitivity, 0.1f, 5.f);
	}
}

FString FMMOControls::KeyText(EMMOCommand Command) const
{
	const FKey Key = GetKey(Command);
	if (!Key.IsValid()) { return TEXT("-"); }
	if (Key == EKeys::SpaceBar) { return Say(NSLOCTEXT("MMOHUD", "Space", "Space")); }
	if (Key == EKeys::LeftShift) { return Say(NSLOCTEXT("MMOHUD", "Shift", "Shift")); }
	if (Key == EKeys::LeftControl) { return Say(NSLOCTEXT("MMOHUD", "Ctrl", "Ctrl")); }
	if (Key == EKeys::LeftAlt) { return TEXT("Alt"); }
	if (Key == EKeys::RightMouseButton) { return Say(NSLOCTEXT("MMOHUD", "RightClick", "Right click")); }
	if (Key == EKeys::MiddleMouseButton) { return Say(NSLOCTEXT("MMOHUD", "WheelClick", "Wheel click")); }
	return Key.GetDisplayName(false).ToString();
}

void FMMOControls::SetKey(EMMOCommand Command, FKey Key)
{
	for (FKey& Other : Keys) { if (Other == Key) { Other = FKey(); } }
	Keys[int32(Command)] = Key;
	++Revision;
	Save();
}

void FMMOControls::ResetToDefaults()
{
	for (int32 i = 0; i < int32(EMMOCommand::Count); ++i) { Keys[i] = Info(EMMOCommand(i)).DefaultKey; }
	bInvertX = bInvertY = false;
	Sensitivity = 1.f;
	++Revision;
	Save();
}

void FMMOControls::Save()
{
	if (!GConfig) { return; }
	for (int32 i = 0; i < int32(EMMOCommand::Count); ++i)
	{
		GConfig->SetString(Section, Info(EMMOCommand(i)).Id, Keys[i].IsValid() ? *Keys[i].ToString() : TEXT("None"), GGameUserSettingsIni);
	}
	GConfig->SetBool(Section, TEXT("InvertX"), bInvertX, GGameUserSettingsIni);
	GConfig->SetBool(Section, TEXT("InvertY"), bInvertY, GGameUserSettingsIni);
	GConfig->SetFloat(Section, TEXT("Sensitivity"), Sensitivity, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}

bool FMMOControls::CanBind(const FKey& Key)
{
	return Key.IsValid() && !Key.IsAxis1D() && !Key.IsAxis2D() && !Key.IsAxis3D() && !Key.IsTouch()
		&& Key != EKeys::LeftMouseButton && Key != EKeys::Escape;
}
