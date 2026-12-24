#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "IrontideData.h"
#include "RifleComponent.generated.h"

/** Fires, aims and reloads the player's rifle. It belongs to an AIrontideCharacter. */
UCLASS()
class URifleComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URifleComponent();

	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Start a reload if there is something to load. */
	void Reload();
	/** Fill the magazine and the spare ammunition, for a new life. */
	void Refill();

	const FGunStats& Stats() const { return Gun; }
	int32 Ammo() const { return Rounds; }
	int32 Spare() const { return SpareRounds; }
	bool IsReloading() const { return ReloadLeft > 0; }
	/** How far the rifle is raised to the eye, from 0 to 1. */
	float Aim() const { return AimAmount; }
	/** Half angle of the cone in which bullets leave, in radians. */
	float Spread() const;
	/** How far the reload has come, from 0 to 1. It is 0 without a reload. */
	float ReloadShare() const { return ReloadLeft > 0 ? 1 - ReloadLeft / ReloadLength : 0; }
	/** World time of the last hit on a soldier, for the hit marker. */
	double LastHitTime = -10;

	bool bTrigger = false;
	bool bWantsAim = false;

private:
	void Fire();

	FGunStats Gun;
	int32 Rounds = 0;
	int32 SpareRounds = 0;
	int32 ShotIndex = 0;
	float AimAmount = 0;
	float Bloom = 0;
	float ReloadLeft = 0;
	float ReloadLength = 1;
	float ShotWait = 0;
	float SinceShot = 10;
};
