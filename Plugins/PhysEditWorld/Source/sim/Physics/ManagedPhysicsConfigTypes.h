#pragma once

#include "CoreMinimal.h"
#include "Physics/FManagedPhysicsSettings.h"
#include "ManagedPhysicsConfigTypes.generated.h"

USTRUCT(BlueprintType)
struct SIM_API FManagedPhysicsFrameConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	int32 Frame = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	FManagedPhysicsSettings PhysicalConfig;
};

USTRUCT(BlueprintType)
struct SIM_API FManagedPhysicsSequenceConfig
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	FString Names;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	FManagedPhysicsSettings InitConfig;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	TArray<FManagedPhysicsFrameConfig> ConfigOnFrame;
};
