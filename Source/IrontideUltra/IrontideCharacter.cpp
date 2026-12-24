#include "IrontideCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "InputModifiers.h"
#include "IrontideGameMode.h"
#include "IrontideUltra.h"
#include "RifleComponent.h"
#include "RifleView.h"

namespace
{
	constexpr float FieldOfView = 90;
	/** Degrees of turn for one step of the mouse at sensitivity 1, as in the browser game (0.0022 radians). */
	constexpr float MouseDegrees = 0.126f;
	/** Degrees per second with the stick pushed all the way, sideways and up. */
	const FVector2D StickDegrees(206, 137);
	/** Turn rate while aiming, before the zoom slows it further. */
	constexpr float AimSensitivity = 0.75f;
	constexpr float StickDeadZone = 0.12f;
	/** Speed at which the eye follows a change between standing and crouching. */
	constexpr float EyeSpeed = 12;
}

AIrontideCharacter::AIrontideCharacter()
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = true;
	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(GetCapsuleComponent());
	Camera->bUsePawnControlRotation = true;
	Camera->SetFieldOfView(FieldOfView);
	Rifle = CreateDefaultSubobject<URifleComponent>(TEXT("Rifle"));
	RifleView = CreateDefaultSubobject<URifleView>(TEXT("RifleView"));
	RifleView->SetupAttachment(Camera);
	GetCharacterMovement()->NavAgentProps.bCanCrouch = true;
}

void AIrontideCharacter::BeginPlay()
{
	Stats = GetGameInstance()->GetSubsystem<UIrontideData>()->Player;
	Health = Stats.Health;
	GetCapsuleComponent()->SetCapsuleSize(Stats.Radius, Stats.Height / 2);
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	Movement->SetCrouchedHalfHeight(Stats.CrouchHeight / 2);
	Movement->MaxAcceleration = Stats.Accelerate;
	Movement->BrakingDecelerationWalking = Stats.Brake;
	Movement->GroundFriction = 8;
	Movement->bUseSeparateBrakingFriction = true;
	Movement->BrakingFriction = 0;
	Movement->AirControl = 0.35f;
	// Take-off speed for the wanted height: v = sqrt(2 g h).
	Movement->JumpZVelocity = FMath::Sqrt(2 * FMath::Abs(Movement->GetGravityZ()) * Stats.JumpHeight);
	Camera->SetRelativeLocation(FVector(0, 0, Stats.Eye - Stats.Height / 2));
	Super::BeginPlay();
}

bool AIrontideCharacter::IsSprinting() const
{
	const FVector Velocity = GetVelocity();
	const bool bForward = (Velocity.GetSafeNormal2D() | GetActorForwardVector()) > 0.7f;
	return bSprintHeld && !bIsCrouched && !Rifle->bWantsAim && !Rifle->bTrigger && bForward && Velocity.SizeSquared2D() > FMath::Square(100.f);
}

void AIrontideCharacter::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	if (!IsAlive())
	{
		return;
	}
	const FGunStats& Gun = Rifle->Stats();
	UCharacterMovementComponent* Movement = GetCharacterMovement();
	const float Slow = FMath::Lerp(1.f, Stats.AdsFactor, Rifle->Aim()) * Gun.Mobility;
	Movement->MaxWalkSpeed = (IsSprinting() ? Stats.Sprint : Stats.Walk) * Slow;
	Movement->MaxWalkSpeedCrouched = Stats.Crouch * Slow;

	// The capsule changes its size at once, but the eye moves smoothly. Work in heights above the feet.
	const float HalfHeight = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const float Eye = (bIsCrouched ? Stats.CrouchEye : Stats.Eye) - HalfHeight;
	FVector At = Camera->GetRelativeLocation();
	At.Z = FMath::FInterpTo(At.Z, Eye, DeltaTime, EyeSpeed);
	Camera->SetRelativeLocation(At);

	// A zoom of 1.3 makes things 1.3 times as large on screen.
	const float Zoom = FMath::Lerp(1.f, Gun.Zoom, Rifle->Aim());
	Camera->SetFieldOfView(FMath::RadiansToDegrees(2 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(FieldOfView / 2)) / Zoom)));

	SinceDamage += DeltaTime;
	if (SinceDamage > Stats.RegenDelay)
	{
		Health = FMath::Min(Stats.Health, Health + Stats.RegenRate * DeltaTime);
	}
}

