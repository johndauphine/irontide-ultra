#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "IrontideHud.generated.h"

/** A plain first version of the HUD: crosshair, hit marker, ammunition, health and the objective. */
UCLASS()
class AIrontideHud : public AHUD
{
	GENERATED_BODY()

public:
	virtual void DrawHUD() override;
};
