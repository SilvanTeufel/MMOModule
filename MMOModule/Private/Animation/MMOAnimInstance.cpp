// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Animation/MMOAnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Animation/MMOPoseMix.h"
#include "BoneContainer.h"
#include "BonePose.h"
#include "Characters/MMOPlayerCharacter.h"
#include "Components/SkeletalMeshComponent.h"
#include "TwoBoneIK.h"
#include "GAS/AttributeSetBase.h"
#include "Inventory/MMOSupplyComponent.h"
#include "Professions/MMOProfessionComponent.h"
#include "Status/MMOStatusComponent.h"
#include "World/MMOMount.h"

struct FMMOAnimProxy : public FAnimInstanceProxy
{
	using FAnimInstanceProxy::FAnimInstanceProxy;

	virtual void PreUpdate(UAnimInstance* InAnimInstance, float DeltaSeconds) override
	{
		FAnimInstanceProxy::PreUpdate(InAnimInstance, DeltaSeconds);
		const UMMOAnimInstance* From = CastChecked<UMMOAnimInstance>(InAnimInstance);
		Base = From->Base;
		BaseTime = From->BaseTime;
		bBaseLoops = From->bBaseLoops;
		Action = From->ActionWeight > 0.f ? From->ActionSequence.Get() : nullptr;
		ActionTime = From->ActionTime;
		bActionLoops = From->Action == EMMOAction::Cast;
		ActionWeight = From->ActionWeight;
		StandWeight = From->StandWeight;
		UpperBody = From->UpperBody;
		Flinch = From->Flinch;
		FlinchTime = From->FlinchTime;
		FlinchStrength = From->FlinchStrength;
		const UAnimMontage* Montage = From->GetCurrentActiveMontage();
		Slot = Montage && Montage->SlotAnimTracks.Num() ? Montage->SlotAnimTracks[0].SlotName : Slot;
		SlotLegs = From->bWholeBody ? 1.f : FMath::Max(From->StandWeight, From->SpinWeight);
		for (int32 i = 0; i < 2; ++i) { FootYaw[i] = From->Feet[i].Yaw; FootLift[i] = From->Feet[i].Lift; }
		LookYaw = From->LookYaw;
		LookPitch = From->LookPitch;
		LookChest = From->LookChest;
		Ride.Reset();
		const AMMOPlayerCharacter* Me = From->bRides ? Cast<AMMOPlayerCharacter>(From->TryGetPawnOwner()) : nullptr;
		const AMMOMount* Mount = Me ? Me->GetMount() : nullptr;
		if (Mount && Mount->GetGaits()) { MMOPoseMix::Collect(*Mount->GetGaits(), Mount->GetGaitState(), true, Ride); }
		HandWeight = From->HandWeight;
		Hands[0] = From->Hands[0];
		Hands[1] = From->Hands[1];
		if (BaseChanges != From->BaseChanges)
		{
			BaseChanges = From->BaseChanges;
			Frozen = Shown;
			Fade = 0.f;
		}
		Fade = FMath::Min(1.f, Fade + DeltaSeconds / FMath::Max(0.01f, From->FadeSeconds));
	}

	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!Base)
		{
			Output.ResetToRefPose();
			return true;
		}
		if (!MMOPoseMix::Evaluate(Ride, Output)) { Sample(*Base, BaseTime, bBaseLoops, Output); }
		const FCompactPoseBoneIndex Origin(0);
		Output.Pose[Origin] = Output.Pose.GetRefPose(Origin);
		FCompactPose& Pose = Output.Pose;
		const int32 Num = Pose.GetNumBones();

		// Every change blends from the pose last seen, so an interrupted blend never pops.
		if (Fade < 1.f && Frozen.Num() == Num)
		{
			const float Alpha = FMath::SmoothStep(0.f, 1.f, Fade);
			for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex())
			{
				FTransform Mixed;
				Mixed.Blend(Frozen[Bone.GetInt()], Pose[Bone], Alpha);
				Pose[Bone] = Mixed;
			}
		}
		Shown.SetNumUninitialized(Num);
		for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex()) { Shown[Bone.GetInt()] = Pose[Bone]; }

		float SlotWeight = 0.f, SourceWeight = 0.f, TotalWeight = 0.f;
		if (!Slot.IsNone()) { GetSlotWeight(Slot, SlotWeight, SourceWeight, TotalWeight); }

		if (Action || SlotWeight > 0.f)
		{
			const FBoneContainer& Bones = Pose.GetBoneContainer();
			if (Upper.Num() != Num || UpperSerial != Bones.GetSerialNumber())
			{
				UpperSerial = Bones.GetSerialNumber();
				Upper.Init(false, Num);
				Waist = FCompactPoseBoneIndex(INDEX_NONE);
				const int32 Start = Bones.GetPoseBoneIndexForBoneName(UpperBody);
				const FCompactPoseBoneIndex First = Start != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Start)) : FCompactPoseBoneIndex(INDEX_NONE);
				Waist = First;
				for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex()) // parents come first
				{
					const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone);
					Upper[Bone.GetInt()] = Bone == First || (Parent.GetInt() != INDEX_NONE && Upper[Parent.GetInt()]);
				}
			}
			auto InMesh = [&Bones](const FCompactPose& Of, FCompactPoseBoneIndex Bone)
			{
				FQuat Turn = FQuat::Identity;
				for (; Bone.GetInt() != INDEX_NONE; Bone = Bones.GetParentBoneIndex(Bone)) { Turn = Of[Bone].GetRotation() * Turn; }
				return Turn;
			};
			auto Mix = [&](const FPoseContext& Over, float Amount, float Legs)
			{
				// Half of a swing comes from the hips. While the legs walk on, the chest has to face where it would have faced.
				const bool bKeep = Legs < 1.f && Waist.GetInt() > 0;
				const FQuat Facing = bKeep ? FQuat::Slerp(InMesh(Pose, Waist), InMesh(Over.Pose, Waist), Amount) : FQuat::Identity;
				for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex())
				{
					const float Weight = Amount * (Upper[Bone.GetInt()] ? 1.f : Legs);
					if (Weight <= UE_KINDA_SMALL_NUMBER) { continue; }
					FTransform Mixed;
					Mixed.Blend(Pose[Bone], Over.Pose[Bone], Weight);
					Pose[Bone] = Mixed;
				}
				if (bKeep) { Pose[Waist].SetRotation((InMesh(Pose, Bones.GetParentBoneIndex(Waist)).Inverse() * Facing).GetNormalized()); }
			};
			if (Action)
			{
				FPoseContext Over(this);
				Sample(*Action, ActionTime, bActionLoops, Over);
				Mix(Over, ActionWeight, StandWeight);
			}
			if (SlotWeight > 0.f)
			{
				// The slot already blends its montages with the pose underneath by their own blend times.
				FPoseContext Over(this);
				Over.ResetToRefPose();
				const FAnimationPoseData Source(Output);
				FAnimationPoseData Blended(Over);
				SlotEvaluatePose(Slot, Source, SourceWeight, Blended, SlotWeight, TotalWeight);
				const FCompactPoseBoneIndex Root(0);
				Over.Pose[Root] = Over.Pose.GetRefPose(Root);
				Mix(Over, 1.f, SlotLegs);
			}
		}
		if (FMath::Abs(LookYaw) + FMath::Abs(LookPitch) > 0.5f) { TurnHead(Pose); }
		if (FMath::Abs(FootYaw[0]) + FMath::Abs(FootYaw[1]) + FootLift[0] + FootLift[1] > 0.3f) { MoveFeet(Pose); }
		if (Flinch)
		{
			FPoseContext Over(this);
			Sample(*Flinch, FlinchTime, false, Over);
			const FCompactPoseBoneIndex Root(0);
			for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex())
			{
				if (Bone == Root) { continue; }
				const FTransform& Ref = Pose.GetRefPose(Bone);
				const FQuat Turn = Over.Pose[Bone].GetRotation() * Ref.GetRotation().Inverse();
				Pose[Bone].SetRotation((FQuat::Slerp(FQuat::Identity, Turn, FlinchStrength) * Pose[Bone].GetRotation()).GetNormalized());
				Pose[Bone].AddToTranslation((Over.Pose[Bone].GetTranslation() - Ref.GetTranslation()) * FlinchStrength);
			}
		}
		if (HandWeight > 0.f) { MoveHands(Pose); }
		return true;
	}

