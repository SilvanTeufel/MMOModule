// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#pragma once

#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "BonePose.h"
#include "World/MMOMountAnim.h"

/** Blends the gaits of a mount, for the animal and for those who sit on it. */
namespace MMOPoseMix
{
	struct FPart
	{
		const UAnimSequence* Sequence = nullptr;
		float Time = 0.f;
		float Weight = 0.f;
	};
	using FParts = TArray<FPart, TInlineAllocator<6>>;

	inline void Collect(const UMMOMountAnimSet& Set, const FMMOGaitState& State, bool bRider, FParts& Out)
	{
		const int32 Num = Set.Gaits.Num();
		for (int32 i = 0; i < State.Weights.Num(); ++i)
		{
			if (State.Weights[i] <= 0.001f) { continue; }
			const UAnimSequence* Sequence = i < Num ? (bRider ? Set.Gaits[i].Rider : Set.Gaits[i].Animal).Get()
				: bRider ? Set.RiderStand.Get() : i == Num || !Set.Graze ? Set.Stand.Get() : Set.Graze.Get();
			if (!Sequence) { continue; }
			const float Length = FMath::Max(0.01f, Sequence->GetPlayLength());
			Out.Add({ Sequence, i < Num ? State.Phase * Length : FMath::Fmod(State.StandTime, Length), State.Weights[i] });
		}
	}

	inline void Sample(const UAnimSequence& Sequence, float Time, FPoseContext& Output)
	{
		Output.ResetToRefPose();
		FAnimationPoseData Data(Output);
		Sequence.GetAnimationPose(Data, FAnimExtractContext(double(Time), false, {}, true));
	}

	/** False if there is nothing to show. */
	inline bool Evaluate(const FParts& Parts, FPoseContext& Output)
	{
		float Sum = 0.f;
		for (const FPart& Part : Parts)
		{
			if (Sum <= 0.f) { Sample(*Part.Sequence, Part.Time, Output); Sum = Part.Weight; continue; }
			FPoseContext Over(Output);
			Sample(*Part.Sequence, Part.Time, Over);
			Sum += Part.Weight;
			const float Alpha = Part.Weight / Sum;
			for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
			{
				FTransform Mixed;
				Mixed.Blend(Output.Pose[Bone], Over.Pose[Bone], Alpha);
				Output.Pose[Bone] = Mixed;
			}
		}
		return Sum > 0.f;
	}
}