FVector AIrontideCharacter::GetPawnViewLocation() const
{
	return Camera->GetComponentLocation();
}

float AIrontideCharacter::TakeDamage(float Damage, const FDamageEvent& Event, AController* EventInstigator, AActor* DamageCauser)
{
	if (!IsAlive())
	{
		return 0;
	}
	Super::TakeDamage(Damage, Event, EventInstigator, DamageCauser);
	SinceDamage = 0;
	Health = FMath::Max(0.f, Health - Damage);
	if (!IsAlive())
	{
		UE_LOG(LogIrontide, Log, TEXT("The player died"));
		GetCharacterMovement()->DisableMovement();
		if (AIrontideGameMode* Mode = GetWorld()->GetAuthGameMode<AIrontideGameMode>())
		{
			Mode->PlayerDied(GetController());
		}
	}
	return Damage;
}

void AIrontideCharacter::CreateInput()
{
	const auto Action = [this](const TCHAR* Name, EInputActionValueType Type)
	{
		UInputAction* Result = NewObject<UInputAction>(this, Name);
		Result->ValueType = Type;
		return Result;
	};
	MoveAction = Action(TEXT("Move"), EInputActionValueType::Axis2D);
	LookAction = Action(TEXT("Look"), EInputActionValueType::Axis2D);
	LookStickAction = Action(TEXT("LookStick"), EInputActionValueType::Axis2D);
	JumpAction = Action(TEXT("Jump"), EInputActionValueType::Boolean);
	SprintAction = Action(TEXT("Sprint"), EInputActionValueType::Boolean);
	CrouchAction = Action(TEXT("Crouch"), EInputActionValueType::Boolean);
	FireAction = Action(TEXT("Fire"), EInputActionValueType::Boolean);
	AimAction = Action(TEXT("Aim"), EInputActionValueType::Boolean);
	ReloadAction = Action(TEXT("Reload"), EInputActionValueType::Boolean);

	Mapping = NewObject<UInputMappingContext>(this, TEXT("Mapping"));
	// A key gives its value on the X axis. Swizzle moves it to Y, and Negate turns it around.
	const auto MapMove = [this](FKey Key, bool bForwardAxis, bool bNegative)
	{
		FEnhancedActionKeyMapping& Entry = Mapping->MapKey(MoveAction, Key);
		if (bForwardAxis)
		{
			Entry.Modifiers.Add(NewObject<UInputModifierSwizzleAxis>(Mapping));
		}
		if (bNegative)
		{
			Entry.Modifiers.Add(NewObject<UInputModifierNegate>(Mapping));
		}
	};
	MapMove(EKeys::W, true, false);
	MapMove(EKeys::S, true, true);
	MapMove(EKeys::D, false, false);
	MapMove(EKeys::A, false, true);
	const auto MapStick = [this](UInputAction* Target, FKey Key)
	{
		UInputModifierDeadZone* DeadZone = NewObject<UInputModifierDeadZone>(Mapping);
		DeadZone->LowerThreshold = StickDeadZone;
		Mapping->MapKey(Target, Key).Modifiers.Add(DeadZone);
	};
	MapStick(MoveAction, EKeys::Gamepad_Left2D);
	MapStick(LookStickAction, EKeys::Gamepad_Right2D);
	Mapping->MapKey(LookAction, EKeys::Mouse2D);

	// Keyboard as in the browser game, controller as in its default layout.
	Mapping->MapKey(JumpAction, EKeys::SpaceBar);
	Mapping->MapKey(JumpAction, EKeys::Gamepad_FaceButton_Bottom);
	Mapping->MapKey(SprintAction, EKeys::LeftShift);
	Mapping->MapKey(SprintAction, EKeys::Gamepad_LeftThumbstick);
	Mapping->MapKey(CrouchAction, EKeys::C);
	Mapping->MapKey(CrouchAction, EKeys::Gamepad_FaceButton_Right);
	Mapping->MapKey(FireAction, EKeys::LeftMouseButton);
	Mapping->MapKey(FireAction, EKeys::Gamepad_RightTrigger);
	Mapping->MapKey(AimAction, EKeys::RightMouseButton);
	Mapping->MapKey(AimAction, EKeys::Gamepad_LeftTrigger);
	Mapping->MapKey(ReloadAction, EKeys::R);
	Mapping->MapKey(ReloadAction, EKeys::Gamepad_FaceButton_Left);
}

void AIrontideCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);
	CreateInput();
	UEnhancedInputComponent* Input = CastChecked<UEnhancedInputComponent>(PlayerInputComponent);
	Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AIrontideCharacter::Move);
	Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &AIrontideCharacter::Look);
	Input->BindAction(LookStickAction, ETriggerEvent::Triggered, this, &AIrontideCharacter::LookStick);
	Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ACharacter::Jump);
	Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ACharacter::StopJumping);
	Input->BindActionValueLambda(SprintAction, ETriggerEvent::Started, [this](const FInputActionValue&)
	{
		bSprintHeld = true;
		UnCrouch();
	});
	Input->BindActionValueLambda(SprintAction, ETriggerEvent::Completed, [this](const FInputActionValue&) { bSprintHeld = false; });
	Input->BindActionValueLambda(CrouchAction, ETriggerEvent::Started, [this](const FInputActionValue&) { bIsCrouched ? UnCrouch() : Crouch(); });
	Input->BindActionValueLambda(FireAction, ETriggerEvent::Started, [this](const FInputActionValue&) { Rifle->bTrigger = true; });
	Input->BindActionValueLambda(FireAction, ETriggerEvent::Completed, [this](const FInputActionValue&) { Rifle->bTrigger = false; });
	Input->BindActionValueLambda(AimAction, ETriggerEvent::Started, [this](const FInputActionValue&) { Rifle->bWantsAim = true; });
	Input->BindActionValueLambda(AimAction, ETriggerEvent::Completed, [this](const FInputActionValue&) { Rifle->bWantsAim = false; });
	Input->BindActionValueLambda(ReloadAction, ETriggerEvent::Started, [this](const FInputActionValue&) { Rifle->Reload(); });
}

void AIrontideCharacter::PawnClientRestart()
{
	Super::PawnClientRestart();
	const APlayerController* Player = Cast<APlayerController>(GetController());
	if (!Player || !Mapping)
	{
		return;
	}
	if (UEnhancedInputLocalPlayerSubsystem* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(Player->GetLocalPlayer()))
	{
		Input->ClearAllMappings();
		Input->AddMappingContext(Mapping, 0);
	}
}

void AIrontideCharacter::Move(const FInputActionValue& Value)
{
	const FVector2D Stick = Value.Get<FVector2D>();
	const FRotator Yaw(0, GetControlRotation().Yaw, 0);
	AddMovementInput(Yaw.RotateVector(FVector(Stick.Y, Stick.X, 0)));
}

float AIrontideCharacter::AimSlowdown() const
{
	// Aiming magnifies the view, so the same hand movement must turn it less.
	return FMath::Lerp(1.f, AimSensitivity / FMath::Sqrt(Rifle->Stats().Zoom), Rifle->Aim());
}

void AIrontideCharacter::Look(const FInputActionValue& Value)
{
	const FVector2D Turn = Value.Get<FVector2D>() * MouseDegrees * MouseSensitivity * AimSlowdown();
	if (IsAlive() && Controller)
	{
		Controller->SetControlRotation(Controller->GetControlRotation() + FRotator(Turn.Y, Turn.X, 0));
	}
}

void AIrontideCharacter::LookStick(const FInputActionValue& Value)
{
	const FVector2D Turn = Value.Get<FVector2D>() * StickDegrees * GetWorld()->GetDeltaSeconds() * AimSlowdown();
	if (IsAlive() && Controller)
	{
		Controller->SetControlRotation(Controller->GetControlRotation() + FRotator(Turn.Y, Turn.X, 0));
	}
}
