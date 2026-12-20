#include "Cameras/ManagedCameraConfigJson.h"

#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Paths/FactoryPathUtils.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace ManagedCameraConfigJson
{
	static FString ProjectionModeToString(const ECameraProjectionMode::Type InProjectionMode)
	{
		switch (InProjectionMode)
		{
		case ECameraProjectionMode::Orthographic:
			return TEXT("Orthographic");
		case ECameraProjectionMode::Perspective:
		default:
			return TEXT("Perspective");
		}
	}

	static ECameraProjectionMode::Type ProjectionModeFromString(const FString& InProjectionMode)
	{
		return InProjectionMode.Equals(TEXT("Orthographic"), ESearchCase::IgnoreCase)
			? ECameraProjectionMode::Orthographic
			: ECameraProjectionMode::Perspective;
	}

	static void WriteCameraConfigFields(const FManagedCameraConfig& InConfig, const TSharedPtr<FJsonObject>& RootObject)
	{
		RootObject->SetNumberField(TEXT("FieldOfView"), InConfig.FieldOfView);
		RootObject->SetNumberField(TEXT("AspectRatio"), InConfig.AspectRatio);
		RootObject->SetStringField(TEXT("ProjectionMode"), ProjectionModeToString(InConfig.ProjectionMode));
		RootObject->SetNumberField(TEXT("OrthoWidth"), InConfig.OrthoWidth);
		RootObject->SetNumberField(TEXT("OrthoNearClipPlane"), InConfig.OrthoNearClipPlane);
		RootObject->SetNumberField(TEXT("OrthoFarClipPlane"), InConfig.OrthoFarClipPlane);
		RootObject->SetBoolField(TEXT("bConstrainAspectRatio"), InConfig.bConstrainAspectRatio);
		RootObject->SetBoolField(TEXT("bUseFieldOfViewForLOD"), InConfig.bUseFieldOfViewForLOD);
		RootObject->SetBoolField(TEXT("bUsePawnControlRotation"), InConfig.bUsePawnControlRotation);
		RootObject->SetNumberField(TEXT("PostProcessBlendWeight"), InConfig.PostProcessBlendWeight);
	}

	static void ReadCameraConfigFields(const TSharedPtr<FJsonObject>& RootObject, FManagedCameraConfig& OutConfig)
	{
		double NumberValue = 0.0;
		if (RootObject->TryGetNumberField(TEXT("FieldOfView"), NumberValue))
		{
			OutConfig.FieldOfView = static_cast<float>(NumberValue);
		}
		if (RootObject->TryGetNumberField(TEXT("AspectRatio"), NumberValue))
		{
			OutConfig.AspectRatio = static_cast<float>(NumberValue);
		}
		if (RootObject->TryGetNumberField(TEXT("OrthoWidth"), NumberValue))
		{
			OutConfig.OrthoWidth = static_cast<float>(NumberValue);
		}
		if (RootObject->TryGetNumberField(TEXT("OrthoNearClipPlane"), NumberValue))
		{
			OutConfig.OrthoNearClipPlane = static_cast<float>(NumberValue);
		}
		if (RootObject->TryGetNumberField(TEXT("OrthoFarClipPlane"), NumberValue))
		{
			OutConfig.OrthoFarClipPlane = static_cast<float>(NumberValue);
		}
		if (RootObject->TryGetNumberField(TEXT("PostProcessBlendWeight"), NumberValue))
		{
			OutConfig.PostProcessBlendWeight = static_cast<float>(NumberValue);
		}

		FString ProjectionMode;
		if (RootObject->TryGetStringField(TEXT("ProjectionMode"), ProjectionMode))
		{
			OutConfig.ProjectionMode = ProjectionModeFromString(ProjectionMode);
		}

		bool BoolValue = false;
		if (RootObject->TryGetBoolField(TEXT("bConstrainAspectRatio"), BoolValue))
		{
			OutConfig.bConstrainAspectRatio = BoolValue;
		}
		if (RootObject->TryGetBoolField(TEXT("bUseFieldOfViewForLOD"), BoolValue))
		{
			OutConfig.bUseFieldOfViewForLOD = BoolValue;
		}
		if (RootObject->TryGetBoolField(TEXT("bUsePawnControlRotation"), BoolValue))
		{
			OutConfig.bUsePawnControlRotation = BoolValue;
		}
	}
}

