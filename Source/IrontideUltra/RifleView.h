#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "IrontideData.h"
#include "RifleView.generated.h"

class UCameraComponent;
class UPointLightComponent;
class UStaticMeshComponent;

/**
 * The rifle and the arms that the player sees, attached to the camera of an AIrontideCharacter.
 *
 * It only shows what URifleComponent does. The component itself stays at the eye, and Gun moves in front of it: X is
 * forward, Y right and Z up. Until the hands have their own animation, a reload lowers the whole rifle out of view.
 */
UCLASS()
class URifleView : public USceneComponent
{
	GENERATED_BODY()

public:
	URifleView();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Play the jolt, the bolt and the flash of one shot. */
	void Kick();
	/** The muzzle in the world. */
	FVector Muzzle() const;

private:
	/** Make the parts. They belong to the actor, like any other component. */
	void Build();

	UPROPERTY(Transient)
	TObjectPtr<UCameraComponent> Camera;
	/** The origin of the gun: at its grip. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Gun;
	/** Turns the imported meshes, whose muzzle points along -Y, forward. */
	UPROPERTY(Transient)
	TObjectPtr<USceneComponent> Model;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UStaticMeshComponent>> Parts;
	UPROPERTY(Transient)
	TObjectPtr<UPointLightComponent> Flash;

	FGunStats Stats;
	/** Strength of the last jolts, which fades out. X is the push back, Y the turn. */
	FVector2f Jolt = FVector2f::ZeroVector;
	float JoltSide = 1;
	/** How far the bolt is open, from 0 to 1. */
	float BoltOpen = 0;
	float FlashLeft = 0;
	float SprintShare = 0;
	float WalkShare = 0;
	/** Phase of the steps in radians. One full turn is two steps. */
	float Steps = 0;
	/** The view drags the gun behind it: yaw and pitch in degrees. */
	FVector2f Lag = FVector2f::ZeroVector;
	FRotator LastView = FRotator::ZeroRotator;
};
