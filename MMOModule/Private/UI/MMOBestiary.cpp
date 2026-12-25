// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOBestiary.h"
#include "GameFramework/Actor.h"

const FMMOMobInfo* UMMOBestiary::Find(const AActor* Unit) const
{
	for (UClass* Class = Unit ? Unit->GetClass() : nullptr; Class; Class = Class->GetSuperClass())
	{
		if (const FMMOMobInfo* Info = Mobs.Find(TSoftClassPtr<AActor>(Class))) { return Info; }
	}
	return nullptr;
}
