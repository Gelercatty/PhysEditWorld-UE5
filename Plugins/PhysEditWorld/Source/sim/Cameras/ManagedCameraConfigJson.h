#pragma once

#include "CoreMinimal.h"

class UCameraComponent;

struct SIM_API FManagedCameraConfig
{
	float FieldOfView = 90.0f;
	float AspectRatio = 1.777778f;
	TEnumAsByte<ECameraProjectionMode::Type> ProjectionMode = ECameraProjectionMode::Perspective;
	float OrthoWidth = 512.0f;
	float OrthoNearClipPlane = 0.0f;
	float OrthoFarClipPlane = 0.0f;
	bool bConstrainAspectRatio = false;
	bool bUseFieldOfViewForLOD = true;
	bool bUsePawnControlRotation = false;
	float PostProcessBlendWeight = 1.0f;
};

struct SIM_API FManagedSceneCameraRecord
{
	FString CameraName;
	FString OwnerName;
	FString OwnerActorPath;
	FString ComponentPath;
	FString AttachParentPath;
	FString AttachSocketName;
	bool bIsActive = true;
	FManagedCameraConfig Config;
};

struct SIM_API FManagedSceneCameraConfig
{
	FString LevelName;
	FString ExportedAtUtc;
	TArray<FManagedSceneCameraRecord> Cameras;
};

class SIM_API FManagedCameraConfigJson
{
public:
	static FString GetConfigRootDirectory();
	static FString NormalizeRelativePath(const FString& InPath);
	static FString ResolveConfigPath(const FString& InPath);
	static FString BuildDefaultConfigRelativePath(const FString& InLevelName);

	static bool TryBuildFromCamera(const UCameraComponent* InCamera, FManagedCameraConfig& OutConfig, FString& OutError);
	static bool TryApplyToCamera(UCameraComponent* InCamera, const FManagedCameraConfig& InConfig, FString& OutError);
	static bool TryBuildSceneConfig(const TArray<UCameraComponent*>& InCameras, const FString& InLevelName, FManagedSceneCameraConfig& OutConfig, FString& OutError);
	static bool TryLoadFromFile(const FString& InPath, FManagedSceneCameraConfig& OutConfig, FString& OutResolvedPath, FString& OutError);
	static bool TrySaveToFile(const FManagedSceneCameraConfig& InConfig, const FString& InPath, FString& OutResolvedPath, FString& OutRelativePath, FString& OutError);
};
