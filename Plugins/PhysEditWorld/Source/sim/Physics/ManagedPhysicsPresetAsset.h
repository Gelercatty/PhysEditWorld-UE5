#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Physics/FManagedPhysicsSettings.h"
#include "ManagedPhysicsPresetAsset.generated.h"

UCLASS(BlueprintType)
class SIM_API UManagedPhysicsPresetAsset : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	FManagedPhysicsSettings Settings;
};
