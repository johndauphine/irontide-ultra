#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "IrontideData.h"
#include "Soldier.generated.h"

class USoldierAnim;

/** A rifleman of the garrison. Content/Python/build_soldiers.py imports its model. */
UCLASS()
class ASoldier : public ACharacter
{
	GENERATED_BODY()

public:
	ASoldier();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual float TakeDamage(float Damage, const FDamageEvent& Event, AController* EventInstigator, AActor* DamageCauser) override;

	bool IsAlive() const { return Health > 0; }
	/** Whether a point on the body belongs to the head. */
	bool IsHead(const FVector& Point) const;

private:
	/** Go closer, back off or stop, depending on the distance and on whether the target is in sight. */
	void Decide(const APawn& Target, bool bSees);
	void Shoot(const APawn& Target);

	/** Load the model and its loops. */
	void Dress();
	/** Let physics take over the body, pushed along the bullet. */
	void Fall(const FVector& Push);
	/** The muzzle of the gun in the hands, for tracers. */
	FVector MuzzleAt() const;

	UPROPERTY(Transient)
	TObjectPtr<USoldierAnim> Anim;

	FSoldierStats Stats;
	float Health = 100;
	/** Seconds until the next decision. */
	float DecideIn = 0;
	/** Seconds until the next shot. */
	float ShotIn = 1;
	int32 ShotsLeft = 0;
	/** Seconds for which the target has been in sight. The aim gets better with it. */
	float Seen = 0;
};
