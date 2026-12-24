#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "PropField.generated.h"

class UStaticMesh;

/** Holds all props of the map. Props of one kind are drawn together, which is much cheaper than one actor for each. */
UCLASS()
class APropField : public AActor
{
	GENERATED_BODY()

public:
	APropField();

	/**
	 * Add all copies of one mesh. The map import script calls this.
	 * @param Tints colour factor of each copy, which the material reads as per-instance data 0 to 2.
	 */
	UFUNCTION(BlueprintCallable, Category = "Irontide")
	void AddProps(UStaticMesh* Mesh, const TArray<FTransform>& Places, const TArray<FLinearColor>& Tints);
};
