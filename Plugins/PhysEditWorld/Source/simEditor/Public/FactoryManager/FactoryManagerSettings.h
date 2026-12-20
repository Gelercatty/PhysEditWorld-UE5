#pragma once

#include "CoreMinimal.h"
#include "Input/InputRecorderComponent.h"
#include "Physics/ManagedPhysicsConfigTypes.h"
#include "Replay/ReplayEntry.h"
#include "UObject/Object.h"
#include "FactoryManagerSettings.generated.h"

class ACharacter;
class ACineCameraActor;
class AActionSequenceCaptureController;
class APostProcessVolume;
class APhysicsSettingsController;
class AReplayBatchController;
class UManagedPhysicsPresetAsset;
class UMaterialInterface;
class UMoviePipelinePrimaryConfig;

UENUM()
enum class EFactoryRenderOutputMode : uint8
{
	RGB,
	Depth
};

USTRUCT()
struct FFactoryLevelRecordingProgress
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, Category="Progress")
	FString LevelName;

	UPROPERTY(VisibleAnywhere, Category="Progress")
	double RecordedSeconds = 0.0;

	UPROPERTY(VisibleAnywhere, Category="Progress")
	FString RecordedDurationText;
};

UCLASS()
class SIMEDITOR_API UFactoryManagerSettings : public UObject
{
	GENERATED_BODY()

public:
	UFactoryManagerSettings();

	UPROPERTY(VisibleAnywhere, Category="Workflow")
	FString SceneID;

	UPROPERTY(VisibleAnywhere, Category="Progress")
	FString CurrentLevelRecordedDurationText;

	UPROPERTY(VisibleAnywhere, Category="Progress")
	double CurrentLevelRecordedSeconds = 0.0;

	UPROPERTY(VisibleAnywhere, Category="Progress")
	TArray<FFactoryLevelRecordingProgress> RecordingProgressByLevel;

	UPROPERTY(EditAnywhere, Category="Physics")
	TSoftObjectPtr<UManagedPhysicsPresetAsset> LowPhysicsPreset;

	UPROPERTY(EditAnywhere, Category="Physics")
	TSoftObjectPtr<UManagedPhysicsPresetAsset> MediumPhysicsPreset;

	UPROPERTY(EditAnywhere, Category="Physics")
	TSoftObjectPtr<UManagedPhysicsPresetAsset> HighPhysicsPreset;

	UPROPERTY(EditAnywhere, Category="Physics")
	TSoftObjectPtr<UManagedPhysicsPresetAsset> InitialPhysicsPreset;

	UPROPERTY(EditAnywhere, Category="Render")
	EFactoryRenderOutputMode RenderOutputMode = EFactoryRenderOutputMode::RGB;

	UPROPERTY(EditAnywhere, Category="Replay")
	bool bAutoAdvanceReplay = true;

	UPROPERTY(EditAnywhere, Category="Replay")
	bool bRecordRawSequenceData = false;

	UPROPERTY(EditAnywhere, Category="Replay")
	TArray<FReplayEntry> ReplayQueue;

	UPROPERTY(EditAnywhere, Category="Input Recording")
	TArray<FInputRecordingContextRegistration> RecordedInputContexts;

	UPROPERTY(EditAnywhere, Category="Character")
	TSoftObjectPtr<ACharacter> TargetCharacter;

	UPROPERTY(EditAnywhere, Category="Character")
	TSoftClassPtr<ACharacter> CharacterClassToSpawn;

	UPROPERTY(EditAnywhere, Category="Scene Bindings")
	TSoftObjectPtr<AActionSequenceCaptureController> ActionSequenceCaptureControllerActor;

	UPROPERTY(EditAnywhere, Category="Scene Bindings")
	TSoftObjectPtr<APhysicsSettingsController> PhysicsSettingsControllerActor;

	UPROPERTY(EditAnywhere, Category="Scene Bindings")
	TSoftObjectPtr<AReplayBatchController> ReplayBatchControllerActor;

	UPROPERTY(EditAnywhere, Category="Render")
	TSoftObjectPtr<ACineCameraActor> CineCameraActor;

	UPROPERTY(EditAnywhere, Category="Camera Config")
	FString CameraConfigJsonPath;

	UPROPERTY(EditAnywhere, Category="Render")
	TSoftObjectPtr<APostProcessVolume> PostProcessVolume;

	UPROPERTY(EditAnywhere, Category="Render")
	TSoftObjectPtr<UMaterialInterface> DepthPostProcessMaterial;

	UPROPERTY(EditAnywhere, Category="Render")
	TSoftObjectPtr<UMoviePipelinePrimaryConfig> MoviePipelineConfig;

	UPROPERTY(EditAnywhere, Category="Physics Export")
	FManagedPhysicsSequenceConfig PhysicalAsset;

	UPROPERTY(EditAnywhere, Category="Physics Export")
	FString PhysicalConfigJsonPath;

	UPROPERTY(EditAnywhere, Category="Physics Export")
	bool bAutoAssignPhysicalConfigToMoviePipeline = true;

	UPROPERTY(EditAnywhere, Category="Physics Import")
	FString PhysicsPresetImportRootPath;

	UPROPERTY(EditAnywhere, Category="Monitor Camera")
	float MonitorMoveSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, Category="Monitor Camera")
	float MonitorLookSpeed = 0.12f;

	UPROPERTY(EditAnywhere, Category="Monitor Camera")
	bool bMonitorInvertPitch = false;
};
