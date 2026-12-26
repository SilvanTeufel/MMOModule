// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "World/MMOMountAnim.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimSequence.h"
#include "Animation/MMOPoseMix.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "World/MMOMount.h"

void FMMOGaitState::Update(const UMMOMountAnimSet& Set, float Speed, float NewTurnRate, bool bRidden, float DeltaSeconds)
{
	const int32 Num = Set.Gaits.Num();
	if (Weights.Num() != Num + 2)
	{
		Weights.Init(0.f, Num + 2);
		Weights[Num] = 1.f;
		StandTime = FMath::FRandRange(0.f, 8.f); // a row of horses does not breathe in step
		GrazeIn = FMath::FRandRange(3.f, 14.f);
	}
	TurnRate = FMath::FInterpTo(TurnRate, NewTurnRate, DeltaSeconds, 5.f);
	StandTime = FMath::Fmod(StandTime + DeltaSeconds, 3600.f);

	// It changes up later than down, so nobody flickers at the border.
	int32 Wanted = INDEX_NONE;
	if (Speed > 25.f && Num)
	{
		Wanted = 0;
		while (Wanted < Num - 1 && Speed > Set.Gaits[Wanted].UpToSpeed * (Gait > Wanted ? 0.9f : 1.05f)) { ++Wanted; }
	}
	Gait = Wanted;
	if (Gait != INDEX_NONE || bRidden) { bGrazes = false; GrazeIn = FMath::Max(GrazeIn, 5.f); }
	else if ((GrazeIn -= DeltaSeconds) < 0.f)
	{
		bGrazes = !bGrazes;
		GrazeIn = bGrazes ? FMath::FRandRange(8.f, 18.f) : FMath::FRandRange(6.f, 20.f);
	}
	const int32 Target = Gait != INDEX_NONE ? Gait : bGrazes && Set.Graze ? Num + 1 : Num;
	const float Step = DeltaSeconds / (Target == Num + 1 || Weights[Num + 1] > 0.f ? 1.1f : 0.3f);
	float Sum = 0.f;
	for (int32 i = 0; i < Weights.Num(); ++i)
	{
		Weights[i] = FMath::Clamp(Weights[i] + (i == Target ? Step : -Step), 0.f, 1.f);
		Sum += Weights[i];
	}
	for (float& Weight : Weights) { Weight = Sum > 0.f ? Weight / Sum : 0.f; }

	// The stride of the mix, by the gaits that take part.
	float Stride = 0.f, Part = 0.f;
	for (int32 i = 0; i < Num; ++i) { Stride += Weights[i] * Set.Gaits[i].Stride; Part += Weights[i]; }
	if (Part > 0.f) { Phase = FMath::Frac(Phase + Speed * DeltaSeconds / FMath::Max(50.f, Stride / Part)); }
}

struct FMMOMountAnimProxy : public FAnimInstanceProxy
{
	using FAnimInstanceProxy::FAnimInstanceProxy;

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override
	{
		FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
		const AMMOMount* Mount = Cast<AMMOMount>(InAnimInstance->GetOwningActor());
		const UMMOMountAnimSet* Set = Mount ? Mount->GetGaits() : nullptr;
		Parts.Reset();
		if (!Set) { return; }
		MMOPoseMix::Collect(*Set, Mount->GetGaitState(), false, Parts);
		CurveBones = Set->CurveBones;
		Curve = FMath::Clamp(Mount->GetGaitState().TurnRate * 0.22f, -34.f, 34.f);
	}

	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!MMOPoseMix::Evaluate(Parts, Output)) { Output.ResetToRefPose(); return true; }
		if (FMath::Abs(Curve) > 0.5f && CurveBones.Num())
		{
			const FBoneContainer& Bones = Output.Pose.GetBoneContainer();
			const FQuat Turn(FVector::UpVector, FMath::DegreesToRadians(Curve / CurveBones.Num()));
			for (const FName Name : CurveBones)
			{
				const int32 Index = Bones.GetPoseBoneIndexForBoneName(Name);
				const FCompactPoseBoneIndex Bone = Index != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)) : FCompactPoseBoneIndex(INDEX_NONE);
				if (Bone.GetInt() == INDEX_NONE) { continue; }
				FQuat Above = FQuat::Identity;
				for (FCompactPoseBoneIndex P = Bones.GetParentBoneIndex(Bone); P.GetInt() != INDEX_NONE; P = Bones.GetParentBoneIndex(P)) { Above = Output.Pose[P].GetRotation() * Above; }
				Output.Pose[Bone].SetRotation((Above.Inverse() * Turn * Above * Output.Pose[Bone].GetRotation()).GetNormalized());
			}
		}
		return true;
	}

private:
	MMOPoseMix::FParts Parts;
	TArray<FName> CurveBones;
	float Curve = 0.f;
};

FAnimInstanceProxy* UMMOMountAnimInstance::CreateAnimInstanceProxy()
{
	return new FMMOMountAnimProxy(this);
}
