#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "IrontideGameMode.generated.h"

class ASoldier;

/** Runs the first phase of the mission: defeat the waves in the container yard. */
UCLASS()
class AIrontideGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AIrontideGameMode();

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;

	/** Called by a soldier when it dies. */
	void SoldierDied();
	/** Called by the player's pawn when it dies. Starts the wave again after a moment. */
	void PlayerDied(AController* Player);

	/**
	 * Ask to fire a burst. Only a few soldiers shoot at the same time, and one more may when it is close, as in the
	 * browser game. Without this limit the player has no chance in the open.
	 */
	bool MayShoot(const ASoldier& Soldier, float Distance);
	/** Let another soldier shoot. */
	void StopShooting(const ASoldier& Soldier);

	/** Text for the top of the screen. */
	FString Status() const;

private:
	void StartWave(int32 Number);
	bool SpawnSoldier();
	void Respawn(AController* Player);

	TArray<int32> Waves;
	int32 Wave = 0;
	/** Soldiers of this wave that are still to come. */
	int32 Queued = 0;
	int32 Alive = 0;
	/** The soldiers that are firing a burst. */
	TSet<TWeakObjectPtr<const ASoldier>> Shooters;
	float SpawnIn = 3;
	bool bWon = false;
};
