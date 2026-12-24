#include "Soldier.h"

#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/DamageEvents.h"
#include "Engine/GameInstance.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IrontideCharacter.h"
#include "IrontideGameMode.h"
#include "IrontideUltra.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "SoldierAnim.h"

namespace
{
	constexpr float HalfHeight = 90;
	/** The joint of the head sits this far above the chin, in centimetres. */
	constexpr float ChinBelowJoint = 3;
	/** Heights above the middle of the body, in centimetres. The first one is for a soldier without a model. */
	constexpr float HeadFrom = 58;
	constexpr float EyeHeight = 70;
	constexpr float GunHeight = 45;
	/** Seconds in sight after which the aim is as good as it gets. */
	constexpr float SteadyAfter = 4;
	/** Seconds in sight before the first shot, so that the player can react. */
	constexpr float Reaction = 0.45f;
	constexpr float SightRange = 9000;
	/** Sideways aiming error at the target in centimetres, on top of the angle. */
	constexpr float AimWander = 30;
	/** How much each metre per second of the target's and of the soldier's own speed widens the error. */
	constexpr float TargetSpeedError = 0.17f;
	constexpr float OwnSpeedError = 0.18f;
	constexpr float CrouchError = 1.12f;
	constexpr float BodySeconds = 12;
	const TCHAR* const ModelFolder = TEXT("/Game/IrontideSoldiers/Models");
	const FName HeadBone(TEXT("Head"));
	const FName GunBone(TEXT("Gun"));
	const FName PelvisBone(TEXT("Pelvis"));
	/** The muzzle relative to the bone of the gun, which points along -Y. From SourceData/rifleman_motion.json. */
	const FVector GunMuzzle(0, -57.25, 4.5);
	/** Speed that a bullet gives to a falling body, in cm/s for each point of damage. */
	constexpr float PushPerDamage = 3;
	/** Faster than this, a soldier without a target lowers the gun and runs. */
	constexpr float SprintFrom = 330;
}

ASoldier::ASoldier()
{
	PrimaryActorTick.bCanEverTick = true;
	AutoPossessAI = EAutoPossessAI::PlacedInWorldOrSpawned;
	AIControllerClass = AAIController::StaticClass();
	GetCapsuleComponent()->SetCapsuleSize(34, HalfHeight);
	GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	GetCharacterMovement()->bOrientRotationToMovement = false;
	GetCharacterMovement()->bUseControllerDesiredRotation = true;
	GetCharacterMovement()->RotationRate = FRotator(0, 420, 0);
	bUseControllerRotationYaw = false;

	// The model stands on the ground and looks along -Y. The actor's origin is in the middle, and it looks along X.
	GetMesh()->SetRelativeLocationAndRotation(FVector(0, 0, -HalfHeight), FRotator(0, 90, 0));
	GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	GetMesh()->SetAnimInstanceClass(USoldierAnim::StaticClass());
}

void ASoldier::BeginPlay()
{
	Super::BeginPlay();
	Stats = GetGameInstance()->GetSubsystem<UIrontideData>()->Rifleman;
	Health = Stats.Health;
	Dress();
}

void ASoldier::Dress()
{
	const FString Path = FString::Printf(TEXT("%s/SK_rifleman.SK_rifleman"), ModelFolder);
	USkeletalMesh* Model = LoadObject<USkeletalMesh>(nullptr, *Path);
	if (!Model)
	{
		UE_LOG(LogIrontide, Warning, TEXT("%s is missing. Run Content/Python/build_soldiers.py"), *Path);
		return;
	}
	GetMesh()->SetSkeletalMesh(Model);
	Anim = Cast<USoldierAnim>(GetMesh()->GetAnimInstance());
	if (Anim)
	{
		Anim->LoadLoops(ModelFolder);
	}
}

FVector ASoldier::MuzzleAt() const
{
	return GetMesh()->DoesSocketExist(GunBone)
		? GetMesh()->GetSocketTransform(GunBone).TransformPosition(GunMuzzle)
		: GetActorLocation() + FVector(0, 0, GunHeight) + GetActorForwardVector() * 45;
}

bool ASoldier::IsHead(const FVector& Point) const
{
	const bool bModel = GetMesh()->DoesSocketExist(HeadBone);
	return Point.Z > (bModel ? GetMesh()->GetSocketLocation(HeadBone).Z - ChinBelowJoint : GetActorLocation().Z + HeadFrom);
}

