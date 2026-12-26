// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"

class AActor;

class FMMOModule : public IModuleInterface
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	/**
	 * Subscriber for UMassActorBindingComponent::OnMassArchetypeBuilding.
	 *
	 * That static delegate exists purely so external plugins can extend a unit's archetype
	 * without touching RTSUnitTemplate — it is broadcast from BuildArchetypeAndSharedValues
	 * before CreateArchetype, and had zero subscribers before this one. Adding fragments here
	 * means they are in the archetype from creation, avoiding an archetype move later.
	 */
	static void OnMassArchetypeBuilding(AActor* Owner, TArray<const UScriptStruct*>& FragmentsAndTags);

	FDelegateHandle ArchetypeBuildingHandle;
	FDelegateHandle TearDownHandle;
};
