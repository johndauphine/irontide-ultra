#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "IrontideData.generated.h"

class FJsonObject;

/** Centimetres in one metre. The JSON files use metres. */
inline constexpr float MetresToUnits = 100.f;

/** Handling of one gun. Distances are in centimetres, angles in radians unless noted. */
struct FGunStats
{
	FString Name;
	float RoundsPerMinute = 600;
	int32 Magazine = 30;
	int32 Reserve = 210;
	float Damage = 30;
	float Headshot = 1.5f;
	float Range = 20000;
	/** Damage factor by distance: X is the distance, Y the factor. */
	TArray<FVector2f> Falloff;
	float SpreadHip = 0.026f;
	float SpreadAds = 0;
	float SpreadMove = 0;
	float SpreadJump = 0;
	float SpreadCrouch = 1;
	float Bloom = 0;
	float BloomAds = 0;
	float BloomMax = 0;
	float BloomRecover = 7;
	/** Kick per shot in degrees: X is up, Y is right. After the last entry it goes on from RecoilLoop. */
	TArray<FVector2f> Recoil;
	int32 RecoilLoop = 0;
	float AdsSeconds = 0.235f;
	float ReloadSeconds = 2;
	float ReloadEmptySeconds = 2.6f;
	float Zoom = 1.3f;
	float Mobility = 1;

	/** Damage of one bullet at a distance, linear between the listed points. */
	float DamageAt(float Distance) const;
};

/** Movement and health of the player, in centimetres and seconds. */
struct FPlayerStats
{
	float Walk = 480;
	float Sprint = 660;
	float Crouch = 260;
	float AdsFactor = 0.6f;
	float Accelerate = 6200;
	float Brake = 4800;
	float JumpHeight = 100;
	float Radius = 32;
	float Height = 180;
	float CrouchHeight = 125;
	float Eye = 168;
	float CrouchEye = 110;
	float Health = 100;
	float RegenDelay = 4.5f;
	float RegenRate = 42;
};

/** One kind of soldier. Distances are in centimetres, angles in radians. */
struct FSoldierStats
{
	float Health = 100;
	float Armour = 1;
	float Damage = 9;
	float RoundsPerMinute = 600;
	FIntPoint Burst = FIntPoint(3, 6);
	FVector2f Pause = FVector2f(0.9f, 1.9f);
	/** Aiming error at first contact and after a long aim. */
	FVector2f Spread = FVector2f(0.07f, 0.026f);
	/** Distances between which the soldier likes to fight. */
	FVector2f Range = FVector2f(1000, 2600);
	float CombatSpeed = 290;
	float SprintSpeed = 500;
};

/**
 * Gameplay numbers of the browser game, read from SourceData once when the game starts.
 * A value that is missing keeps the default above and is reported in the log.
 */
UCLASS()
class UIrontideData : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	FGunStats Carbine;
	FPlayerStats Player;
	FSoldierStats Rifleman;
	/** Number of soldiers in each wave of the first mission phase. */
	TArray<int32> YardWaves;
	/** Damage factor for a hit on the head of a soldier. */
	float HeadDamage = 3.2f;

private:
	void LoadGun(const FJsonObject& Gun);
	void LoadPlayer(const FJsonObject& Movement);
	void LoadSoldier(const FJsonObject& Soldier);
	void LoadWaves(const FJsonObject& Mission);
};
