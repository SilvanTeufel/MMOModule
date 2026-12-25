// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Input/MMOControls.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	const TCHAR* Section = TEXT("MMOModule.Controls");
}

const FMMOCommandInfo& FMMOControls::Info(EMMOCommand Command)
{
	// Same order as the enum.
	static const FMMOCommandInfo Table[] =
	{
		{ TEXT("Forward"), TEXT("Vorwärts"), EKeys::W },
		{ TEXT("Back"), TEXT("Rückwärts"), EKeys::S },
		{ TEXT("TurnLeft"), TEXT("Links drehen"), EKeys::A },
		{ TEXT("TurnRight"), TEXT("Rechts drehen"), EKeys::D },
		{ TEXT("StrafeLeft"), TEXT("Seitwärts links"), EKeys::Q },
		{ TEXT("StrafeRight"), TEXT("Seitwärts rechts"), EKeys::E },
		{ TEXT("Jump"), TEXT("Springen / steigen"), EKeys::SpaceBar },
		{ TEXT("Sprint"), TEXT("Rennen"), EKeys::LeftShift },
		{ TEXT("Crouch"), TEXT("Langsam / sinken"), EKeys::LeftControl },
		{ TEXT("ViewMode"), TEXT("Ich-Ansicht"), EKeys::V },
		{ TEXT("NextTarget"), TEXT("Nächstes Ziel"), EKeys::Tab },
		{ TEXT("Attack"), TEXT("Ziel angreifen"), EKeys::RightMouseButton },
		{ TEXT("Interact"), TEXT("Interagieren"), EKeys::F },
		{ TEXT("Ability1"), TEXT("Fähigkeit 1"), EKeys::One },
		{ TEXT("Ability2"), TEXT("Fähigkeit 2"), EKeys::Two },
		{ TEXT("Ability3"), TEXT("Fähigkeit 3"), EKeys::Three },
		{ TEXT("Ability4"), TEXT("Fähigkeit 4"), EKeys::Four },
		{ TEXT("Ability5"), TEXT("Fähigkeit 5"), EKeys::Five },
		{ TEXT("Ability6"), TEXT("Fähigkeit 6"), EKeys::Six },
		{ TEXT("Inventory"), TEXT("Inventar"), EKeys::I },
		{ TEXT("QuestLog"), TEXT("Questlog"), EKeys::J },
		{ TEXT("Talents"), TEXT("Talente"), EKeys::K },
		{ TEXT("Achievements"), TEXT("Erfolge"), EKeys::N },
		{ TEXT("Guild"), TEXT("Gilde"), EKeys::O },
		{ TEXT("Store"), TEXT("Händler"), EKeys::B },
		{ TEXT("Menu"), TEXT("Menü"), EKeys::F10 },
		{ TEXT("PartyInvite"), TEXT("Gruppe einladen"), EKeys::P },
		{ TEXT("PartyAccept"), TEXT("Einladung annehmen"), EKeys::Y },
		{ TEXT("PartyLeave"), TEXT("Gruppe verlassen"), EKeys::U },
		{ TEXT("Trade"), TEXT("Handel anfragen"), EKeys::H },
		{ TEXT("Duel"), TEXT("Duell fordern"), EKeys::G },
		{ TEXT("SwitchBar"), TEXT("Fähigkeitsleiste wechseln"), EKeys::X },
		{ TEXT("Map"), TEXT("Karte"), EKeys::M },
	};
	static_assert(UE_ARRAY_COUNT(Table) == int32(EMMOCommand::Count));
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
	if (Key == EKeys::SpaceBar) { return TEXT("Leertaste"); }
	if (Key == EKeys::LeftShift) { return TEXT("Umschalt"); }
	if (Key == EKeys::LeftControl) { return TEXT("Strg"); }
	if (Key == EKeys::LeftAlt) { return TEXT("Alt"); }
	if (Key == EKeys::RightMouseButton) { return TEXT("Rechtsklick"); }
	if (Key == EKeys::MiddleMouseButton) { return TEXT("Mausrad-Klick"); }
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
