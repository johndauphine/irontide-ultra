#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "IrontideData.h"
#include "IrontideCharacter.generated.h"

class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class URifleComponent;
class URifleView;
struct FInputActionValue;

/** The operator that the player controls, in first person. */
UCLASS(Config = Game)
class AIrontideCharacter : public ACharacter
{
	GENERATED_BODY()

public:
	AIrontideCharacter();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void PawnClientRestart() override;
	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;
	virtual float TakeDamage(float Damage, const FDamageEvent& Event, AController* EventInstigator, AActor* DamageCauser) override;
	virtual FVector GetPawnViewLocation() const override;

	bool IsAlive() const { return Health > 0; }
	bool IsSprinting() const;
	float HealthShare() const { return Health / Stats.Health; }
	const URifleComponent& GetRifle() const { return *Rifle; }
	URifleView& GetRifleView() const { return *RifleView; }

private:
	void CreateInput();
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void LookStick(const FInputActionValue& Value);
	/** Factor on the turn rate while the rifle is raised. */
	float AimSlowdown() const;

	/** Turn rate of the mouse, where 1 is the speed of the browser game. Set it in Config/DefaultGame.ini. */
	UPROPERTY(Config)
	float MouseSensitivity = 1;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UCameraComponent> Camera;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<URifleComponent> Rifle;
	UPROPERTY(VisibleAnywhere)
	TObjectPtr<URifleView> RifleView;

	// The input is made in code, so that the project needs no input assets.
	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> Mapping;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> MoveAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> LookStickAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> JumpAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> SprintAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> CrouchAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> FireAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> AimAction;
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> ReloadAction;

	FPlayerStats Stats;
	float Health = 100;
	float SinceDamage = 0;
	bool bSprintHeld = false;
};