void ASoldier::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const AIrontideCharacter* Target = Cast<AIrontideCharacter>(UGameplayStatics::GetPlayerPawn(this, 0));
	AAIController* Brain = Cast<AAIController>(GetController());
	if (!IsAlive() || !Brain)
	{
		return;
	}
	if (Anim)
	{
		const FVector Local = GetActorRotation().UnrotateVector(GetVelocity());
		const bool bSprints = Seen <= 0 && Local.X > SprintFrom;
		const float Pitch = Target && Seen > 0 ? (Target->GetPawnViewLocation() - GetActorLocation() - FVector(0, 0, GunHeight)).Rotation().Pitch : 0;
		Anim->Drive(FVector2f(Local.X, Local.Y), bSprints, Pitch, DeltaTime);
	}
	if (!Target || !Target->IsAlive())
	{
		Brain->StopMovement();
		return;
	}

	const FVector Eye = GetActorLocation() + FVector(0, 0, EyeHeight);
	const FVector Aim = Target->GetPawnViewLocation();
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IrontideSight), true, this);
	Params.AddIgnoredActor(Target);
	const bool bSees = FVector::DistSquared(Eye, Aim) < FMath::Square(SightRange)
		&& !GetWorld()->LineTraceTestByChannel(Eye, Aim, ECC_Visibility, Params);
	Seen = bSees ? Seen + DeltaTime : 0;
	if (bSees)
	{
		Brain->SetFocus(const_cast<AIrontideCharacter*>(Target));
	}
	else
	{
		Brain->ClearFocus(EAIFocusPriority::Gameplay);
	}
	GetCharacterMovement()->MaxWalkSpeed = bSees ? Stats.CombatSpeed : Stats.SprintSpeed;

	if ((DecideIn -= DeltaTime) <= 0)
	{
		DecideIn = FMath::FRandRange(0.5f, 1.2f);
		Decide(*Target, bSees);
	}
	ShotIn -= DeltaTime;
	AIrontideGameMode* Mode = GetWorld()->GetAuthGameMode<AIrontideGameMode>();
	if (!bSees && ShotsLeft > 0)
	{
		// Give the turn to shoot back, or this soldier would block the others.
		ShotsLeft = 0;
		Mode->StopShooting(*this);
	}
	if (Seen > Reaction && ShotIn <= 0)
	{
		if (ShotsLeft <= 0)
		{
			if (!Mode->MayShoot(*this, FVector::Dist(Eye, Aim)))
			{
				ShotIn = FMath::FRandRange(0.3f, 0.8f);
				return;
			}
			ShotsLeft = FMath::RandRange(Stats.Burst.X, Stats.Burst.Y);
		}
		Shoot(*Target);
		const bool bBurstEnds = --ShotsLeft <= 0;
		if (bBurstEnds)
		{
			Mode->StopShooting(*this);
		}
		ShotIn = bBurstEnds ? FMath::FRandRange(Stats.Pause.X, Stats.Pause.Y) : 60 / Stats.RoundsPerMinute;
	}
}

void ASoldier::Decide(const APawn& Target, bool bSees)
{
	AAIController* Brain = CastChecked<AAIController>(GetController());
	const FVector Here = GetActorLocation();
	const FVector There = Target.GetActorLocation();
	const float Distance = FVector::Dist2D(Here, There);
	if (!bSees || Distance > Stats.Range.Y)
	{
		Brain->MoveToLocation(There, Stats.Range.X * 0.5f);
		return;
	}
	// Move sideways, and away from a target that is too close, so that the soldier is harder to hit.
	const FVector Away = (Here - There).GetSafeNormal2D();
	const FVector Side = FVector(-Away.Y, Away.X, 0) * (FMath::RandBool() ? 1 : -1);
	const FVector Wanted = Here + Side * FMath::FRandRange(150.f, 450.f) + Away * (Distance < Stats.Range.X ? 400 : 0);
	FNavLocation Place;
	const UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	if (Navigation && Navigation->ProjectPointToNavigation(Wanted, Place, FVector(150, 150, 200)))
	{
		Brain->MoveToLocation(Place.Location);
	}
}