FString FManagedCameraConfigJson::GetConfigRootDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("CameraConfig"));
}

FString FManagedCameraConfigJson::NormalizeRelativePath(const FString& InPath)
{
	return FFactoryPathUtils::NormalizeSavedSubPath(InPath, TEXT("CameraConfig"), TEXT(".json"));
}

FString FManagedCameraConfigJson::ResolveConfigPath(const FString& InPath)
{
	return FFactoryPathUtils::ResolveSavedSubPath(InPath, GetConfigRootDirectory(), TEXT("CameraConfig"), TEXT(".json"));
}

FString FManagedCameraConfigJson::BuildDefaultConfigRelativePath(const FString& InLevelName)
{
	FString SafeLevelName = InLevelName.TrimStartAndEnd();
	if (SafeLevelName.IsEmpty())
	{
		SafeLevelName = TEXT("UnknownLevel");
	}

	FPaths::MakeValidFileName(SafeLevelName, TEXT('_'));
	const FString Timestamp = FDateTime::UtcNow().ToString(TEXT("%Y%m%d_%H%M%S"));
	return SafeLevelName / FString::Printf(TEXT("CameraConfig_%s.json"), *Timestamp);
}

bool FManagedCameraConfigJson::TryBuildFromCamera(const UCameraComponent* InCamera, FManagedCameraConfig& OutConfig, FString& OutError)
{
	if (!IsValid(InCamera))
	{
		OutError = TEXT("Camera reference is invalid.");
		return false;
	}

	OutConfig = FManagedCameraConfig();
	OutConfig.FieldOfView = InCamera->FieldOfView;
	OutConfig.AspectRatio = InCamera->AspectRatio;
	OutConfig.ProjectionMode = InCamera->ProjectionMode;
	OutConfig.OrthoWidth = InCamera->OrthoWidth;
	OutConfig.OrthoNearClipPlane = InCamera->OrthoNearClipPlane;
	OutConfig.OrthoFarClipPlane = InCamera->OrthoFarClipPlane;
	OutConfig.bConstrainAspectRatio = InCamera->bConstrainAspectRatio;
	OutConfig.bUseFieldOfViewForLOD = InCamera->bUseFieldOfViewForLOD;
	OutConfig.bUsePawnControlRotation = InCamera->bUsePawnControlRotation;
	OutConfig.PostProcessBlendWeight = InCamera->PostProcessBlendWeight;
	return true;
}

bool FManagedCameraConfigJson::TryApplyToCamera(UCameraComponent* InCamera, const FManagedCameraConfig& InConfig, FString& OutError)
{
	if (!IsValid(InCamera))
	{
		OutError = TEXT("Camera reference is invalid.");
		return false;
	}

	InCamera->Modify();
	InCamera->FieldOfView = InConfig.FieldOfView;
	InCamera->AspectRatio = InConfig.AspectRatio;
	InCamera->ProjectionMode = InConfig.ProjectionMode;
	InCamera->OrthoWidth = InConfig.OrthoWidth;
	InCamera->OrthoNearClipPlane = InConfig.OrthoNearClipPlane;
	InCamera->OrthoFarClipPlane = InConfig.OrthoFarClipPlane;
	InCamera->bConstrainAspectRatio = InConfig.bConstrainAspectRatio;
	InCamera->bUseFieldOfViewForLOD = InConfig.bUseFieldOfViewForLOD;
	InCamera->bUsePawnControlRotation = InConfig.bUsePawnControlRotation;
	InCamera->PostProcessBlendWeight = InConfig.PostProcessBlendWeight;
	InCamera->MarkPackageDirty();
	return true;
}

