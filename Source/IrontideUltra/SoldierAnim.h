#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "SoldierAnim.generated.h"

class UAnimSequence;

/** The loops that Tools/bake_soldier.mjs records. The names of the assets are the same. */
enum class ESoldierLoop : uint8
{
	Idle, Forward, Backward, Left, Right, Sprint, Count
};

inline constexpr int32 SoldierLoops = static_cast<int32>(ESoldierLoop::Count);

/** Mixes the loops on a worker thread. */
USTRUCT()
struct FSoldierAnimProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()

	FSoldierAnimProxy() = default;
	explicit FSoldierAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	/** Turn the chest up or down, and with it the arms, the gun and the head. */
	void Pitch(FCompactPose& Pose) const;

	const UAnimSequence* Loops[SoldierLoops] = {};
	float Weights[SoldierLoops] = {};
	float Phase = 0;
	float IdlePhase = 0;
	float AimPitch = 0;
};

/**
 * Animates a soldier from its speed and aim, without an animation blueprint.
 *
 * All steps share one phase, so that a change of direction does not mix a left step with a right one.
 */
UCLASS(Transient)
class USoldierAnim : public UAnimInstance
{
	GENERATED_BODY()

public:
	/** Load the loops from a folder of animation assets. Returns false and logs what is missing. */
	bool LoadLoops(const FString& Folder);

	/**
	 * Set what the soldier does in this frame.
	 * @param Velocity speed over the ground in cm/s, relative to where the soldier looks: X forward, Y right
	 * @param bSprints gun low instead of at the shoulder
	 * @param Pitch aim in degrees, up is positive
	 */
	void Drive(const FVector2f& Velocity, bool bSprints, float Pitch, float DeltaSeconds);

protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FSoldierAnimProxy(this); }

private:
	friend FSoldierAnimProxy;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UAnimSequence>> Loops;
	float Weights[SoldierLoops] = {1};
	/** Place in the steps and in the breathing, from 0 to 1. */
	float Phase = 0;
	float IdlePhase = 0;
	float AimPitch = 0;
};
