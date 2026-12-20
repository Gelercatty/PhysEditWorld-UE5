#pragma once

#include "CoreMinimal.h"
#include "Camera/CameraActor.h"
#include "FactoryRenderCamera.generated.h"

/** Persistent semantic identity, copied by Sequencer spawnables. */
UCLASS(BlueprintType)
class SIM_API AFactoryRenderCamera : public ACameraActor
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Factory")
    FName LogicalCameraName;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Factory")
    TArray<FName> ExpectedLogicalCameraNames;

    UFUNCTION(BlueprintCallable, Category="Factory")
    void InitializeIdentity(FName Name);
};