bool FManagedCameraConfigJson::TryBuildSceneConfig(const TArray<UCameraComponent*>& InCameras, const FString& InLevelName, FManagedSceneCameraConfig& OutConfig, FString& OutError)
{
	OutConfig = FManagedSceneCameraConfig();
	OutConfig.LevelName = InLevelName;
	OutConfig.ExportedAtUtc = FDateTime::UtcNow().ToIso8601();

	for (UCameraComponent* CameraComponent : InCameras)
	{
		if (!IsValid(CameraComponent))
		{
			continue;
		}

		FManagedSceneCameraRecord Record;
		Record.CameraName = CameraComponent->GetName();
		if (const AActor* Owner = CameraComponent->GetOwner())
		{
			Record.OwnerName = Owner->GetActorNameOrLabel();
			Record.OwnerActorPath = Owner->GetPathName();
		}
		Record.ComponentPath = CameraComponent->GetPathName();
		if (const USceneComponent* AttachParent = CameraComponent->GetAttachParent())
		{
			Record.AttachParentPath = AttachParent->GetPathName();
		}
		Record.AttachSocketName = CameraComponent->GetAttachSocketName().ToString();
		Record.bIsActive = CameraComponent->IsActive();

		if (!TryBuildFromCamera(CameraComponent, Record.Config, OutError))
		{
			return false;
		}

		OutConfig.Cameras.Add(MoveTemp(Record));
	}

	if (OutConfig.Cameras.Num() == 0)
	{
		OutError = TEXT("No valid UCameraComponent instances were found to export.");
		return false;
	}

	return true;
}

bool FManagedCameraConfigJson::TryLoadFromFile(const FString& InPath, FManagedSceneCameraConfig& OutConfig, FString& OutResolvedPath, FString& OutError)
{
	OutResolvedPath = ResolveConfigPath(InPath);
	if (OutResolvedPath.IsEmpty())
	{
		OutError = TEXT("Camera config json path is required.");
		return false;
	}

	if (!IFileManager::Get().FileExists(*OutResolvedPath))
	{
		OutError = FString::Printf(TEXT("Camera config json does not exist: %s"), *OutResolvedPath);
		return false;
	}

	FString FileContents;
	if (!FFileHelper::LoadFileToString(FileContents, *OutResolvedPath))
	{
		OutError = FString::Printf(TEXT("Failed to read camera config json: %s"), *OutResolvedPath);
		return false;
	}

	TSharedPtr<FJsonObject> RootObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FileContents);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		OutError = FString::Printf(TEXT("Invalid camera config json: %s"), *OutResolvedPath);
		return false;
	}

	OutConfig = FManagedSceneCameraConfig();
	RootObject->TryGetStringField(TEXT("LevelName"), OutConfig.LevelName);
	RootObject->TryGetStringField(TEXT("ExportedAtUtc"), OutConfig.ExportedAtUtc);

	const TArray<TSharedPtr<FJsonValue>>* CameraValues = nullptr;
	if (!RootObject->TryGetArrayField(TEXT("Cameras"), CameraValues) || !CameraValues)
	{
		OutError = FString::Printf(TEXT("Camera config json missing Cameras array: %s"), *OutResolvedPath);
		return false;
	}

	for (const TSharedPtr<FJsonValue>& CameraValue : *CameraValues)
	{
		const TSharedPtr<FJsonObject> CameraObject = CameraValue.IsValid() ? CameraValue->AsObject() : nullptr;
		if (!CameraObject.IsValid())
		{
			continue;
		}

		FManagedSceneCameraRecord Record;
		CameraObject->TryGetStringField(TEXT("CameraName"), Record.CameraName);
		CameraObject->TryGetStringField(TEXT("OwnerName"), Record.OwnerName);
		CameraObject->TryGetStringField(TEXT("OwnerActorPath"), Record.OwnerActorPath);
		CameraObject->TryGetStringField(TEXT("ComponentPath"), Record.ComponentPath);
		CameraObject->TryGetStringField(TEXT("AttachParentPath"), Record.AttachParentPath);
		CameraObject->TryGetStringField(TEXT("AttachSocketName"), Record.AttachSocketName);
		CameraObject->TryGetBoolField(TEXT("bIsActive"), Record.bIsActive);

		ManagedCameraConfigJson::ReadCameraConfigFields(CameraObject, Record.Config);
		OutConfig.Cameras.Add(MoveTemp(Record));
	}

	if (OutConfig.Cameras.Num() == 0)
	{
		OutError = FString::Printf(TEXT("Camera config json contains no camera records: %s"), *OutResolvedPath);
		return false;
	}

	return true;
}