private:
	static FCompactPoseBoneIndex FindBone(const FBoneContainer& Bones, FName Name)
	{
		const int32 Index = Bones.GetPoseBoneIndexForBoneName(Name);
		return Index != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)) : FCompactPoseBoneIndex(INDEX_NONE);
	}

	/** A little from the chest, most of it from the neck and the head. In a fight the chest does more: the weapon goes along. */
	void TurnHead(FCompactPose& Pose) const
	{
		static const FName Names[] = { "spine_03", "spine_04", "spine_05", "neck_01", "neck_02", "head" };
		static const float Parts[] = { 0.34f, 0.33f, 0.33f, 0.3f, 0.3f, 0.4f };
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		float Yaw = 0.f, Pitch = 0.f;
		for (int32 i = 0; i < UE_ARRAY_COUNT(Names); ++i)
		{
			const FCompactPoseBoneIndex Bone = FindBone(Bones, Names[i]);
			if (Bone.GetInt() == INDEX_NONE) { continue; }
			FQuat Above = FQuat::Identity; // as it is by now
			for (FCompactPoseBoneIndex P = Bones.GetParentBoneIndex(Bone); P.GetInt() != INDEX_NONE; P = Bones.GetParentBoneIndex(P)) { Above = Pose[P].GetRotation() * Above; }
			// What the bones below have turned is in it already.
			const float Part = Parts[i] * (i < 3 ? LookChest : 1.f - LookChest);
			const FQuat Before = FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Yaw)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Pitch));
			Yaw += LookYaw * Part;
			Pitch += LookPitch * Part;
			// The mesh looks along +Y.
			const FQuat After = FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Yaw)) * FQuat(FVector::XAxisVector, FMath::DegreesToRadians(Pitch));
			const FQuat Is = Above * Pose[Bone].GetRotation();
			Pose[Bone].SetRotation((Above.Inverse() * After * Before.Inverse() * Is).GetNormalized());
		}
	}

	/** Puts the feet where they stand on the ground. The hips go half the way, the chest stays. */
	void MoveFeet(FCompactPose& Pose) const
	{
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		const FCompactPoseBoneIndex Hips = FindBone(Bones, "pelvis"), Spine = FindBone(Bones, "spine_01");
		static const FName Legs[2][3] = { { "thigh_l", "calf_l", "foot_l" }, { "thigh_r", "calf_r", "foot_r" } };
		if (Hips.GetInt() == INDEX_NONE || Spine.GetInt() == INDEX_NONE) { return; }
		FCSPose<FCompactPose> Whole;
		Whole.InitPose(Pose);
		FTransform Knee[2], Foot[2];
		FVector Thigh[2];
		FCompactPoseBoneIndex Bone[2][3] = { { Hips, Hips, Hips }, { Hips, Hips, Hips } };
		for (int32 Side = 0; Side < 2; ++Side)
		{
			for (int32 i = 0; i < 3; ++i) { Bone[Side][i] = FindBone(Bones, Legs[Side][i]); if (Bone[Side][i].GetInt() == INDEX_NONE) { return; } }
			Thigh[Side] = Whole.GetComponentSpaceTransform(Bone[Side][0]).GetLocation();
			Knee[Side] = Whole.GetComponentSpaceTransform(Bone[Side][1]);
			Foot[Side] = Whole.GetComponentSpaceTransform(Bone[Side][2]);
		}
		auto Around = [](float Degrees) { return FQuat(FVector::ZAxisVector, FMath::DegreesToRadians(Degrees)); };
		TArray<FBoneTransform> Changed;
		FTransform Hip = Whole.GetComponentSpaceTransform(Hips);
		const FTransform Back = Whole.GetComponentSpaceTransform(Spine);
		const FQuat Half = Around(0.25f * (FootYaw[0] + FootYaw[1]));
		const FTransform SpineIn = Back.GetRelativeTransform(Hip);
		Hip.SetRotation(Half * Hip.GetRotation());
		// The weight goes over to the leg that stands, and the knees give a little.
		const FVector Across = (Foot[1].GetLocation() - Foot[0].GetLocation()).GetSafeNormal2D();
		Hip.AddToTranslation(Across * (0.35 * (FootLift[0] - FootLift[1])) + FVector(0.0, 0.0, -0.9 - 0.14 * (FootLift[0] + FootLift[1])));
		FTransform NewBack = SpineIn * Hip;
		NewBack.SetRotation(Back.GetRotation());
		Changed.Add(FBoneTransform(Hips, Hip));
		Changed.Add(FBoneTransform(Spine, NewBack));
		Whole.LocalBlendCSBoneTransforms(Changed, 1.f);
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FQuat Turn = Around(FootYaw[Side]);
			const FVector Goal = Turn.RotateVector(Foot[Side].GetLocation()) + FVector(0.0, 0.0, FootLift[Side]);
			// Off the ground the toes hang down a little.
			const FQuat Toes(Turn.RotateVector(FVector::XAxisVector), FMath::DegreesToRadians(-2.2 * FootLift[Side]));
			FTransform A = Whole.GetComponentSpaceTransform(Bone[Side][0]), B = Whole.GetComponentSpaceTransform(Bone[Side][1]), C = Whole.GetComponentSpaceTransform(Bone[Side][2]);
			// The knee keeps the side it bends to in the pose and turns between the hips and the toes. Anything else knocks the knees together or bows the legs.
			const FVector Line = (Foot[Side].GetLocation() - Thigh[Side]).GetSafeNormal();
			FVector Bend = FVector::VectorPlaneProject(Knee[Side].GetLocation() - Thigh[Side], Line);
			Bend = Bend.GetSafeNormal() * FMath::Min(1.0, Bend.Size() / 6.0) + FVector::YAxisVector * 0.35; // a straight leg bends forwards
			Bend = Around(0.3f * FootYaw[Side] + 0.125f * (FootYaw[0] + FootYaw[1])).RotateVector(Bend);
			AnimationCore::SolveTwoBoneIK(A, B, C, (A.GetLocation() + Goal) * 0.5 + Bend.GetSafeNormal() * 80.0, Goal, false, 1.0, 1.02);
			C.SetRotation((Toes * Turn * Foot[Side].GetRotation()).GetNormalized());
			Changed.Reset();
			Changed.Add(FBoneTransform(Bone[Side][0], A));
			Changed.Add(FBoneTransform(Bone[Side][1], B));
			Changed.Add(FBoneTransform(Bone[Side][2], C));
			Whole.LocalBlendCSBoneTransforms(Changed, 1.f);
		}
		FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Whole), Pose);
	}

	/** Bends both arms so that the hands are where the controllers are. */
	void MoveHands(FCompactPose& Pose) const
	{
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		auto Find = [&Bones](const TCHAR* Name)
		{
			const int32 Index = Bones.GetPoseBoneIndexForBoneName(Name);
			return Index != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index)) : FCompactPoseBoneIndex(INDEX_NONE);
		};
		static const TCHAR* Names[2][6] = {
			{ TEXT("upperarm_l"), TEXT("lowerarm_l"), TEXT("hand_l"), TEXT("middle_01_l"), TEXT("index_01_l"), TEXT("pinky_01_l") },
			{ TEXT("upperarm_r"), TEXT("lowerarm_r"), TEXT("hand_r"), TEXT("middle_01_r"), TEXT("index_01_r"), TEXT("pinky_01_r") } };
		FCSPose<FCompactPose> Whole;
		Whole.InitPose(Pose);
		TArray<FBoneTransform> Changed;
		for (int32 Side = 0; Side < 2; ++Side)
		{
			const FCompactPoseBoneIndex Upper1 = Find(Names[Side][0]), Lower = Find(Names[Side][1]), Hand = Find(Names[Side][2]);
			const int32 Middle = Bones.GetReferenceSkeleton().FindBoneIndex(Names[Side][3]), Index = Bones.GetReferenceSkeleton().FindBoneIndex(Names[Side][4]),
				Pinky = Bones.GetReferenceSkeleton().FindBoneIndex(Names[Side][5]);
			if (Upper1.GetInt() == INDEX_NONE || Lower.GetInt() == INDEX_NONE || Hand.GetInt() == INDEX_NONE || Middle == INDEX_NONE || Index == INDEX_NONE || Pinky == INDEX_NONE) { continue; }

			// How this skeleton's hand lies in its bone: the way of the fingers, and across the palm to the thumb.
			// Fingers may hang on metacarpal bones between them and the hand.
			auto InHand = [&](int32 Bone)
			{
				const TArray<FTransform>& Ref = Bones.GetReferenceSkeleton().GetRefBonePose();
				const int32 HandIndex = Bones.GetReferenceSkeleton().FindBoneIndex(Names[Side][2]);
				FTransform T = Ref[Bone];
				for (int32 P = Bones.GetReferenceSkeleton().GetParentIndex(Bone); P != INDEX_NONE && P != HandIndex; P = Bones.GetReferenceSkeleton().GetParentIndex(P)) { T = T * Ref[P]; }
				return T.GetLocation();
			};
			const FVector Fingers = InHand(Middle).GetSafeNormal(), Thumb = InHand(Index) - InHand(Pinky);
			const FQuat Lie = FRotationMatrix::MakeFromZX(Fingers, Thumb).ToQuat();
			// A stick in the fist points where the controller points, the knuckles look down.
			const FQuat Grip = Hands[Side].GetRotation();
			const FQuat Turn = FRotationMatrix::MakeFromZX(-Grip.GetAxisZ(), Grip.GetAxisX()).ToQuat() * Lie.Inverse();
			const FVector Wrist = Hands[Side].GetLocation() - Turn.RotateVector(Fingers) * 8.0;

			FTransform A = Whole.GetComponentSpaceTransform(Upper1), B = Whole.GetComponentSpaceTransform(Lower), C = Whole.GetComponentSpaceTransform(Hand);
			const FVector Goal = FMath::Lerp(C.GetLocation(), Wrist, double(HandWeight));
			// The mesh looks along +Y; elbows hang down and a little outward.
			const FVector Elbow = A.GetLocation() + FVector(Side == 0 ? 25.0 : -25.0, -30.0, -60.0);
			AnimationCore::SolveTwoBoneIK(A, B, C, Elbow, Goal, false, 1.0, 1.05);
			C.SetRotation(FQuat::Slerp(C.GetRotation(), Turn, HandWeight));
			Changed.Reset();
			Changed.Add(FBoneTransform(Upper1, A));
			Changed.Add(FBoneTransform(Lower, B));
			Changed.Add(FBoneTransform(Hand, C));
			Whole.LocalBlendCSBoneTransforms(Changed, 1.f);
		}
		FCSPose<FCompactPose>::ConvertComponentPosesToLocalPoses(MoveTemp(Whole), Pose);
	}

	static void Sample(const UAnimSequence& Sequence, float Time, bool bLoop, FPoseContext& Output)
	{
		Output.ResetToRefPose();
		FAnimationPoseData Data(Output);
		Sequence.GetAnimationPose(Data, FAnimExtractContext(double(Time), false, {}, bLoop));
		// The pawn is moved by its entity. Sequences that carry the root along would run ahead of it.
		const FCompactPoseBoneIndex Root(0);
		Output.Pose[Root] = Output.Pose.GetRefPose(Root);
	}

	const UAnimSequence* Base = nullptr;
	const UAnimSequence* Action = nullptr;
	const UAnimSequence* Flinch = nullptr;
	float FlinchTime = 0.f, FlinchStrength = 1.f;
	FCompactPoseBoneIndex Waist = FCompactPoseBoneIndex(INDEX_NONE);
	float BaseTime = 0.f, ActionTime = 0.f, ActionWeight = 0.f, StandWeight = 0.f, Fade = 1.f;
	bool bBaseLoops = true, bActionLoops = false;
	MMOPoseMix::FParts Ride;
	int32 BaseChanges = 0;
	FName UpperBody, Slot;
	float SlotLegs = 1.f;
	float FootYaw[2] = { 0.f, 0.f }, FootLift[2] = { 0.f, 0.f };
	float LookYaw = 0.f, LookPitch = 0.f, LookChest = 0.f;
	TArray<FTransform> Shown, Frozen;
	TBitArray<> Upper;
	uint16 UpperSerial = 0;
	FTransform Hands[2];
	float HandWeight = 0.f;
};

