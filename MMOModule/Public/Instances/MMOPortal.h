// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MMOPortal.generated.h"

UENUM(BlueprintType)
enum class EMMOPortalKind : uint8
{
	/** Into the dungeon Target. */
	Dungeon,
	/** Opens the arena window. */
	Arena,
	/** Out of the instance it stands in. */
	Exit,
	/** Not a gate but a board, for instance in an inn: opens the search for a group. */
	GroupBoard,
	/** The guild master: opens the guild window. */
	Guild,
	/** The counter of the auction house. */
	Auction,
	/** The craft master: teaches the professions. */
	Trainer
};

/** A gate that the interact key uses. */
UCLASS(Blueprintable)
class MMOMODULE_API AMMOPortal : public AActor
{
	GENERATED_BODY()

public:
	AMMOPortal();
	virtual void BeginPlay() override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal") EMMOPortalKind Kind = EMMOPortalKind::Dungeon;
	/** AMMOInstance::Kind of the dungeon. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal") FName Target;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal") FText DisplayName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal", meta = (Units = "cm")) float InteractRadius = 400.f;

	/** Heard near by, a loop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal") TObjectPtr<class USoundBase> HumSound;
	/** For the one who goes through. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Portal") TObjectPtr<class USoundBase> EnterSound;

	static AMMOPortal* FindNear(const AActor& Who, EMMOPortalKind Kind, float Slack);

protected:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Portal") TObjectPtr<USceneComponent> Root;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Portal") TObjectPtr<UStaticMeshComponent> Frame;
	/** The moving surface. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Portal") TObjectPtr<UStaticMeshComponent> Surface;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Portal") TObjectPtr<class UAudioComponent> Hum;
};
