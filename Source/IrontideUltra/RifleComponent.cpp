#include "RifleComponent.h"

#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IrontideCharacter.h"
#include "IrontideUltra.h"
#include "RifleView.h"
#include "Soldier.h"

namespace
{
	/** Seconds after a shot during which the spread does not shrink yet. */
	constexpr float BloomHold = 0.16f;
	/** Seconds without a shot after which the recoil pattern starts again. */
	constexpr float PatternReset = 0.35f;
	/** Shots that one frame may catch up on, so that a long frame does not empty the magazine. */
	constexpr int32 MaxShotsPerFrame = 3;
}

URifleComponent::URifleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void URifleComponent::BeginPlay()
{
	Super::BeginPlay();
	Gun = GetWorld()->GetGameInstance()->GetSubsystem<UIrontideData>()->Carbine;
	Refill();
}

void URifleComponent::Refill()
{
	Rounds = Gun.Magazine;
	SpareRounds = Gun.Reserve;
	ReloadLeft = 0;
}

void URifleComponent::Reload()
{
	if (ReloadLeft > 0 || Rounds >= Gun.Magazine || SpareRounds <= 0)
	{
		return;
	}
	ReloadLeft = ReloadLength = Rounds > 0 ? Gun.ReloadSeconds : Gun.ReloadEmptySeconds;
}

float URifleComponent::Spread() const
{
	const ACharacter* Owner = CastChecked<ACharacter>(GetOwner());
	const UCharacterMovementComponent* Movement = Owner->GetCharacterMovement();
	float Hip = Gun.SpreadHip * (Owner->bIsCrouched ? Gun.SpreadCrouch : 1);
	Hip += Gun.SpreadMove * FMath::Min(1.f, Movement->Velocity.Size2D() / FMath::Max(1.f, Movement->MaxWalkSpeed));
	Hip += Movement->IsFalling() ? Gun.SpreadJump : 0;
	return FMath::Lerp(Hip, Gun.SpreadAds, AimAmount) + Bloom;
}

void URifleComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const AIrontideCharacter* Owner = CastChecked<AIrontideCharacter>(GetOwner());
	const bool bReady = Owner->IsAlive() && !Owner->IsSprinting();

	if (ReloadLeft > 0 && (ReloadLeft -= DeltaTime) <= 0)
	{
		const int32 Loaded = FMath::Min(Gun.Magazine - Rounds, SpareRounds);
		Rounds += Loaded;
		SpareRounds -= Loaded;
	}

	const float AimTarget = bWantsAim && bReady && ReloadLeft <= 0 ? 1 : 0;
	AimAmount = FMath::FInterpConstantTo(AimAmount, AimTarget, DeltaTime, 1 / Gun.AdsSeconds);

	SinceShot += DeltaTime;
	if (SinceShot > BloomHold)
	{
		Bloom *= FMath::Exp(-Gun.BloomRecover * DeltaTime);
	}
	if (SinceShot > PatternReset)
	{
		ShotIndex = 0;
	}

	ShotWait -= DeltaTime;
	for (int32 Shot = 0; Shot < MaxShotsPerFrame && ShotWait <= 0 && bTrigger && bReady && ReloadLeft <= 0; ++Shot)
	{
		if (Rounds <= 0)
		{
			Reload();
			break;
		}
		Fire();
		ShotWait += 60 / Gun.RoundsPerMinute;
	}
	// Time without shooting must not be saved up for later shots.
	ShotWait = FMath::Max(ShotWait, 0.f);
}

void URifleComponent::Fire()
{
	AIrontideCharacter* Owner = CastChecked<AIrontideCharacter>(GetOwner());
	AController* Controller = Owner->GetController();
	FVector Eye;
	FRotator View;
	Owner->GetActorEyesViewPoint(Eye, View);
	const FVector Direction = FMath::VRandCone(View.Vector(), Spread());
	const FVector End = Eye + Direction * Gun.Range;

	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IrontideRifle), true, Owner);
	const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Eye, End, ECC_Visibility, Params);
	if (ASoldier* Soldier = Cast<ASoldier>(Hit.GetActor()))
	{
		const float Damage = Gun.DamageAt(Hit.Distance) * (Soldier->IsHead(Hit.ImpactPoint) ? Gun.Headshot : 1);
		Soldier->TakeDamage(Damage, FPointDamageEvent(Damage, Hit, Direction, nullptr), Controller, Owner);
		LastHitTime = GetWorld()->GetTimeSeconds();
	}
	Owner->GetRifleView().Kick();
#if ENABLE_DRAW_DEBUG
	// Stand-ins until the game has its own tracers and impact effects.
	const FVector Muzzle = Owner->GetRifleView().Muzzle();
	DrawDebugLine(GetWorld(), Muzzle, bHit ? Hit.ImpactPoint : End, FColor(255, 210, 130), false, 0.04f, 0, 0.6f);
	if (bHit)
	{
		DrawDebugPoint(GetWorld(), Hit.ImpactPoint, 6, FColor(40, 36, 32), false, 4);
	}
#endif

	--Rounds;
	SinceShot = 0;
	Bloom = FMath::Min(Gun.BloomMax, Bloom + FMath::Lerp(Gun.Bloom, Gun.BloomAds, AimAmount));
	if (!Gun.Recoil.IsEmpty() && Controller)
	{
		const FVector2f Kick = Gun.Recoil[ShotIndex];
		Controller->SetControlRotation(Controller->GetControlRotation() + FRotator(Kick.X, Kick.Y, 0));
		if (++ShotIndex >= Gun.Recoil.Num())
		{
			ShotIndex = FMath::Clamp(Gun.RecoilLoop, 0, Gun.Recoil.Num() - 1);
		}
	}
}
