// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "UI/MMOHUD.h"
#include "TextureResource.h"
#include "Abilities/MMOGameplayAbility.h"
#include "CanvasItem.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "EngineUtils.h"
#include "GAS/AttributeSetBase.h"
#include "Instances/MMOInstance.h"
#include "Instances/MMOPortal.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Party/MMOPartyComponent.h"
#include "Quests/MMOQuestComponent.h"
#include "Store/MMOVendor.h"
#include "UI/MMOHUDText.h"
#include "UI/MMOIcons.h"
#include "World/MMOMap.h"
#include "World/MMOMount.h"
#include "World/MMORailway.h"
#include "World/MMOTrain.h"

using namespace MMOHUDText;

namespace
{
	const FLinearColor FoeDot(1.f, 0.2f, 0.12f), MateDot(0.3f, 0.65f, 1.f), PeerDot(0.55f, 0.85f, 0.55f);
}

/** One view of the map: a square on the screen and what it covers of the world. */
struct FMMOMapView
{
	float X = 0.f, Y = 0.f, Size = 0.f;
	FVector2D Center = FVector2D::ZeroVector;
	/** World units from the middle to the edge. */
	double Reach = 1.0;
	bool bRound = false;

	/** False if it lies outside. bClamp keeps it at the edge instead. */
	bool Project(const FVector& World, FVector2D& Out, bool bClamp = false) const
	{
		FVector2D At = (FVector2D(World) - Center) / Reach;
		const double Far = bRound ? At.Size() : At.GetAbsMax();
		if (Far > 0.94)
		{
			if (!bClamp) { return false; }
			At *= 0.94 / Far;
		}
		Out = FVector2D(X, Y) + (At + FVector2D(1.0)) * Size * 0.5;
		return true;
	}
};

void AMMOHUD::ToggleMap()
{
	const bool bOpen = !bMapOpen;
	CloseWindows();
	bMapOpen = bOpen;
	MapZoom = 1.f;
	MapCenter = FVector2D::ZeroVector;
}

void AMMOHUD::ZoomMap(float Steps)
{
	MapZoom = FMath::Clamp(MapZoom * FMath::Pow(1.25f, Steps), 1.f, 8.f);
}

void AMMOHUD::DrawArrow(const FVector2D& At, float Yaw, float Size, const FLinearColor& Color)
{
	auto Point = [&](double Along, double Across)
	{
		const FVector2D P(Along, Across);
		return (At + P.GetRotated(Yaw) * Size) * UnitScale;
	};
	// First a dark one, slightly larger, so that it stands out from any ground.
	for (const float Grow : { 1.35f, 1.f })
	{
		const FLinearColor C = Grow > 1.f ? FLinearColor(0.f, 0.f, 0.f, 0.85f) : Color;
		for (const double Side : { 1.0, -1.0 })
		{
			FCanvasTriangleItem Half(Point(Grow, 0.0), Point(-0.8 * Grow, 0.7 * Side * Grow), Point(-0.4 * Grow, 0.0), Canvas->DefaultTexture->GetResource());
			Half.SetColor(C);
			Half.BlendMode = SE_BLEND_Translucent;
			Canvas->DrawItem(Half);
		}
	}
}

