#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Physics/FManagedPhysicsSettings.h"
#include "PhysicsSettingsController.generated.h"

class UManagedPhysicsPresetAsset;

UCLASS()
class SIM_API APhysicsSettingsController : public AActor
{
	GENERATED_BODY()

public:
	APhysicsSettingsController();

	UFUNCTION(BlueprintCallable, Category="Physics")
	void ApplyPhysicsSettings(const FManagedPhysicsSettings& InSettings);

	UFUNCTION(BlueprintCallable, Category="Physics")
	void ApplyPhysicsPreset(const UManagedPhysicsPresetAsset* PresetAsset);

	UFUNCTION(BlueprintCallable, Category="Physics")
	void SetGraphics(const FManagedPhysicsSettings& InSettings);

	UFUNCTION(BlueprintCallable, Category="Physics")
	void SetGraphicsFromPreset(const UManagedPhysicsPresetAsset* PresetAsset);

	UPROPERTY(BlueprintReadOnly, Category="Physics")
	FManagedPhysicsSettings CurrentSettings;
};