bool FManagedCameraConfigJson::TrySaveToFile(const FManagedSceneCameraConfig& InConfig, const FString& InPath, FString& OutResolvedPath, FString& OutRelativePath, FString& OutError)
{
	OutRelativePath = NormalizeRelativePath(InPath);
	if (OutRelativePath.IsEmpty())
	{
		OutError = TEXT("Camera config json path is required.");
		return false;
	}

	const FString RootDirectory = GetConfigRootDirectory();
	OutResolvedPath = FPaths::ConvertRelativePathToFull(RootDirectory / OutRelativePath);
	FPaths::NormalizeFilename(OutResolvedPath);

	FString RelativeCheck = OutResolvedPath;
	if (!FPaths::MakePathRelativeTo(RelativeCheck, *RootDirectory) || RelativeCheck.StartsWith(TEXT("..")))
	{
		OutError = TEXT("Camera config json must stay inside Saved/CameraConfig.");
		return false;
	}

	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutResolvedPath), true))
	{
		OutError = FString::Printf(TEXT("Failed to create output directory for %s"), *OutResolvedPath);
		return false;
	}

	TSharedPtr<FJsonObject> RootObject = MakeShared<FJsonObject>();
	RootObject->SetStringField(TEXT("LevelName"), InConfig.LevelName);
	RootObject->SetStringField(TEXT("ExportedAtUtc"), InConfig.ExportedAtUtc);

	TArray<TSharedPtr<FJsonValue>> CameraValues;
	CameraValues.Reserve(InConfig.Cameras.Num());
	for (const FManagedSceneCameraRecord& Record : InConfig.Cameras)
	{
		TSharedPtr<FJsonObject> CameraObject = MakeShared<FJsonObject>();
		CameraObject->SetStringField(TEXT("CameraName"), Record.CameraName);
		CameraObject->SetStringField(TEXT("OwnerName"), Record.OwnerName);
		CameraObject->SetStringField(TEXT("OwnerActorPath"), Record.OwnerActorPath);
		CameraObject->SetStringField(TEXT("ComponentPath"), Record.ComponentPath);
		CameraObject->SetStringField(TEXT("AttachParentPath"), Record.AttachParentPath);
		CameraObject->SetStringField(TEXT("AttachSocketName"), Record.AttachSocketName);
		CameraObject->SetBoolField(TEXT("bIsActive"), Record.bIsActive);
		ManagedCameraConfigJson::WriteCameraConfigFields(Record.Config, CameraObject);
		CameraValues.Add(MakeShared<FJsonValueObject>(CameraObject));
	}
	RootObject->SetArrayField(TEXT("Cameras"), CameraValues);

	FString OutputJson;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputJson);
	if (!FJsonSerializer::Serialize(RootObject.ToSharedRef(), Writer))
	{
		OutError = TEXT("Failed to serialize camera config json.");
		return false;
	}

	if (!FFileHelper::SaveStringToFile(OutputJson, *OutResolvedPath))
	{
		OutError = FString::Printf(TEXT("Failed to write camera config json: %s"), *OutResolvedPath);
		return false;
	}

	return true;
}
