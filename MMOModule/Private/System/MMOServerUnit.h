// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Camera/CameraComponent.h"
#include "Characters/Unit/UnitBase.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "GameFramework/SpringArmComponent.h"
#include "Visual/MMOCrowdSubsystem.h"

namespace MMOServerUnit
{
	/** The component stays, others read its transform. Without an asset it neither ticks, animates nor draws. */
	inline void RemoveSkeleton(AUnitBase& Unit)
	{
		if (USkeletalMeshComponent* Mesh = Unit.GetMesh())
		{
			Mesh->SetComponentTickEnabled(false);
			Mesh->SetSkeletalMeshAsset(nullptr);
			// The weapon module looks for the hand socket every frame; with 250 players the warnings alone cost 28 ms.
			static bool bQuiet = false;
			if (!bQuiet && GEngine) { bQuiet = true; GEngine->Exec(Unit.GetWorld(), TEXT("Log LogSkinnedMeshComp Error")); }
		}
	}

	/**
	 * Call once a unit has begun play. Units steer around the navmesh, they are not part of it: a moving one
	 * that affects navigation makes the server rebuild tiles all the time. On a dedicated server the mesh also
	 * loses its physics bodies and its pose; hits are decided by the capsule and by Mass, never by a bone.
	 */
	inline void Reduce(AUnitBase& Unit)
	{
		Unit.ForEachComponent<UPrimitiveComponent>(false, [](UPrimitiveComponent* Part) { Part->SetCanEverAffectNavigation(false); });

		if (Unit.GetNetMode() == NM_DedicatedServer)
		{
			// Nobody looks through these. The boom alone sweeps the world once per player and frame.
			Unit.ForEachComponent<USceneComponent>(false, [](USceneComponent* Part)
			{
				if (Part->IsA<USpringArmComponent>() || Part->IsA<UCameraComponent>()) { Part->SetComponentTickEnabled(false); }
			});
		}
		if (MMOCrowd::IsWithoutSkeletons())
		{
			RemoveSkeleton(Unit);
			return;
		}
		USkeletalMeshComponent* Mesh = Unit.GetMesh();
		if (Mesh && Unit.GetNetMode() == NM_DedicatedServer)
		{
			Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mesh->KinematicBonesUpdateType = EKinematicBonesUpdateToPhysics::SkipAllBones;
			// Montages keep running, some abilities wait for their notifies.
			Mesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickMontagesWhenNotRendered;
		}
	}
}