void AMMOHUD::DrawMapView(AMMOPlayerCharacter* Player, const FMMOMapView& View, bool bNames)
{
	UTexture* Picture = nullptr;
	FBox2D Bounds;
	const bool bAway = Player->GetInstance() != nullptr; // dungeons and arenas lie off the map
	const AMMOMap* Map = AMMOMap::Get(GetWorld());
	if (!bAway && AMMOMap::Find(GetWorld(), Picture, Bounds) && Picture && MapMaterial)
	{
		TObjectPtr<UMaterialInstanceDynamic>& Look = MapLooks[View.bRound ? 0 : 1];
		if (!Look) { Look = UMaterialInstanceDynamic::Create(MapMaterial, this); }
		const FVector2D Whole = Bounds.GetSize(), From = (View.Center - FVector2D(View.Reach) - Bounds.Min) / Whole, To = (View.Center + FVector2D(View.Reach) - Bounds.Min) / Whole;
		Look->SetTextureParameterValue(TEXT("Picture"), Picture);
		Look->SetVectorParameterValue(TEXT("Window"), FLinearColor(From.X, From.Y, To.X - From.X, To.Y - From.Y));
		Look->SetScalarParameterValue(TEXT("Round"), View.bRound ? 1.f : 0.f);
		FCanvasTileItem Item(FVector2D(View.X, View.Y) * UnitScale, Look->GetRenderProxy(), FVector2D(View.Size) * UnitScale, FVector2D::ZeroVector, FVector2D::UnitVector);
		Canvas->DrawItem(Item);
	}

	FVector2D At;
	// Names are written last, the important ones first, and none over another: closer up there is room for all.
	struct FName2 { FString Name; FVector2D At; float Size; FLinearColor Color; int32 Rank; };
	TArray<FName2> Names;
	auto Mark = [&](const FVector& Where, EMMOIcon Symbol, float Size, const FLinearColor& Color, const FString& Name, bool bClamp = false, int32 Rank = 3)
	{
		if (!View.Project(Where, At, bClamp)) { return; }
		Icon(EMMOIcon::Dot, At.X - Size * 0.62f, At.Y - Size * 0.62f, Size * 1.24f, FLinearColor(0.f, 0.f, 0.f, 0.75f));
		Icon(Symbol, At.X - Size * 0.5f, At.Y - Size * 0.5f, Size, Color);
		if (bNames && !Name.IsEmpty()) { Names.Add({ Name, At + FVector2D(0.0, Size * 0.55), 8.5f, Color, Rank }); }
	};
	const float Big = bNames ? 24.f : 17.f;
	if (!bAway)
	{
		if (Map)
		{
			for (const FMMOMapLabel& Label : Map->Labels)
			{
				const FVector Where = Map->GetActorLocation() + Label.Location;
				if (Label.Symbol != 255) { Mark(Where, EMMOIcon(Label.Symbol), Big, Label.Color, Label.Text.ToString()); }
				else if (bNames && View.Project(Where, At)) { Names.Add({ Label.Text.ToString(), At - FVector2D(0.0, 8.0), 12.f, Label.Color, 0 }); }
			}
		}
		for (TActorIterator<AMMORailway> It(GetWorld()); It; ++It)
		{
			// The line itself, in pieces.
			const double Length = It->GetLength();
			FVector2D Last;
			bool bLast = false;
			for (double D = 0.0; bNames && D <= Length; D += 900.0)
			{
				const bool bIn = View.Project(It->GetPoint(D), At);
				if (bIn && bLast) { DrawLine(Last.X * UnitScale, Last.Y * UnitScale, At.X * UnitScale, At.Y * UnitScale, FLinearColor(0.12f, 0.08f, 0.05f, 0.9f), 2.2f * UnitScale); }
				Last = At;
				bLast = bIn;
			}
			for (const FMMORailStation& Station : It->Stations) { Mark(It->GetActorTransform().TransformPosition(Station.Location), EMMOIcon::Home, Big * 0.9f, FLinearColor(1.f, 0.75f, 0.35f), Station.DisplayName.ToString(), false, 2); }
		}
		for (TActorIterator<AMMOTrain> It(GetWorld()); It; ++It) { Mark(It->GetActorLocation(), EMMOIcon::Gear, Big, FLinearColor(1.f, 0.55f, 0.15f), Say(NSLOCTEXT("MMOHUD", "Train", "Train")), false, 2); }
	}
	for (TActorIterator<AMMOPortal> It(GetWorld()); It; ++It)
	{
		Mark(It->GetActorLocation(), It->Kind == EMMOPortalKind::Arena ? EMMOIcon::Duel : It->Kind == EMMOPortalKind::Exit ? EMMOIcon::Quit : It->Kind == EMMOPortalKind::Guild ? EMMOIcon::Shield : It->Kind == EMMOPortalKind::GroupBoard ? EMMOIcon::Party : It->Kind == EMMOPortalKind::Auction ? EMMOIcon::Coin : It->Kind == EMMOPortalKind::Trainer ? EMMOIcon::Gear : EMMOIcon::Skull, Big, FLinearColor(0.75f, 0.5f, 1.f), It->DisplayName.ToString(), false, 1);
	}
	for (TActorIterator<AMMOVendor> It(GetWorld()); It; ++It) { Mark(It->GetActorLocation(), It->bContractBoard ? EMMOIcon::Scroll : EMMOIcon::Coin, Big * 0.8f, FLinearColor(1.f, 0.82f, 0.3f), FString()); }

	for (TActorIterator<AUnitBase> It(GetWorld()); It; ++It)
	{
		const AUnitBase* Unit = *It;
		if (Unit == Player || !Unit->Attributes || Unit->Attributes->GetHealth() <= 0.f || !View.Project(Unit->GetActorLocation(), At)) { continue; }
		const bool bPlayer = Unit->IsA<AMMOPlayerCharacter>();
		const FLinearColor Color = UMMOGameplayAbility::IsHostile(Player, Unit) ? FoeDot : bPlayer ? PeerDot : FLinearColor(0.8f, 0.8f, 0.6f);
		const float Size = Unit == Player->GetCurrentTarget() ? 13.f : bPlayer ? 10.f : 8.f;
		Icon(EMMOIcon::Dot, At.X - Size * 0.5f, At.Y - Size * 0.5f, Size, Color);
	}
	if (UMMOQuestComponent* Quests = Player->GetQuests())
	{
		for (int32 i = 0; i < Quests->GetActiveQuestCount(); ++i)
		{
			const FMMOActiveQuest Quest = Quests->GetActiveQuestAt(i);
			const AActor* Goal = Quest.State == EMMOQuestState::Completed ? nullptr : Quests->GetQuestMarkerTarget(Quest);
			if (!Goal || bAway) { continue; }
			Mark(Goal->GetActorLocation(), EMMOIcon::Exclamation, Big, Quest.State == EMMOQuestState::ReadyToTurnIn ? FLinearColor(1.f, 0.72f, 0.15f) : FLinearColor(0.35f, 0.7f, 1.f), Quests->GetQuestTitle(Quest.QuestId).ToString(), !bNames, 1);
		}
	}
	if (const UMMOPartyComponent* Party = Player->GetParty(); Party && Party->IsInParty())
	{
		for (const AMMOPlayerCharacter* Member : Party->GetPartyMembers())
		{
			if (!Member || Member == Player || Member->GetInstance() != Player->GetInstance() || !View.Project(Member->GetActorLocation(), At, true)) { continue; }
			DrawArrow(At, Member->GetActorRotation().Yaw, 8.f, MateDot);
			if (bNames) { Text(UnitLabel(Member), At.X, At.Y + 9.f, 8.5f, MateDot, 0.5f, true); }
		}
	}
	Names.StableSort([](const FName2& A, const FName2& B) { return A.Rank < B.Rank; });
	TArray<FBox2D> Written;
	for (const FName2& N : Names)
	{
		const FVector2D Half(N.Name.Len() * N.Size * 0.36, N.Size * 0.8);
		const FBox2D Room(N.At + FVector2D(-Half.X, 0.0), N.At + FVector2D(Half.X, Half.Y * 2.0));
		if (Written.ContainsByPredicate([&](const FBox2D& B) { return B.Intersect(Room); })) { continue; }
		Written.Add(Room);
		Text(N.Name, N.At.X, N.At.Y, N.Size, N.Color, 0.5f, true);
	}
	if (View.Project(Player->GetActorLocation(), At)) { DrawArrow(At, Player->GetActorRotation().Yaw, bNames ? 13.f : 10.f, FLinearColor(1.f, 0.95f, 0.75f)); }
}

