#include "RifleView.h"

#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "IrontideCharacter.h"
#include "IrontideUltra.h"
#include "RifleComponent.h"

namespace
{
	/** Assets that Content/Python/build_weapons.py makes. The bolt must stay at index BoltPart. */
	const TCHAR* const PartNames[] = {
		TEXT("SM_carbine"), TEXT("SM_carbine_bolt"), TEXT("SM_carbine_magazine"), TEXT("SM_carbine_arm_right"), TEXT("SM_carbine_arm_left"),
	};
	constexpr int32 BoltPart = 1;

	/** Change of the hip pose while sprinting: the rifle points across the body. */
	const FVector SprintOffset(-1, -4.5, 2.2);
	const FRotator SprintTurn(-7, -36, -16);
	/** How far a reload lowers the rifle, and how it tilts. */
	const FVector ReloadOffset(-4, 0, -26);
	const FRotator ReloadTurn(-28, 0, 14);
	/** Part of the reload that goes into lowering, and again into raising. */
	constexpr float ReloadMove = 0.25f;

	constexpr float FlashSeconds = 0.035f;
	constexpr float FlashIntensity = 9000;
	/** Metres walked per radian of the step phase, from the browser game. */
	constexpr float StepLength = 1.55f / PI;
}

URifleView::URifleView()
{
	PrimaryComponentTick.bCanEverTick = true;
}

void URifleView::BeginPlay()
{
	Super::BeginPlay();
	Stats = GetWorld()->GetGameInstance()->GetSubsystem<UIrontideData>()->Carbine;
	Camera = Cast<UCameraComponent>(GetAttachParent());
	if (Camera)
	{
		Camera->SetEnableFirstPersonFieldOfView(true);
	}
	LastView = GetComponentRotation();
	Build();
}

void URifleView::Build()
{
	Gun = NewObject<USceneComponent>(GetOwner(), TEXT("ViewGun"));
	Gun->SetupAttachment(this);
	Gun->RegisterComponent();
	Model = NewObject<USceneComponent>(GetOwner(), TEXT("ViewModel"));
	Model->SetupAttachment(Gun);
	Model->SetRelativeRotation(FRotator(0, 90, 0));
	Model->RegisterComponent();
	for (const TCHAR* Name : PartNames)
	{
		const FString Path = FString::Printf(TEXT("/Game/IrontideWeapons/Meshes/%s.%s"), Name, Name);
		UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path);
		if (!Mesh)
		{
			UE_LOG(LogIrontide, Warning, TEXT("%s is missing. Run Content/Python/build_weapons.py"), *Path);
		}
		UStaticMeshComponent* Part = NewObject<UStaticMeshComponent>(GetOwner(), Name);
		Part->SetupAttachment(Model);
		Part->SetStaticMesh(Mesh);
		Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Part->SetCanEverAffectNavigation(false);
		Part->SetOnlyOwnerSee(true);
		Part->SetCastShadow(false);
		// Drawn with the field of view that Tick sets on the camera.
		Part->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
		Part->RegisterComponent();
		Parts.Add(Part);
	}
	Flash = NewObject<UPointLightComponent>(GetOwner(), TEXT("MuzzleFlash"));
	Flash->SetupAttachment(Gun);
	Flash->SetRelativeLocation(Stats.Muzzle);
	Flash->SetIntensity(0);
	Flash->SetAttenuationRadius(900);
	Flash->SetLightColor(FLinearColor(1, 0.72f, 0.4f));
	Flash->SetCastShadows(false);
	Flash->RegisterComponent();
}

void URifleView::Kick()
{
	// Shots in quick succession add up, but not without limit.
	Jolt.X = FMath::Min(Jolt.X + 1, 1.6f);
	Jolt.Y = FMath::Min(Jolt.Y + 1, 1.8f);
	JoltSide = FMath::RandBool() ? 1 : -1;
	BoltOpen = 1;
	FlashLeft = FlashSeconds;
}

FVector URifleView::Muzzle() const
{
	return Gun->GetComponentTransform().TransformPosition(Stats.Muzzle);
}

