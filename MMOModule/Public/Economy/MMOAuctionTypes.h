// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "MMOAuctionTypes.generated.h"

/** Something for sale. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOAuction
{
	GENERATED_BODY()

	UPROPERTY() FGuid Id;
	/** Character. */
	UPROPERTY() FGuid Seller;
	UPROPERTY() FString SellerName;
	UPROPERTY() FName ItemId;
	UPROPERTY() int32 Count = 1;
	/** For all of it. */
	UPROPERTY() int32 Price = 1;
	/** UTC. */
	UPROPERTY() FDateTime Ends;
};

UENUM()
enum class EMMOMailReason : uint8 { Sold, Expired, Withdrawn };

/** Waits at the auction house for its owner, who may be offline. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOAuctionMail
{
	GENERATED_BODY()

	UPROPERTY() FGuid Owner;
	UPROPERTY() EMMOMailReason Reason = EMMOMailReason::Sold;
	/** What was sold, or comes back. */
	UPROPERTY() FName ItemId;
	UPROPERTY() int32 Count = 1;
	UPROPERTY() int32 Gold = 0;
};

/** Everything an auction house knows. */
USTRUCT(BlueprintType)
struct MMOMODULE_API FMMOAuctionBook
{
	GENERATED_BODY()

	UPROPERTY() TArray<FMMOAuction> Offers;
	UPROPERTY() TArray<FMMOAuctionMail> Mail;
};

/** The file of it. */
UCLASS()
class MMOMODULE_API UMMOAuctionSave : public USaveGame
{
	GENERATED_BODY()

public:
	UPROPERTY() FMMOAuctionBook Book;
};

/** Pages of the auction window. */
UENUM()
enum class EMMOAuctionPage : uint8 { All, Weapons, Armor, Jewelry, Materials, Supplies, Mine, Count UMETA(Hidden) };

/** Where a thing lies that is put up for sale. */
UENUM()
enum class EMMOAuctionSource : uint8 { Bag, Material, Supply };

/** One line as the interface gets it. */
USTRUCT()
struct MMOMODULE_API FMMOAuctionView
{
	GENERATED_BODY()

	UPROPERTY() FGuid Id;
	UPROPERTY() FString Seller;
	UPROPERTY() FName ItemId;
	UPROPERTY() int32 Count = 1;
	UPROPERTY() int32 Price = 1;
	UPROPERTY() uint8 Hours = 0;
	UPROPERTY() bool bMine = false;
};
