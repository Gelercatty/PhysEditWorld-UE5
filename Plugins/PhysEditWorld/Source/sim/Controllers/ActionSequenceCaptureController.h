#pragma once

#include "CoreMinimal.h"
#include "Physics/FManagedPhysicsSettings.h"
#include "GameFramework/Actor.h"
#include "ActionSequenceCaptureController.generated.h"

class UInputRecorderComponent;
class APhysicsSettingsController;

UCLASS()
class SIM_API AActionSequenceCaptureController : public AActor
{
	GENERATED_BODY()

public:
	AActionSequenceCaptureController();

	UPROPERTY(VisibleAnywhere, Category="DataCapture")
	FString SceneID;

	UPROPERTY(EditAnywhere, Category="DataCapture|Physics")
	FManagedPhysicsSettings LowPhysicsSettings;

	UPROPERTY(EditAnywhere, Category="DataCapture|Physics")
	FManagedPhysicsSettings MediumPhysicsSettings;

	UPROPERTY(EditAnywhere, Category="DataCapture|Physics")
	FManagedPhysicsSettings HighPhysicsSettings;

	UPROPERTY(EditAnywhere, Category="DataCapture|Physics")
	FString CurrentPhysicalConfigJsonPath;

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

private:
	void OnStartRecording();
	void OnStopAndSave();
	void OnApplyLowPhysicsPreset();
	void OnApplyMediumPhysicsPreset();
	void OnApplyHighPhysicsPreset();

	void ApplyPhysicsSettings(const FManagedPhysicsSettings& InSettings);
	void ApplyRuntimeAnimTuning(bool bVerboseLog);
	FString ResolveSceneID() const;

	FManagedPhysicsSettings CurrentPhysicsSettings;

	UPROPERTY()
	UInputRecorderComponent* RecorderComp = nullptr;

	UPROPERTY()
	APhysicsSettingsController* PhysicsSettingsController = nullptr;

	/** Hard runtime fallback: force mesh playback speed by current gravity preset. */
	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	bool bForceGlobalAnimRateFromPhysicsPreset = true;

	/** If true, only force rate while character movement reports falling. */
	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	bool bAffectOnlyWhenFalling = false;

	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	float LowGravityGlobalAnimRateScale = 0.18f;

	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	float NormalGravityGlobalAnimRateScale = 1.0f;

	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	float HighGravityGlobalAnimRateScale = 1.0f;

	/** Nuclear option for verification: force world time dilation by gravity preset. */
	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	bool bForceGlobalTimeDilationFromPhysicsPreset = true;

	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	float LowGravityTimeDilation = 0.25f;

	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	float NormalGravityTimeDilation = 1.0f;

	UPROPERTY(EditAnywhere, Category="DataCapture|AnimationFallback")
	float HighGravityTimeDilation = 1.0f;
};