void AMMOHUD::DrawMinimap(AMMOPlayerCharacter* Player)
{
	const float Size = 190.f, X = ViewW - Size - 18.f, Y = 14.f;
	FMMOMapView View;
	View.X = X;
	View.Y = Y;
	View.Size = Size;
	View.Center = FVector2D(Player->GetActorLocation());
	View.Reach = Player->GetInstance() ? 2500.0 : Player->GetMount() ? 7500.0 : 5000.0;
	View.bRound = true;
	const bool bOver = IsHovered(TEXT("cmd_map"));
	Icon(EMMOIcon::Dot, X - Size * 0.135f, Y - Size * 0.135f, Size * 1.27f, bOver ? FLinearColor(0.75f, 0.55f, 0.25f) : FLinearColor(0.32f, 0.23f, 0.11f));
	Icon(EMMOIcon::Dot, X - Size * 0.105f, Y - Size * 0.105f, Size * 1.21f, FLinearColor(0.012f, 0.016f, 0.024f));
	DrawMapView(Player, View, false);
	Box(TEXT("cmd_map"), X, Y, Size, Size);
	const AMMOMap* Map = AMMOMap::Get(GetWorld());
	const FString Place = Player->GetInstance() ? Player->GetInstance()->DisplayName.ToString() : Map ? Map->DisplayName.ToString() : FString();
	Text(Place, X + Size * 0.5f, Y + Size + 3.f, 10.f, FLinearColor(1.f, 0.9f, 0.7f), 0.5f, true);
}

