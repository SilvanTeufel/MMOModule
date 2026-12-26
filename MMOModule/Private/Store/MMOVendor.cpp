// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Store/MMOVendor.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Quests/MMOQuestTypes.h"
#include "Quests/MMOQuestTextLibrary.h"
#include "Quests/MMOQuestTextService.h"
#include "Components/SphereComponent.h"
#include "Components/StaticMeshComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/DataTable.h"
#include "MMOLog.h"

AMMOVendor::AMMOVendor()
{
	PrimaryActorTick.bCanEverTick = false;
	bReplicates = true; // so the owning client can resolve CurrentVendor and read ItemsForSale

	Trigger = CreateDefaultSubobject<USphereComponent>(TEXT("Trigger"));
	SetRootComponent(Trigger);
	Trigger->InitSphereRadius(InteractionRadius);
	Trigger->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	Trigger->SetGenerateOverlapEvents(true);

	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	Body->SetupAttachment(Trigger);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	// A default cylinder so a placed vendor is visible out of the box (referencing engine content only).
	static ConstructorHelpers::FObjectFinder<UStaticMesh> MeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (MeshFinder.Succeeded())
	{
		Body->SetStaticMesh(MeshFinder.Object);
		Body->SetRelativeScale3D(FVector(1.f, 1.f, 1.8f));
	}

	VendorName = NSLOCTEXT("MMO", "DefaultVendorName", "Merchant");
}

void AMMOVendor::BeginPlay()
{
	Super::BeginPlay();

	Trigger->SetSphereRadius(InteractionRadius);

	// Overlaps are authoritative — only bind on the server so the CurrentVendor write is server-driven.
	if (HasAuthority())
	{
		Trigger->OnComponentBeginOverlap.AddDynamic(this, &AMMOVendor::OnTriggerBegin);
		Trigger->OnComponentEndOverlap.AddDynamic(this, &AMMOVendor::OnTriggerEnd);
	}
}

void AMMOVendor::OnTriggerBegin(UPrimitiveComponent* /*OverlappedComp*/, AActor* OtherActor, UPrimitiveComponent* /*OtherComp*/,
	int32 /*OtherBodyIndex*/, bool /*bFromSweep*/, const FHitResult& /*Sweep*/)
{
	if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(OtherActor))
	{
		Player->SetCurrentVendor(this);
		UE_LOG(LogMMO, Log, TEXT("Vendor '%s' entered by %s (%d items)."), *VendorName.ToString(),
			*Player->GetName(), ItemsForSale.Num());
	}
}

void AMMOVendor::OnTriggerEnd(UPrimitiveComponent* /*OverlappedComp*/, AActor* OtherActor, UPrimitiveComponent* /*OtherComp*/,
	int32 /*OtherBodyIndex*/)
{
	if (AMMOPlayerCharacter* Player = Cast<AMMOPlayerCharacter>(OtherActor))
	{
		// Only clear if we are still the player's vendor (avoid stomping a vendor they just walked into).
		if (Player->GetCurrentVendor() == this)
		{
			Player->SetCurrentVendor(nullptr);
		}
	}
}

void AMMOVendor::BakeQuestTexts()
{
	if (!QuestTable)
	{
		UE_LOG(LogMMO, Warning, TEXT("BakeQuestTexts: no QuestTable set on %s."), *GetName());
		return;
	}

	// Honour the configured text mode when a service exists (PIE / a live game instance); a pure editor
	// world has no subsystem, so fall back to the deterministic template. Runtime play always uses the
	// configured LLM path — this button is the offline "bake once" convenience.
	UMMOQuestTextService* Service = UMMOQuestTextService::Get(this);
	QuestTable->Modify();

	int32 Count = 0;
	for (const FName QuestId : QuestsForOffer)
	{
		const FMMOQuestDef* Row = QuestTable->FindRow<FMMOQuestDef>(QuestId, TEXT("BakeRead"));
		if (!Row)
		{
			UE_LOG(LogMMO, Warning, TEXT("BakeQuestTexts: quest '%s' not found in table."), *QuestId.ToString());
			continue;
		}
		FMMOQuestGenContext Ctx;
		Ctx.QuestId = QuestId;
		Ctx.KillCount = Row->Objective.Count;
		Ctx.EnemyLabel = Row->Objective.EnemyLabel.ToString();
		Ctx.Theme = Row->Theme.ToString();
		Ctx.RewardGold = Row->RewardGold;

		TWeakObjectPtr<UDataTable> WeakTable(QuestTable);
		auto WriteBack = [WeakTable, QuestId](bool /*bSuccess*/, const FText& Title, const FText& Desc)
		{
			if (UDataTable* T = WeakTable.Get())
			{
				if (FMMOQuestDef* R = T->FindRow<FMMOQuestDef>(QuestId, TEXT("BakeWrite")))
				{
					R->Title = Title;
					R->Description = Desc;
					T->MarkPackageDirty();
					UE_LOG(LogMMO, Log, TEXT("Baked quest '%s': \"%s\""), *QuestId.ToString(), *Title.ToString());
				}
			}
		};

		if (Service)
		{
			Service->GenerateText(Ctx, FOnMMOQuestTextReady::CreateLambda(WriteBack));
		}
		else
		{
			FText Title, Desc;
			UMMOQuestTextLibrary::MakeTemplateText(Ctx, Title, Desc);
			WriteBack(false, Title, Desc);
		}
		++Count;
	}
	UE_LOG(LogMMO, Log, TEXT("BakeQuestTexts: processed %d quest(s). Save the DataTable to persist."), Count);
}