void URifleView::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	const AIrontideCharacter* Owner = Cast<AIrontideCharacter>(GetOwner());
	if (!Owner || !Gun)
	{
		return;
	}
	const URifleComponent& Rifle = Owner->GetRifle();
	SetVisibility(Owner->IsAlive(), true);

	const float Aim = FMath::SmoothStep(0.f, 1.f, Rifle.Aim());
	SprintShare = FMath::FInterpTo(SprintShare, Owner->IsSprinting() ? 1.f : 0.f, DeltaTime, Owner->IsSprinting() ? 9 : 14);
	const float Sprint = FMath::SmoothStep(0.f, 1.f, SprintShare) * (1 - Aim);
	const float Reload = Rifle.ReloadShare();
	const float Lowered = FMath::SmoothStep(0.f, ReloadMove, Reload) * (1 - FMath::SmoothStep(1 - ReloadMove, 1.f, Reload));

	// Steps swing the gun. Aiming takes most of that away.
	const float Speed = Owner->GetVelocity().Size2D() / MetresToUnits;
	const bool bWalking = Owner->GetCharacterMovement()->IsMovingOnGround();
	WalkShare = FMath::FInterpTo(WalkShare, bWalking ? FMath::Min(1.f, Speed / 4.2f) : 0.f, DeltaTime, 8);
	Steps = FMath::Fmod(Steps + Speed * DeltaTime / StepLength, 2 * PI);
	const float Bob = WalkShare * FMath::Lerp(1.f, 0.1f, Aim);
	const float Time = GetWorld()->GetTimeSeconds();
	const float Breath = FMath::Lerp(1.f, 0.16f, Aim);
	const FVector Sway(
		0,
		FMath::Sin(Steps) * FMath::Lerp(0.62f, 2.1f, Sprint) * Bob,
		-FMath::Abs(FMath::Cos(Steps)) * FMath::Lerp(0.62f, 1.5f, Sprint) * Bob + FMath::Sin(Time * 1.55f) * 0.16f * Breath);

	// Turning the view drags the gun behind it.
	const FRotator View = GetComponentRotation();
	const FRotator Turned = (View - LastView).GetNormalized();
	LastView = View;
	const float Rate = DeltaTime > 0 ? 1 / DeltaTime : 0;
	const float DragYaw = FMath::Clamp(-static_cast<float>(Turned.Yaw) * Rate * 0.016f, -5.f, 5.f);
	const float DragPitch = FMath::Clamp(-static_cast<float>(Turned.Pitch) * Rate * 0.016f, -4.f, 4.f);
	Lag += (FVector2f(DragYaw, DragPitch) * (1 - Aim * 0.93f) - Lag) * (1 - FMath::Exp(-12 * DeltaTime));

	Jolt.X *= FMath::Exp(-16 * DeltaTime);
	Jolt.Y *= FMath::Exp(-13 * DeltaTime);
	const float JoltScale = FMath::Lerp(1.f, Stats.KickAds, Aim);
	const FVector JoltOffset(-Stats.KickBack * Jolt.X * JoltScale, 0, 0);
	// While aiming, the sight must stay on the target, so little of the turn is left.
	const FRotator JoltTurn(Stats.KickPitch * Jolt.Y * JoltScale * FMath::Lerp(1.f, 0.3f, Aim), 0, Stats.KickRoll * Jolt.Y * JoltScale * JoltSide);

	const FVector Offset = FMath::Lerp(Stats.HipOffset, Stats.AimOffset, Aim) + SprintOffset * Sprint + ReloadOffset * Lowered + Sway + JoltOffset;
	const FRotator Turn = Stats.HipTurn * (1 - Aim) + SprintTurn * Sprint + ReloadTurn * Lowered + JoltTurn + FRotator(Lag.Y, Lag.X, 0);
	Gun->SetRelativeLocationAndRotation(Offset, Turn);

	if (Camera)
	{
		// The browser game gives the vertical angle. Unreal wants the horizontal one, here for a 16:9 screen.
		const float Vertical = FMath::DegreesToRadians(Stats.ViewFieldOfView * FMath::Lerp(1.f, Stats.ViewZoom, Aim));
		Camera->SetFirstPersonFieldOfView(FMath::RadiansToDegrees(2 * FMath::Atan(FMath::Tan(Vertical / 2) * 16 / 9)));
	}

	BoltOpen = FMath::Max(0.f, BoltOpen - DeltaTime * 14);
	// The bolt moves back, which is +Y in the imported meshes.
	Parts[BoltPart]->SetRelativeLocation(FVector(0, BoltOpen * Stats.BoltTravel, 0));
	FlashLeft -= DeltaTime;
	Flash->SetIntensity(FlashLeft > 0 ? FlashIntensity : 0);
}
