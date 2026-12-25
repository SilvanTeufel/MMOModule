// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Persistence/MMORoster.h"

/** FChar only knows the letters without accents. */
static TCHAR Upper(TCHAR C)
{
	const bool bAccent = C >= 0xE0 && C <= 0xFE && C != 0xF7;
	return bAccent ? TCHAR(C - 0x20) : FChar::ToUpper(C);
}

FString FMMORoster::CleanName(const FString& Wanted)
{
	FString Name;
	for (const TCHAR C : Wanted)
	{
		const bool bJoint = C == TEXT(' ') || C == TEXT('-') || C == TEXT('\'');
		const bool bAfterLetter = Name.Len() && FChar::IsAlpha(Name[Name.Len() - 1]);
		if (FChar::IsAlpha(C)) { Name.AppendChar(bAfterLetter ? C : Upper(C)); }
		else if (!bJoint) { return FString(); }
		else if (bAfterLetter) { Name.AppendChar(C); }
	}
	while (Name.Len() && !FChar::IsAlpha(Name[Name.Len() - 1])) { Name.LeftChopInline(1); }
	return Name.Len() >= 3 && Name.Len() <= 16 ? Name : FString();
}

FString FMMORoster::SuggestName()
{
	static const TCHAR* First[] = { TEXT("Al"), TEXT("Bren"), TEXT("Cor"), TEXT("Dar"), TEXT("El"), TEXT("Fen"), TEXT("Gar"), TEXT("Hal"), TEXT("Is"), TEXT("Kor"), TEXT("Lun"), TEXT("Mor"), TEXT("Nor"), TEXT("Or"), TEXT("Ral"), TEXT("Syl"), TEXT("Tar"), TEXT("Val") };
	static const TCHAR* Middle[] = { TEXT("a"), TEXT("e"), TEXT("i"), TEXT("o"), TEXT("ia"), TEXT("ea") };
	static const TCHAR* Last[] = { TEXT("dor"), TEXT("mir"), TEXT("na"), TEXT("ric"), TEXT("wen"), TEXT("thas"), TEXT("lis"), TEXT("gorn"), TEXT("ra"), TEXT("vin") };
	return FString(First[FMath::RandHelper(UE_ARRAY_COUNT(First))]) + Middle[FMath::RandHelper(UE_ARRAY_COUNT(Middle))] + Last[FMath::RandHelper(UE_ARRAY_COUNT(Last))];
}
