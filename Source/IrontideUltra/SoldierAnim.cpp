#include "SoldierAnim.h"

#include "Animation/AnimSequence.h"
#include "IrontideUltra.h"

namespace
{
	const TCHAR* const LoopNames[SoldierLoops] = {TEXT("Idle"), TEXT("Forward"), TEXT("Backward"), TEXT("Left"), TEXT("Right"), TEXT("Sprint")};
	/** Speeds at which the loops were recorded, in cm/s. */
	constexpr float WalkSpeed = 290;
	constexpr float SprintSpeed = 500;
	/** Below this speed the soldier stands. */
	constexpr float StandSpeed = 25;
	/** How fast the weights follow a change, per second. */
	constexpr float BlendRate = 9;
	constexpr float MaxPitch = 50;
	const FName PitchBone(TEXT("Spine1"));
}

bool USoldierAnim::LoadLoops(const FString& Folder)
{
	Loops.Reset();
	bool bComplete = true;
	for (const TCHAR* Name : LoopNames)
	{
		const FString Path = FString::Printf(TEXT("%s/%s.%s"), *Folder, Name, Name);
		UAnimSequence* Loop = LoadObject<UAnimSequence>(nullptr, *Path);
		if (!Loop)
		{
			UE_LOG(LogIrontide, Warning, TEXT("%s is missing. Run Content/Python/build_soldiers.py"), *Path);
			bComplete = false;
		}
		Loops.Add(Loop);
	}
	// Neighbours must not breathe and step together.
	Phase = FMath::FRand();
	IdlePhase = FMath::FRand();
	return bComplete;
}

void USoldierAnim::Drive(const FVector2f& Velocity, bool bSprints, float Pitch, float DeltaSeconds)
{
	float Wanted[SoldierLoops] = {};
	const auto Weight = [&Wanted](ESoldierLoop Loop) -> float& { return Wanted[static_cast<int32>(Loop)]; };
	const float Speed = Velocity.Size();
	if (Speed < StandSpeed)
	{
		Weight(ESoldierLoop::Idle) = 1;
	}
	else if (bSprints)
	{
		Weight(ESoldierLoop::Sprint) = 1;
	}
	else
	{
		const float Moving = FMath::Min(1.f, Speed / (WalkSpeed * 0.5f));
		const float Ahead = Velocity.X / Speed;
		const float Aside = Velocity.Y / Speed;
		// The squares of both parts add up to 1.
		Weight(Ahead > 0 ? ESoldierLoop::Forward : ESoldierLoop::Backward) = Ahead * Ahead * Moving;
		Weight(Aside > 0 ? ESoldierLoop::Right : ESoldierLoop::Left) = Aside * Aside * Moving;
		Weight(ESoldierLoop::Idle) = 1 - Moving;
	}
	const float Blend = 1 - FMath::Exp(-BlendRate * DeltaSeconds);
	for (int32 Index = 0; Index < SoldierLoops; ++Index)
	{
		Weights[Index] += (Wanted[Index] - Weights[Index]) * Blend;
	}
	AimPitch += (FMath::Clamp(bSprints ? 0.f : Pitch, -MaxPitch, MaxPitch) - AimPitch) * Blend;

	const auto Advance = [this, DeltaSeconds](float& Value, ESoldierLoop Loop, float Rate)
	{
		const int32 Index = static_cast<int32>(Loop);
		const float Length = Loops.IsValidIndex(Index) && Loops[Index] ? Loops[Index]->GetPlayLength() : 1;
		Value = FMath::Frac(Value + DeltaSeconds * Rate / FMath::Max(Length, 0.1f));
	};
	Advance(Phase, bSprints ? ESoldierLoop::Sprint : ESoldierLoop::Forward, Speed / (bSprints ? SprintSpeed : WalkSpeed));
	Advance(IdlePhase, ESoldierLoop::Idle, 1);
}

void FSoldierAnimProxy::PreUpdate(UAnimInstance* Instance, float DeltaSeconds)
{
	FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
	const USoldierAnim* Source = CastChecked<USoldierAnim>(Instance);
	for (int32 Index = 0; Index < SoldierLoops; ++Index)
	{
		Loops[Index] = Source->Loops.IsValidIndex(Index) ? Source->Loops[Index] : nullptr;
		Weights[Index] = Source->Weights[Index];
	}
	Phase = Source->Phase;
	IdlePhase = Source->IdlePhase;
	AimPitch = Source->AimPitch;
}

bool FSoldierAnimProxy::Evaluate(FPoseContext& Output)
{
	Output.ResetToRefPose();
	float Total = 0;
	for (int32 Index = 0; Index < SoldierLoops; ++Index)
	{
		if (!Loops[Index] || Weights[Index] < 0.01f)
		{
			continue;
		}
		const float At = Index == static_cast<int32>(ESoldierLoop::Idle) ? IdlePhase : Phase;
		FPoseContext Sample(Output);
		FAnimationPoseData Data(Sample);
		Loops[Index]->GetAnimationPose(Data, FAnimExtractContext(static_cast<double>(At * Loops[Index]->GetPlayLength())));
		// Mixing in one loop after the other with its share of the sum so far gives the weighted average.
		Total += Weights[Index];
		const float Share = Weights[Index] / Total;
		for (const FCompactPoseBoneIndex Bone : Output.Pose.ForEachBoneIndex())
		{
			Output.Pose[Bone].BlendWith(Sample.Pose[Bone], Share);
		}
	}
	Output.Pose.NormalizeRotations();
	Pitch(Output.Pose);
	return true;
}

void FSoldierAnimProxy::Pitch(FCompactPose& Pose) const
{
	const FBoneContainer& Bones = Pose.GetBoneContainer();
	const int32 Index = Bones.GetPoseBoneIndexForBoneName(PitchBone);
	if (Index == INDEX_NONE)
	{
		return;
	}
	const FCompactPoseBoneIndex Bone = Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(Index));
	if (Bone == INDEX_NONE)
	{
		return;
	}
	FQuat Above = FQuat::Identity;
	for (FCompactPoseBoneIndex Parent = Bones.GetParentBoneIndex(Bone); Parent != INDEX_NONE; Parent = Bones.GetParentBoneIndex(Parent))
	{
		Above = Pose[Parent].GetRotation() * Above;
	}
	// The mesh looks along -Y, so X is its side. A positive turn around X moves -Y down, hence the sign.
	const FQuat Turn(FVector::XAxisVector, FMath::DegreesToRadians(-AimPitch));
	Pose[Bone].SetRotation((Above.Inverse() * Turn * Above * Pose[Bone].GetRotation()).GetNormalized());
}