void ASoldier::Shoot(const APawn& Target)
{
	const FVector Muzzle = GetActorLocation() + FVector(0, 0, GunHeight) + GetActorForwardVector() * 45;
	const FVector Aim = Target.GetPawnViewLocation() - FVector(0, 0, 25);
	// The rules of the browser game: the aim steadies with time, and movement on either side spoils it.
	const float Distance = FMath::Max(200.f, static_cast<float>(FVector::Dist(Muzzle, Aim)));
	const float TargetSpeed = Target.GetVelocity().Size2D() / MetresToUnits;
	const float OwnSpeed = GetVelocity().Size2D() / MetresToUnits;
	float Error = FMath::Lerp(Stats.Spread.X, Stats.Spread.Y, FMath::SmoothStep(0.f, SteadyAfter, Seen));
	Error *= 1 + TargetSpeed * TargetSpeedError + OwnSpeed * OwnSpeedError;
	Error *= CastChecked<ACharacter>(&Target)->bIsCrouched ? CrouchError : 1;
	Error += AimWander / Distance;
	// Most bullets pass near the middle, and a few go wide.
	const float Radius = Error * 0.72f * FMath::Sqrt(-2 * FMath::Loge(1 - FMath::FRand() * 0.95f));
	const float Angle = FMath::FRand() * 2 * PI;
	const FRotationMatrix Axes((Aim - Muzzle).Rotation());
	const FVector Offset = Axes.GetUnitAxis(EAxis::Y) * FMath::Cos(Angle) + Axes.GetUnitAxis(EAxis::Z) * FMath::Sin(Angle);
	const FVector Direction = (Axes.GetUnitAxis(EAxis::X) + Offset * Radius).GetSafeNormal();
	const FVector End = Muzzle + Direction * SightRange;
	FHitResult Hit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(IrontideSoldierShot), true, this);
	// The capsule of a player does not block the visibility channel, so ask for pawns as well.
	FCollisionObjectQueryParams Objects;
	Objects.AddObjectTypesToQuery(ECC_WorldStatic);
	Objects.AddObjectTypesToQuery(ECC_WorldDynamic);
	Objects.AddObjectTypesToQuery(ECC_Pawn);
	const bool bHit = GetWorld()->LineTraceSingleByObjectType(Hit, Muzzle, End, Objects, Params);
	if (AIrontideCharacter* Player = Cast<AIrontideCharacter>(Hit.GetActor()))
	{
		const float Damage = Stats.Damage * FMath::Clamp(1.1f - Distance / (120 * MetresToUnits), 0.6f, 1.f);
		Player->TakeDamage(Damage, FPointDamageEvent(Damage, Hit, Direction, nullptr), GetController(), this);
	}
#if ENABLE_DRAW_DEBUG
	DrawDebugLine(GetWorld(), MuzzleAt(), bHit ? Hit.ImpactPoint : End, FColor(255, 150, 90), false, 0.05f, 0, 0.8f);
#endif
}

float ASoldier::TakeDamage(float Damage, const FDamageEvent& Event, AController* EventInstigator, AActor* DamageCauser)
{
	if (!IsAlive())
	{
		return 0;
	}
	Super::TakeDamage(Damage, Event, EventInstigator, DamageCauser);
	const float Taken = Damage * Stats.Armour;
	Health -= Taken;
	if (!IsAlive())
	{
		if (AIrontideGameMode* Mode = GetWorld()->GetAuthGameMode<AIrontideGameMode>())
		{
			Mode->StopShooting(*this);
			Mode->SoldierDied();
		}
		DetachFromControllerPendingDestroy();
		GetCharacterMovement()->DisableMovement();
		GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		FVector Push = FVector::ZeroVector;
		if (Event.IsOfType(FPointDamageEvent::ClassID))
		{
			Push = static_cast<const FPointDamageEvent&>(Event).ShotDirection * Damage * PushPerDamage;
		}
		SetLifeSpan(BodySeconds);
		Fall(Push);
	}
	return Taken;
}

void ASoldier::Fall(const FVector& Push)
{
	if (!GetMesh()->GetPhysicsAsset())
	{
		UE_LOG(LogIrontide, Warning, TEXT("The soldier has no physics asset, so the body cannot fall"));
		SetLifeSpan(0.1f);
		return;
	}
	const FVector Speed = GetVelocity();
	GetMesh()->SetCollisionProfileName(TEXT("Ragdoll"));
	GetMesh()->SetAllBodiesSimulatePhysics(true);
	GetMesh()->SetSimulatePhysics(true);
	GetMesh()->SetPhysicsLinearVelocity(Speed + Push);
	GetMesh()->AddImpulse(Push, PelvisBone, true);
}
