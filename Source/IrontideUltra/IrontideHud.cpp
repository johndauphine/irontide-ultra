#include "IrontideHud.h"

#include "Camera/PlayerCameraManager.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "IrontideCharacter.h"
#include "IrontideGameMode.h"
#include "RifleComponent.h"

void AIrontideHud::DrawHUD()
{
	Super::DrawHUD();
	const AIrontideCharacter* Player = Cast<AIrontideCharacter>(GetOwningPawn());
	const AIrontideGameMode* Mode = GetWorld()->GetAuthGameMode<AIrontideGameMode>();
	if (!Canvas || !Player || !Mode)
	{
		return;
	}
	const float Scale = Canvas->ClipY / 1080;
	const float Margin = 48 * Scale;
	const FVector2D Middle(Canvas->ClipX / 2, Canvas->ClipY / 2);
	const FLinearColor White(1, 1, 1, 0.9f);
	const FLinearColor Red(1, 0.15f, 0.1f, 0.95f);
	UFont* Font = GEngine->GetMediumFont();

	DrawText(Mode->Status(), White, Margin, Margin, Font, 1.4f * Scale);
	if (!Player->IsAlive())
	{
		DrawText(TEXT("You were hit. Back in a moment."), Red, Middle.X - 180 * Scale, Middle.Y, Font, 2 * Scale);
		return;
	}

	const URifleComponent& Rifle = Player->GetRifle();
	if (Rifle.Aim() < 0.6f && !Player->IsSprinting())
	{
		// The gap shows the real spread: its angle, projected onto the screen.
		const float HalfView = FMath::DegreesToRadians(GetOwningPlayerController()->PlayerCameraManager->GetFOVAngle() / 2);
		const float Gap = FMath::Tan(Rifle.Spread()) / FMath::Tan(HalfView) * Canvas->ClipX / 2;
		const float Length = 10 * Scale;
		for (const FVector2D& Way : {FVector2D(1, 0), FVector2D(-1, 0), FVector2D(0, 1), FVector2D(0, -1)})
		{
			const FVector2D From = Middle + Way * Gap;
			const FVector2D To = From + Way * Length;
			DrawLine(From.X, From.Y, To.X, To.Y, White, 2 * Scale);
		}
	}
	else if (Rifle.Aim() >= 0.6f)
	{
		DrawRect(Red, Middle.X - 1.5f * Scale, Middle.Y - 1.5f * Scale, 3 * Scale, 3 * Scale);
	}
	if (GetWorld()->GetTimeSeconds() - Rifle.LastHitTime < 0.15)
	{
		for (const FVector2D& Way : {FVector2D(1, 1), FVector2D(-1, 1), FVector2D(1, -1), FVector2D(-1, -1)})
		{
			const FVector2D From = Middle + Way * 7 * Scale;
			const FVector2D To = Middle + Way * 14 * Scale;
			DrawLine(From.X, From.Y, To.X, To.Y, White, 2 * Scale);
		}
	}

	const float Bottom = Canvas->ClipY - Margin;
	const FString Ammo = Rifle.IsReloading() ? FString(TEXT("Reloading")) : FString::Printf(TEXT("%d / %d"), Rifle.Ammo(), Rifle.Spare());
	DrawText(Rifle.Stats().Name, White, Canvas->ClipX - Margin - 220 * Scale, Bottom - 64 * Scale, Font, 1.2f * Scale);
	DrawText(Ammo, White, Canvas->ClipX - Margin - 220 * Scale, Bottom - 34 * Scale, Font, 2 * Scale);
	DrawRect(FLinearColor(0, 0, 0, 0.45f), Margin, Bottom - 10 * Scale, 260 * Scale, 10 * Scale);
	DrawRect(Player->HealthShare() > 0.35f ? White : Red, Margin, Bottom - 10 * Scale, 260 * Scale * Player->HealthShare(), 10 * Scale);
}
