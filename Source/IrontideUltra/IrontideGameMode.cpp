#include "IrontideGameMode.h"

#include "Engine/GameInstance.h"
#include "Engine/TargetPoint.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "IrontideCharacter.h"
#include "IrontideData.h"
#include "IrontideHud.h"
#include "IrontideUltra.h"
#include "Kismet/GameplayStatics.h"
#include "NavigationSystem.h"
#include "Soldier.h"
#include "TimerManager.h"

namespace
{
	/** Soldiers alive at once. The browser game allows 6 at its medium setting. */
	constexpr int32 MaxAlive = 6;
	constexpr float SpawnEvery = 1.2f;
	constexpr float PauseBetweenWaves = 6;
	/** Closer arrivals feel unfair, even out of sight. */
	constexpr float MinSpawnDistance = 1600;
	constexpr float GoodSpawnDistance = 3200;
	constexpr float RespawnSeconds = 3;
	/** Soldiers that may shoot at once, and the distance in centimetres within which one more may. */
	constexpr int32 MaxShooters = 2;
	constexpr float CloseRange = 700;
}

AIrontideGameMode::AIrontideGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	DefaultPawnClass = AIrontideCharacter::StaticClass();
	HUDClass = AIrontideHud::StaticClass();
}

void AIrontideGameMode::BeginPlay()
{
	Super::BeginPlay();
	Waves = GetGameInstance()->GetSubsystem<UIrontideData>()->YardWaves;
	StartWave(0);
}

void AIrontideGameMode::StartWave(int32 Number)
{
	Wave = Number;
	Queued = Waves.IsValidIndex(Number) ? Waves[Number] : 0;
	SpawnIn = Number == 0 ? 3 : PauseBetweenWaves;
	UE_LOG(LogIrontide, Log, TEXT("Wave %d of %d with %d soldiers"), Number + 1, Waves.Num(), Queued);
}

void AIrontideGameMode::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	SpawnIn -= DeltaTime;
	if (!bWon && Queued > 0 && Alive < MaxAlive && SpawnIn <= 0)
	{
		SpawnIn = SpawnEvery;
		if (SpawnSoldier())
		{
			--Queued;
			++Alive;
		}
	}
}

bool AIrontideGameMode::SpawnSoldier()
{
	const APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0);
	if (!Player || !Player->GetPawn())
	{
		return false;
	}
	FVector Eye;
	FRotator View;
	Player->GetPlayerViewPoint(Eye, View);
	const FCollisionQueryParams Params(SCENE_QUERY_STAT(IrontideSpawn), true, Player->GetPawn());

	// The best place is hidden from the player and at a middle distance.
	const ATargetPoint* Best = nullptr;
	float BestScore = -MAX_flt;
	for (const ATargetPoint* Place : TActorRange<ATargetPoint>(GetWorld()))
	{
		const FVector HeadAt = Place->GetActorLocation() + FVector(0, 0, 160);
		const float Distance = FVector::Dist(Eye, HeadAt);
		if (Distance < MinSpawnDistance)
		{
			continue;
		}
		float Score = FMath::FRandRange(0.f, 1400.f) - FMath::Abs(Distance - GoodSpawnDistance) * 0.35f;
		if (!GetWorld()->LineTraceTestByChannel(Eye, HeadAt, ECC_Visibility, Params))
		{
			if (((HeadAt - Eye).GetSafeNormal() | View.Vector()) > 0.3f)
			{
				continue; // The player would see the soldier appear.
			}
			Score -= 3000;
		}
		if (Score > BestScore)
		{
			BestScore = Score;
			Best = Place;
		}
	}
	const UNavigationSystemV1* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(GetWorld());
	FNavLocation Ground;
	if (!Best || !Navigation || !Navigation->ProjectPointToNavigation(Best->GetActorLocation(), Ground, FVector(200, 200, 300)))
	{
		UE_LOG(LogIrontide, Verbose, TEXT("No free place for a soldier, trying again"));
		return false;
	}
	FActorSpawnParameters Options;
	Options.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
	return GetWorld()->SpawnActor<ASoldier>(Ground.Location + FVector(0, 0, 95), FRotator::ZeroRotator, Options) != nullptr;
}

bool AIrontideGameMode::MayShoot(const ASoldier& Soldier, float Distance)
{
	for (auto It = Shooters.CreateIterator(); It; ++It)
	{
		if (!It->IsValid())
		{
			It.RemoveCurrent();
		}
	}
	if (!Shooters.Contains(&Soldier) && Shooters.Num() >= MaxShooters + (Distance < CloseRange ? 1 : 0))
	{
		return false;
	}
	Shooters.Add(&Soldier);
	return true;
}

void AIrontideGameMode::StopShooting(const ASoldier& Soldier)
{
	Shooters.Remove(&Soldier);
}

void AIrontideGameMode::SoldierDied()
{
	--Alive;
	if (Alive > 0 || Queued > 0)
	{
		return;
	}
	if (Waves.IsValidIndex(Wave + 1))
	{
		StartWave(Wave + 1);
	}
	else
	{
		bWon = true;
		UE_LOG(LogIrontide, Log, TEXT("The yard is clear"));
	}
}

void AIrontideGameMode::PlayerDied(AController* Player)
{
	FTimerHandle Timer;
	GetWorldTimerManager().SetTimer(Timer, FTimerDelegate::CreateUObject(this, &AIrontideGameMode::Respawn, Player), RespawnSeconds, false);
}

void AIrontideGameMode::Respawn(AController* Player)
{
	if (!Player)
	{
		return;
	}
	for (ASoldier* Soldier : TActorRange<ASoldier>(GetWorld()))
	{
		Soldier->Destroy();
	}
	Alive = 0;
	Shooters.Reset();
	if (APawn* Old = Player->GetPawn())
	{
		Player->UnPossess();
		Old->Destroy();
	}
	RestartPlayer(Player);
	if (!bWon)
	{
		StartWave(Wave);
	}
}

FString AIrontideGameMode::Status() const
{
	if (bWon)
	{
		return TEXT("The yard is clear");
	}
	return FString::Printf(TEXT("Clear the container yard   Wave %d of %d   Hostiles %d"), Wave + 1, Waves.Num(), Alive + Queued);
}