FAnimInstanceProxy* UMMOAnimInstance::CreateAnimInstanceProxy()
{
	return new FMMOAnimProxy(this);
}

const UAnimSequence* UMMOAnimInstance::SequenceOf(const UMMOAnimSet& Set, EMMOAction Which) const
{
	switch (Which)
	{
	case EMMOAction::Melee: return Set.Melee;
	case EMMOAction::Shoot: return Set.Shoot;
	case EMMOAction::Hit:   return Set.Hit;
	case EMMOAction::Cast:  return Set.Cast;
	default:                return nullptr;
	}
}

void UMMOAnimInstance::PlayAction(EMMOAction NewAction)
{
	if (NewAction == EMMOAction::None)
	{
		if (Action == EMMOAction::Cast) { CastSeconds = 0.f; }
		return;
	}
	const AMMOPlayerCharacter* Me = Cast<AMMOPlayerCharacter>(TryGetPawnOwner());
	FightSeconds = 0.f;
	if (NewAction == EMMOAction::Hit && Me && Me->GetAnimSet() && Me->GetAnimSet()->Flinches.Num())
	{
		// A second blow does not start over what has hardly begun.
		if (Flinch && FlinchTime < 0.2f) { return; }
		Flinch = Me->GetAnimSet()->Flinches[Picks++ % Me->GetAnimSet()->Flinches.Num()];
		FlinchTime = 0.f;
		FlinchStrength = IsAnyMontagePlaying() ? 0.45f : 1.f;
		return;
	}
	const UAnimSequence* Sequence = Me && Me->GetAnimSet() ? SequenceOf(*Me->GetAnimSet(), NewAction) : nullptr;
	// Being hit does not break off a swing or a cast.
	if (!Sequence || (NewAction == EMMOAction::Hit && (Action != EMMOAction::None || IsAnyMontagePlaying()))) { return; }
	Action = NewAction;
	ActionSequence = Sequence;
	ActionTime = 0.f;
	CastSeconds = 6.f; // in case the message that ends it gets lost
}

