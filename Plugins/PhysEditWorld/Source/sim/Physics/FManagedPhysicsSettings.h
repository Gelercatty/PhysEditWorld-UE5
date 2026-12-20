#pragma once

#include "CoreMinimal.h"
#include "FManagedPhysicsSettings.generated.h"

USTRUCT(BlueprintType)
struct SIM_API FManagedPhysicsSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	float GravityMultiplier = 1.0f;
};
