#include "PropField.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "IrontideUltra.h"

APropField::APropField()
{
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent->SetMobility(EComponentMobility::Static);
}

void APropField::AddProps(UStaticMesh* Mesh, const TArray<FTransform>& Places, const TArray<FLinearColor>& Tints)
{
	if (!Mesh || Places.Num() != Tints.Num())
	{
		UE_LOG(LogIrontide, Error, TEXT("AddProps needs a mesh and one tint for each place"));
		return;
	}
	Modify();
	const FName Name = MakeUniqueObjectName(this, UInstancedStaticMeshComponent::StaticClass(), Mesh->GetFName());
	UInstancedStaticMeshComponent* Copies = NewObject<UInstancedStaticMeshComponent>(this, Name, RF_Transactional);
	Copies->SetMobility(EComponentMobility::Static);
	Copies->SetStaticMesh(Mesh);
	Copies->SetNumCustomDataFloats(3);
	Copies->SetupAttachment(RootComponent);
	// Instance components are saved with the map. Others would be lost.
	AddInstanceComponent(Copies);
	Copies->RegisterComponent();
	Copies->AddInstances(Places, false);
	for (int32 Index = 0; Index < Tints.Num(); ++Index)
	{
		const FLinearColor& Tint = Tints[Index];
		Copies->SetCustomData(Index, {Tint.R, Tint.G, Tint.B});
	}
	Copies->MarkRenderStateDirty();
}