void UMMOAnimInstance::PlayBodyMontage(UAnimMontage* Montage, bool bLoop)
{
	if (!Montage || Montage_Play(Montage) <= 0.f) { return; }
	const AMMOPlayerCharacter* Me = Cast<AMMOPlayerCharacter>(TryGetPawnOwner());
	bWholeBody = Me && Me->GetAnimSet() && (Me->GetAnimSet()->MountUp == Montage || Me->GetAnimSet()->MountUpRight == Montage || Me->GetAnimSet()->MountDown == Montage);
	if (!bWholeBody) { FightSeconds = 0.f; }
	bSpin = Me && Me->GetAnimSet() && Me->GetAnimSet()->Spins.Contains(Montage);
	if (bSpin) { SpinWeight = 1.f; }
	Looping = bLoop ? Montage : nullptr;
	if (bLoop && Montage->CompositeSections.Num())
	{
		const FName Section = Montage->CompositeSections[0].SectionName;
		Montage_SetNextSection(Section, Section, Montage);
	}
	Action = EMMOAction::None;
	ActionWeight = 0.f;
}

void UMMOAnimInstance::StopLoop()
{
	if (Looping) { Montage_Stop(0.2f, Looping); }
	Looping = nullptr;
}

void UMMOAnimInstance::UpdateFeet(float Yaw, bool bStands, float DeltaSeconds)
{
	const float Turned = bHasYaw ? FRotator::NormalizeAxis(Yaw - LastYaw) : 0.f;
	LastYaw = Yaw;
	bHasYaw = true;
	if (DeltaSeconds <= 0.f) { return; }
	if (!bStands || FMath::Abs(Turned) > 100.f) // walks, or was put somewhere else
	{
		const float Keep = FMath::Exp(-14.f * DeltaSeconds);
		for (FFoot& Foot : Feet) { Foot.Yaw *= Keep; Foot.Lift *= Keep; }
		Stepping = INDEX_NONE;
		TurnSpeed = StillSeconds = 0.f;
		return;
	}
	TurnSpeed = FMath::FInterpTo(TurnSpeed, Turned / DeltaSeconds, DeltaSeconds, 14.f);
	StillSeconds = FMath::Abs(TurnSpeed) < 12.f ? StillSeconds + DeltaSeconds : 0.f;
	const float StepSeconds = FMath::Clamp(0.28f - 0.0006f * FMath::Abs(TurnSpeed), 0.13f, 0.28f);
	// So far a leg turns in its hip without looking odd: little inwards, more outwards. Beyond that the sole gives way and turns along.
	auto Within = [](int32 Side, float Degrees) { return Side == 0 ? FMath::Clamp(Degrees, -FootOut, FootIn) : FMath::Clamp(Degrees, -FootIn, FootOut); };
	for (int32 i = 0; i < 2; ++i) { if (i != Stepping) { Feet[i].Yaw = Within(i, Feet[i].Yaw - Turned); Feet[i].Lift = 0.f; } }
	if (Stepping == INDEX_NONE)
	{
		const float Left = FMath::Abs(Feet[0].Yaw), Right = FMath::Abs(Feet[1].Yaw);
		// The foot on the side of the turn goes first, so that the legs open instead of crossing. Afterwards the one that is further behind.
		const int32 Next = FMath::Abs(Left - Right) < 4.f ? (TurnSpeed > 0.f ? 1 : 0) : Left > Right ? 0 : 1;
		if (FMath::Abs(Feet[Next].Yaw) > (StillSeconds > 0.12f ? 4.f : 8.f))
		{
			Stepping = Next;
			StepAlpha = 0.f;
			Feet[Next].From = Feet[Next].Yaw;
			++NumSteps;
		}
	}
	if (Stepping != INDEX_NONE)
	{
		FFoot& Foot = Feet[Stepping];
		StepAlpha = FMath::Min(1.f, StepAlpha + DeltaSeconds / StepSeconds);
		// It lands as far ahead as it will be behind at its next step.
		const float Goal = Within(Stepping, 0.6f * TurnSpeed * StepSeconds);
		StepGoal = StepAlpha <= DeltaSeconds / StepSeconds ? Goal : FMath::FInterpTo(StepGoal, Goal, DeltaSeconds, 12.f);
		Foot.Yaw = FMath::Lerp(Foot.From, StepGoal, FMath::SmoothStep(0.f, 1.f, StepAlpha));
		Foot.Lift = FMath::Sin(UE_PI * StepAlpha) * FMath::Clamp(2.f + 0.12f * FMath::Abs(StepGoal - Foot.From), 2.f, 6.5f);
		if (StepAlpha >= 1.f) { Foot.Lift = 0.f; Stepping = INDEX_NONE; }
	}
}

void UMMOAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const AMMOPlayerCharacter* Me = Cast<AMMOPlayerCharacter>(TryGetPawnOwner());
	const UMMOAnimSet* Set = Me ? Me->GetAnimSet() : nullptr;
	if (!Set) { return; }
	UpperBody = Set->UpperBody;

	const FVector Velocity = Me->GetVelocity();
	const bool bMounted = Me->GetMount() != nullptr;
	// While getting on: walk up to the mount, then stand under the climbing montage, and sit when that has lifted the body.
	const float Climb = Me->GetClimbProgress();
	const float Speed = !bMounted ? float(Velocity.Size2D()) : Climb < 0.f ? 420.f : 0.f;
	const UMMOStatusComponent* Status = Me->GetStatus();
	// On a slope the height changes as well, but never faster than the walk itself.
	const bool bRises = !bMounted && FMath::Abs(Velocity.Z) > 100.f + 0.8f * Speed;
	AirTime = bRises ? 0.15f : FMath::Max(0.f, AirTime - DeltaSeconds); // at the top of a jump the speed is zero

	FightSeconds += DeltaSeconds;
	if (Flinch && (FlinchTime += DeltaSeconds) >= Flinch->GetPlayLength()) { Flinch = nullptr; }
	if (!Me->IsMMODead()) { Fallen = nullptr; }
	const TObjectPtr<UAnimSequence>* Ready = FightSeconds < Set->ReadySeconds ? Set->Ready.Find(Me->GetWeaponStyle()) : nullptr;
	const UAnimSequence* Stand = Ready && *Ready ? Ready->Get() : Set->Idle.Get();
	const UAnimSequence* Next = Stand;
	float Rate = 1.f;
	bool bLoops = true;
	bWorks = false;
	float Blend = 0.16f;
	if (Me->IsMMODead())
	{
		if (!Fallen)
		{
			const int32 Which = FMath::RandRange(0, Set->Deaths.Num());
			Fallen = Which > 0 && Set->Deaths[Which - 1] ? Set->Deaths[Which - 1].Get() : Set->Death.Get();
		}
		Next = Fallen;
		bLoops = false;
		Flinch = nullptr;
		Blend = 0.1f;
	}
	else if (Set->Sleep && Status->Has(EMMOStatus::Sleep))  { Next = Set->Sleep; bLoops = false; Blend = 0.25f; }
	else if (Set->Stunned && Status->Has(EMMOStatus::Stun)) { Next = Set->Stunned; Blend = 0.2f; }
	else if (bMounted && Climb >= 0.f)
	{
		Next = Climb < 0.45f ? Set->Idle : Set->Sit;
		Blend = 0.3f;
		const UMMOMountAnimSet* Gaits = Me->GetMount()->GetGaits();
		if (Next == Set->Sit && Gaits && Gaits->RiderStand) { Next = Gaits->RiderStand; }
	}
	else if (Set->Eat && Speed < 10.f && AirTime <= 0.f && Me->GetSupplies()->IsEating()) { Next = Set->Eat; Blend = 0.4f; }
	else if (Speed < 10.f && AirTime <= 0.f && Me->GetProfessions()->IsWorking()) { const TObjectPtr<UAnimSequence>* Works = Set->Work.Find(Me->GetProfessions()->GetWork().Kind); if (Works) { Next = *Works; bWorks = true; Blend = 0.25f; } }
	else if (AirTime > 0.f)     { Next = Velocity.Z > 0.f ? Set->Jump : Set->Fall; bLoops = Next == Set->Fall; }
	else if (Speed > 10.f)
	{
		const bool bBack = !bMounted && FVector::DotProduct(Velocity.GetSafeNormal2D(), Me->GetActorForwardVector()) < -0.3;
		// Who already runs keeps running down to a lower speed, so nobody flickers at the border.
		const bool bRun = !bBack && Speed > (Base == Set->Run ? 280.f : 330.f);
		Next = bRun ? Set->Run : Set->Walk;
		Rate = Speed / FMath::Max(1.f, bRun ? Set->RunSpeed : Set->WalkSpeed) * (bBack ? -1.f : 1.f)
			* FMath::Clamp(1.f / Me->GetBodyScale(), 0.8f, 1.8f); // short legs step more often
	}
	if (!Next) { Next = Set->Idle; }
	if (Next != Base)
	{
		if (Base == Set->Sit || Base == Set->Sleep || Base == Set->Eat || (bWorked && !bWorks)) { Blend = 0.35f; } // gets up
		if (Next == Set->Idle && Base && Set->Ready.Num() && Speed <= 10.f) { Blend = FMath::Max(Blend, 0.45f); } // relaxes
		FadeSeconds = Blend;
		Base = Next;
		BaseTime = 0.f;
		++BaseChanges;
	}
	bWorked = bWorks;
	bBaseLoops = bLoops;
	bRides = bMounted && Me->GetMount()->GetGaits() && Base == Me->GetMount()->GetGaits()->RiderStand;
	if (Base)
	{
		const float Length = FMath::Max(0.01f, Base->GetPlayLength());
		BaseTime += Rate * DeltaSeconds;
		BaseTime = bLoops ? FMath::Fmod(BaseTime + Length, Length) : FMath::Min(BaseTime, Length);
		if (Base == Set->Sleep && Length > 4.f && BaseTime >= Length) { BaseTime -= 3.f; } // the last three seconds are one breath
	}

	// ---- Upper body ----
	const float Health = Me->Attributes ? Me->Attributes->GetHealth() : 0.f;
	if (Health < LastHealth - 1.f) { PlayAction(EMMOAction::Hit); }
	LastHealth = Health;

	bool bEnds = Me->IsMMODead();
	if (Action != EMMOAction::None && ActionSequence)
	{
		const float Length = ActionSequence->GetPlayLength();
		ActionTime += DeltaSeconds;
		if (Action == EMMOAction::Cast) { ActionTime = FMath::Fmod(ActionTime, Length); CastSeconds -= DeltaSeconds; bEnds |= CastSeconds <= 0.f; }
		else { bEnds |= ActionTime > Length - 0.12f; ActionTime = FMath::Min(ActionTime, Length); }
	}
	else { bEnds = true; }
	ActionWeight = FMath::Clamp(ActionWeight + DeltaSeconds * (bEnds ? -7.f : 12.f), 0.f, 1.f);
	if (bEnds && ActionWeight <= 0.f) { Action = EMMOAction::None; }
	// ---- Arms of a VR player ----
	const bool bHands = Me->GetReplicatedViewMode() == EMMOViewMode::VR && !Me->IsMMODead() && !Me->IsIncapacitated();
	if (bHands && GetSkelMeshComponent())
	{
		const FMMOVRPoseState& Pose = Me->GetVRPose();
		const FTransform ToMesh = Me->GetActorTransform() * GetSkelMeshComponent()->GetComponentTransform().Inverse();
		const FVector At[2] = { Pose.LeftHandLocation, Pose.RightHandLocation };
		const uint32 Turn[2] = { Pose.PackedLeftHandRot, Pose.PackedRightHandRot };
		// One's own hands must not trail. Those of others arrive a few times a second.
		const float Alpha = Me->IsLocallyControlled() || HandWeight <= 0.f ? 1.f : 1.f - FMath::Exp(-14.f * DeltaSeconds);
		for (int32 i = 0; i < 2; ++i)
		{
			const FTransform Wanted = FTransform(FMMOVRPoseState::UnpackRotator(Turn[i]), At[i]) * ToMesh;
			Hands[i].Blend(FTransform(Hands[i]), Wanted, Alpha);
		}
	}
	HandWeight = FMath::FInterpConstantTo(HandWeight, bHands ? 1.f : 0.f, DeltaSeconds, 4.f);

	const bool bStands = Speed <= 10.f && !bMounted && AirTime <= 0.f;
	StandWeight = FMath::FInterpConstantTo(StandWeight, bStands ? 1.f : 0.f, DeltaSeconds, 6.f);

	// ---- Feet, turn of the whole body, head ----
	const bool bUpright = bStands && !Me->IsMMODead() && (Base == Stand || Base == Set->Idle || Base == Set->Stunned);
	UpdateFeet(float(Me->GetActorRotation().Yaw), bUpright, DeltaSeconds);

	const UAnimMontage* Montage = GetCurrentActiveMontage();
	const bool bTurning = bSpin && Montage && Montage_GetPosition(Montage) < 0.72f * Montage->GetPlayLength();
	if (!Montage) { bSpin = false; }
	SpinWeight = FMath::FInterpConstantTo(SpinWeight, bTurning ? 1.f : 0.f, DeltaSeconds, 5.f);

	FRotator Look = Me->GetLook();
	const bool bLooks = !Me->IsMMODead() && !Me->IsIncapacitated() && !(bWholeBody && Montage) && !bTurning && !bWorks && Base != Set->Sleep && Base != Set->Eat;
	// Nobody has an owl's neck: what lies behind is not looked at, and on the way there the head comes back.
	const float Side = float(Look.Yaw), Beyond = 1.f - FMath::SmoothStep(105.f, 160.f, FMath::Abs(Side));
	const float WantedYaw = bLooks ? FMath::Clamp(Side, -72.f, 72.f) * Beyond : 0.f;
	const float WantedPitch = bLooks ? FMath::Clamp(float(Look.Pitch) * 0.8f, -38.f, 48.f) * (0.35f + 0.65f * Beyond) : 0.f;
	LookYaw = FMath::FInterpTo(LookYaw, WantedYaw, DeltaSeconds, 9.f);
	LookPitch = FMath::FInterpTo(LookPitch, WantedPitch, DeltaSeconds, 9.f);
	LookChest = FMath::FInterpTo(LookChest, Montage || Action != EMMOAction::None ? 0.6f : 0.22f, DeltaSeconds, 8.f);
}
