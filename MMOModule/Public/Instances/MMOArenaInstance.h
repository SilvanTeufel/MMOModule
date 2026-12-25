// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Instances/MMOInstance.h"
#include "MMOArenaInstance.generated.h"

UENUM(BlueprintType)
enum class EMMOArenaPhase : uint8 { Waiting, Countdown, Fight, Over };

/** A fight between two teams. Whoever dies stays down; the last team standing wins. */
UCLASS()
class MMOMODULE_API AMMOArenaInstance : public AMMOInstance
{
	GENERATED_BODY()

public:
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual bool AreFoes(const AMMOPlayerCharacter& A, const AMMOPlayerCharacter& B) const override;
	virtual float OnMemberDied(AMMOPlayerCharacter& Player) override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena") float CountdownSeconds = 8.f;
	/** Then the team with more health left wins. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena") float FightSeconds = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena") float OverSeconds = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena") int32 WinnerGold = 60;
	/** Opponent for practice without other players. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena") TSubclassOf<AUnitBase> PracticeClass;

	EMMOArenaPhase GetPhase() const { return Phase; }
	/** Of the current phase. */
	float GetSecondsLeft() const;
	/** 0 or 1, -1 for a draw. */
	int32 GetWinner() const { return Winner; }
	bool IsPractice() const { return bPractice; }

protected:
	virtual void Step(float Seconds) override;
	virtual void OnTaken() override;
	virtual void OnReleased() override;

private:
	friend class UMMOInstanceSubsystem;
	void SetPhase(EMMOArenaPhase NewPhase, float Seconds);
	void Finish(int32 InWinner);
	/** Sum of health fractions of a team, and how many still stand. */
	float Judge(int32 Team, int32& OutStanding) const;

	UPROPERTY(Replicated) EMMOArenaPhase Phase = EMMOArenaPhase::Waiting;
	/** Server time. */
	UPROPERTY(Replicated) double PhaseEnd = 0.0;
	UPROPERTY(Replicated) int32 Winner = -1;
	UPROPERTY(Replicated) bool bPractice = false;
	bool bEngaged = false;
	/** 1, 2 or 3 against as many; 0 = not rated. */
	int32 TeamSize = 0;
	/** Who took part, also if they are gone by the end. */
	TArray<TWeakObjectPtr<AMMOPlayerCharacter>> Teams[2];
};