void AMMOHUD::DrawMap(AMMOPlayerCharacter* Player)
{
	const float Inner = FMath::Min(ViewH - 150.f, 760.f), W = Inner + 32.f, H = Inner + 84.f, X = (ViewW - W) * 0.5f, Y = FMath::Max(8.f, (ViewH - H) * 0.3f);
	const AMMOMap* Map = AMMOMap::Get(GetWorld());
	Window(Map && !Map->DisplayName.IsEmpty() ? Map->DisplayName.ToString() : Say(NSLOCTEXT("MMOHUD", "Map", "Map")), EMMOIcon::Scroll, X, Y, W, H, TEXT("close_map"));
	UTexture* Picture = nullptr;
	FBox2D Bounds;
	FMMOMapView View;
	View.X = X + 16.f;
	View.Y = Y + 50.f;
	View.Size = Inner;
	if (Player->GetInstance() || !AMMOMap::Find(GetWorld(), Picture, Bounds))
	{
		View.Center = FVector2D(Player->GetActorLocation());
		View.Reach = 5000.0 / MapZoom;
	}
	else
	{
		// Zoomed in it stays with the player, but never shows what lies beyond the edge.
		const double Half = Bounds.GetSize().GetMax() * 0.5;
		View.Reach = Half / MapZoom;
		const FVector2D Free(Half - View.Reach), Middle = Bounds.GetCenter();
		const FVector2D Wish = FVector2D(Player->GetActorLocation()) - Middle;
		View.Center = Middle + FVector2D(FMath::Clamp(Wish.X, -Free.X, Free.X), FMath::Clamp(Wish.Y, -Free.Y, Free.Y));
	}
	DrawMapView(Player, View, true);
	Text(Say(NSLOCTEXT("MMOHUD", "MouseWheelCloserAndFurther", "Mouse wheel: closer and further")), X + 18.f, Y + H - 28.f, 9.f, FLinearColor(0.7f, 0.7f, 0.75f));
	if (Pointer.X >= View.X && Pointer.X <= View.X + Inner && Pointer.Y >= View.Y && Pointer.Y <= View.Y + Inner)
	{
		const FVector2D World = View.Center + ((Pointer - FVector2D(View.X, View.Y)) / Inner * 2.0 - FVector2D(1.0)) * View.Reach;
		Text(FString::Printf(TEXT("%.0f / %.0f   ·   %.0f m"), World.X / 100.0, World.Y / 100.0, FVector2D::Distance(World, FVector2D(Player->GetActorLocation())) / 100.0), X + W - 18.f, Y + H - 28.f, 9.f, FLinearColor(0.85f, 0.82f, 0.7f), 1.f);
	}
}
