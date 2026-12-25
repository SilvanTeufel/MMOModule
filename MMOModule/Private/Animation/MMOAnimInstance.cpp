// Copyright 2026 Silvan Teufel / Teufel-Engineering.com All Rights Reserved.

#include "Animation/MMOAnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimMontage.h"
#include "Animation/AnimSequence.h"
#include "Characters/MMOPlayerCharacter.h"
#include "GAS/AttributeSetBase.h"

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
		const UAnimMontage* Montage = From->GetCurrentActiveMontage();
		Slot = Montage && Montage->SlotAnimTracks.Num() ? Montage->SlotAnimTracks[0].SlotName : Slot;
		bWholeBody = From->bWholeBody;
		if (BaseChanges != From->BaseChanges)
		{
			BaseChanges = From->BaseChanges;
			Frozen = Shown;
			Fade = 0.f;
		}
		Fade = FMath::Min(1.f, Fade + DeltaSeconds / 0.16f);
	}

	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!Base)
		{
			Output.ResetToRefPose();
			return true;
		}
		Sample(*Base, BaseTime, bBaseLoops, Output);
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
				const int32 Start = Bones.GetPoseBoneIndexForBoneName(UpperBody);
				const FCompactPoseBoneIndex First = Start != INDEX_NONE ? Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Start)) : FCompactPoseBoneIndex(INDEX_NONE);
				for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex()) // parents come first
				{
					const FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone);
					Upper[Bone.GetInt()] = Bone == First || (Parent.GetInt() != INDEX_NONE && Upper[Parent.GetInt()]);
				}
			}
			auto Mix = [&](const FPoseContext& Over, float Amount, float Legs)
			{
				for (const FCompactPoseBoneIndex Bone : Pose.ForEachBoneIndex())
				{
					const float Weight = Amount * (Upper[Bone.GetInt()] ? 1.f : Legs);
					if (Weight <= UE_KINDA_SMALL_NUMBER) { continue; }
					FTransform Mixed;
					Mixed.Blend(Pose[Bone], Over.Pose[Bone], Weight);
					Pose[Bone] = Mixed;
				}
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
				Mix(Over, 1.f, bWholeBody ? 1.f : StandWeight);
			}
		}
		return true;
	}

private:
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
	float BaseTime = 0.f, ActionTime = 0.f, ActionWeight = 0.f, StandWeight = 0.f, Fade = 1.f;
	bool bBaseLoops = true, bActionLoops = false;
	int32 BaseChanges = 0;
	FName UpperBody, Slot;
	bool bWholeBody = false;
	TArray<FTransform> Shown, Frozen;
	TBitArray<> Upper;
	uint16 UpperSerial = 0;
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
	bWholeBody = Me && Me->GetAnimSet() && Me->GetAnimSet()->MountUp == Montage;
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

void UMMOAnimInstance::NativeUpdateAnimation(float DeltaSeconds)
{
	Super::NativeUpdateAnimation(DeltaSeconds);
	const AMMOPlayerCharacter* Me = Cast<AMMOPlayerCharacter>(TryGetPawnOwner());
	const UMMOAnimSet* Set = Me ? Me->GetAnimSet() : nullptr;
	if (!Set) { return; }
	UpperBody = Set->UpperBody;

	const FVector Velocity = Me->GetVelocity();
	const float Speed = Velocity.Size2D();
	const bool bMounted = Me->GetMount() != nullptr;
	// On a slope the height changes as well, but never faster than the walk itself.
	const bool bRises = !bMounted && FMath::Abs(Velocity.Z) > 100.f + 0.8f * Speed;
	AirTime = bRises ? 0.15f : FMath::Max(0.f, AirTime - DeltaSeconds); // at the top of a jump the speed is zero

	const UAnimSequence* Next = Set->Idle;
	float Rate = 1.f;
	bool bLoops = true;
	if (Me->IsMMODead())        { Next = Set->Death; bLoops = false; }
	else if (bMounted)          { Next = Set->Sit; }
	else if (AirTime > 0.f)     { Next = Velocity.Z > 0.f ? Set->Jump : Set->Fall; bLoops = Next == Set->Fall; }
	else if (Speed > 10.f)
	{
		const bool bBack = FVector::DotProduct(Velocity.GetSafeNormal2D(), Me->GetActorForwardVector()) < -0.3;
		// Who already runs keeps running down to a lower speed, so nobody flickers at the border.
		const bool bRun = !bBack && Speed > (Base == Set->Run ? 280.f : 330.f);
		Next = bRun ? Set->Run : Set->Walk;
		Rate = Speed / FMath::Max(1.f, bRun ? Set->RunSpeed : Set->WalkSpeed) * (bBack ? -1.f : 1.f);
	}
	if (!Next) { Next = Set->Idle; }
	if (Next != Base)
	{
		Base = Next;
		BaseTime = 0.f;
		++BaseChanges;
	}
	bBaseLoops = bLoops;
	if (Base)
	{
		const float Length = FMath::Max(0.01f, Base->GetPlayLength());
		BaseTime += Rate * DeltaSeconds;
		BaseTime = bLoops ? FMath::Fmod(BaseTime + Length, Length) : FMath::Min(BaseTime, Length);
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
	const bool bStands = Speed <= 10.f && !bMounted && AirTime <= 0.f;
	StandWeight = FMath::FInterpConstantTo(StandWeight, bStands ? 1.f : 0.f, DeltaSeconds, 6.f);
}
