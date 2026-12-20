#pragma once

#include "CoreMinimal.h"
#include "Physics/FManagedPhysicsSettings.h"
#include "ReplayEntry.generated.h"

USTRUCT(BlueprintType)
struct SIM_API FReplayEntry
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Replay")
	FString CSVPath;

	UPROPERTY(EditAnywhere, Category="Replay")
	FManagedPhysicsSettings PhysicsSettings;
};
