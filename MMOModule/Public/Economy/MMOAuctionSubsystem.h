// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Economy/MMOAuctionTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "MMOAuctionSubsystem.generated.h"

class AMMOPlayerCharacter;

/**
 * The auction house of the server. Things for sale leave the bag of the seller at once and stay here until they are bought,
 * taken back or have expired. Whatever is owed to somebody waits as mail, so nobody has to be online. The book is
 * written through the persistence provider after every deal, together with the character that made it.
 */
UCLASS()
class MMOMODULE_API UMMOAuctionSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	static UMMOAuctionSubsystem* Get(const UObject* Context);
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;

	static constexpr int32 MaxOffers = 20;
	static constexpr int32 MaxPrice = 1000000;
	static constexpr int32 PerPage = 8;

	/** All of these run on the server and say why not. */
	bool Sell(AMMOPlayerCharacter& Who, EMMOAuctionSource Source, int32 BagIndex, FName ItemId, int32 Count, int32 Price, FText& OutWhy);
	bool Buy(AMMOPlayerCharacter& Who, const FGuid& Id, int32 PriceSeen, FText& OutWhy);
	bool Withdraw(AMMOPlayerCharacter& Who, const FGuid& Id, FText& OutWhy);
	/** What fits. */
	int32 Collect(AMMOPlayerCharacter& Who, FText& OutWhy);

	void Read(const AMMOPlayerCharacter& Who, EMMOAuctionPage Page, int32 Index, TArray<FMMOAuctionView>& Out, int32& OutPages) const;
	TArray<FMMOAuctionMail> GetMail(const AMMOPlayerCharacter& Who) const;

	const FMMOAuctionBook& GetBook() const { return Book; }
	bool IsLoaded() const { return bLoaded; }
	/** Moves what has run out into the mail. Hours are for tests: as if so much more time had passed. */
	void Expire(float Hours = 0.f);

private:
	FMMOAuctionBook Book;
	bool bLoaded = false;
	UPROPERTY(Transient) TObjectPtr<UObject> Provider;
	FTimerHandle ExpireTimer;

	void Save(AMMOPlayerCharacter* With);
	static FGuid KeyOf(const AMMOPlayerCharacter& Who);
};
