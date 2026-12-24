#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "IrontideData.h"
#include "Soldier.generated.h"

class UStaticMeshComponent;

/** A rifleman of the garrison. Simple shapes stand in for the model until the browser game's soldiers are converted. */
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

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Body;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> Head;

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
