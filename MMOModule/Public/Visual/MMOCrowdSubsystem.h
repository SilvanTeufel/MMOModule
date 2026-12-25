// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "MMOCrowdSubsystem.generated.h"

class AMMOPlayerCharacter;
class UInstancedStaticMeshComponent;
class UMMOCrowdBodyComponent;
class UMMOCrowdLook;

namespace MMOCrowd
{
	/** MMO.Crowd.Mode 3: nobody has a skeletal mesh, neither on the clients nor on the server. Set it at start. */
	MMOMODULE_API bool IsWithoutSkeletons();
	/** Mobs with a UMMOCrowdBodyComponent are always instances, except in mode 0. */
	MMOMODULE_API bool AreMobsBaked();
}

/**
 * Draws distant players, and all mobs with a UMMOCrowdBodyComponent, as instances of one vertex-animated mesh instead
 * of one skeletal mesh each. The nearest players, and always the own character, stay skeletal. Client side; a dedicated server never creates it.
 */
UCLASS()
class MMOMODULE_API UMMOCrowdSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 NumCustomData = 12;

	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	void AddBody(UMMOCrowdBodyComponent* Body);
	void RemoveBody(UMMOCrowdBodyComponent* Body);
	int32 GetNumInstanced() const { return NumInstanced; }

private:
	struct FBatch
	{
		TArray<FTransform> Transforms;
		TArray<float> Data;
		TArray<float> Sent;
	};

	UPROPERTY(Transient)
	TObjectPtr<AActor> Holder;

	UPROPERTY(Transient)
	TMap<TObjectPtr<UMMOCrowdLook>, TObjectPtr<UInstancedStaticMeshComponent>> Meshes;

	TMap<const UMMOCrowdLook*, FBatch> Batches;
	int32 NumInstanced = 0;

	TArray<TWeakObjectPtr<UMMOCrowdBodyComponent>> Bodies;
	void AddMobs(float DeltaTime);
	void Flush();

	/** No fog of war in a zone: nobody lifts it for a team of one, and the host hides every unit inside it. */
	void LiftFog(AActor* Actor);
	FDelegateHandle SpawnHandle;
	bool bZone = false;
};
