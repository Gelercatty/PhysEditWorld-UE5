#include "Physics/ManagedPhysicsConfigJson.h"

#include "Paths/FactoryPathUtils.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

namespace ManagedPhysicsConfigJson
{
	static TSharedPtr<FJsonObject> SerializePhysicsSettings(const FManagedPhysicsSettings& InSettings)
	{
		TSharedPtr<FJsonObject> JsonObject = MakeShared<FJsonObject>();
		JsonObject->SetNumberField(TEXT("GravityMultiplier"), InSettings.GravityMultiplier);
		return JsonObject;
	}

	static void DeserializePhysicsSettings(const TSharedPtr<FJsonObject>& InObject, FManagedPhysicsSettings& OutSettings)
	{
		if (!InObject.IsValid())
		{
			return;
		}

		double GravityMultiplier = OutSettings.GravityMultiplier;
		if (InObject->TryGetNumberField(TEXT("GravityMultiplier"), GravityMultiplier))
		{
			OutSettings.GravityMultiplier = static_cast<float>(GravityMultiplier);
		}
	}

}

FString FManagedPhysicsConfigJson::GetConfigRootDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("PhysicalConfigs"));
}

FString FManagedPhysicsConfigJson::NormalizeRelativePath(const FString& InPath)
{
	return FFactoryPathUtils::NormalizeSavedSubPath(InPath, TEXT("PhysicalConfigs"), TEXT(".json"));
}

FString FManagedPhysicsConfigJson::ResolveConfigPath(const FString& InPath)
{
	return FFactoryPathUtils::ResolveSavedSubPath(InPath, GetConfigRootDirectory(), TEXT("PhysicalConfigs"), TEXT(".json"));
}

bool FManagedPhysicsConfigJson::TryLoadFromFile(const FString& InPath, FManagedPhysicsSequenceConfig& OutConfig, FString& OutResolvedPath, FString& OutError)
{
	OutResolvedPath = ResolveConfigPath(InPath);
	if (OutResolvedPath.IsEmpty())
	{
		OutError = TEXT("Physics config json path is required.");
		return false;
	}

	if (!IFileManager::Get().FileExists(*OutResolvedPath))
	{
		OutError = FString::Printf(TEXT("Physics config json does not exist: %s"), *OutResolvedPath);
		return false;
	}

	FString FileContents;
	if (!FFileHelper::LoadFileToString(FileContents, *OutResolvedPath))
	{
		OutError = FString::Printf(TEXT("Failed to read physics config json: %s"), *OutResolvedPath);
		return false;
	}

	TSharedPtr<FJsonObject> RootObject;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(FileContents);
	if (!FJsonSerializer::Deserialize(Reader, RootObject) || !RootObject.IsValid())
	{
		OutError = FString::Printf(TEXT("Invalid physics config json: %s"), *OutResolvedPath);
		return false;
	}

	OutConfig = FManagedPhysicsSequenceConfig();
	RootObject->TryGetStringField(TEXT("names"), OutConfig.Names);

	const TSharedPtr<FJsonObject>* InitConfigObject = nullptr;
	if (RootObject->TryGetObjectField(TEXT("initConfig"), InitConfigObject) && InitConfigObject)
	{
		ManagedPhysicsConfigJson::DeserializePhysicsSettings(*InitConfigObject, OutConfig.InitConfig);
	}

	const TArray<TSharedPtr<FJsonValue>>* FrameConfigs = nullptr;
	if (RootObject->TryGetArrayField(TEXT("ConfigOnFrame"), FrameConfigs) && FrameConfigs)
	{
		for (const TSharedPtr<FJsonValue>& FrameValue : *FrameConfigs)
		{
			const TSharedPtr<FJsonObject> FrameObject = FrameValue.IsValid() ? FrameValue->AsObject() : nullptr;
			if (!FrameObject.IsValid())
			{
				continue;
			}

			FManagedPhysicsFrameConfig FrameConfig;
			FrameConfig.Frame = FrameObject->GetIntegerField(TEXT("frame"));

			const TSharedPtr<FJsonObject>* PhysicalConfigObject = nullptr;
			if ((FrameObject->TryGetObjectField(TEXT("PhycicalConfig"), PhysicalConfigObject)
				|| FrameObject->TryGetObjectField(TEXT("PhysicalConfig"), PhysicalConfigObject))
				&& PhysicalConfigObject)
			{
				ManagedPhysicsConfigJson::DeserializePhysicsSettings(*PhysicalConfigObject, FrameConfig.PhysicalConfig);
			}

			OutConfig.ConfigOnFrame.Add(MoveTemp(FrameConfig));
		}
	}

	return true;
}

bool FManagedPhysicsConfigJson::TrySaveToFile(const FManagedPhysicsSequenceConfig& InConfig, const FString& InPath, FString& OutResolvedPath, FString& OutRelativePath, FString& OutError)
{
	OutRelativePath = NormalizeRelativePath(InPath);
	if (OutRelativePath.IsEmpty())
	{
		OutError = TEXT("Physics config json path is required.");
		return false;
	}

	const FString RootDirectory = GetConfigRootDirectory();
	OutResolvedPath = FPaths::ConvertRelativePathToFull(RootDirectory / OutRelativePath);
	FPaths::NormalizeFilename(OutResolvedPath);

	FString RelativeCheck = OutResolvedPath;
	if (!FPaths::MakePathRelativeTo(RelativeCheck, *RootDirectory) || RelativeCheck.StartsWith(TEXT("..")))
	{
		OutError = TEXT("Physics config json must stay inside Saved/PhysicalConfigs.");
		return false;
	}

	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutResolvedPath), true))
	{
		OutError = FString::Printf(TEXT("Failed to create output directory for %s"), *OutResolvedPath);
		return false;
	}

	TSharedPtr<FJsonObject> RootObject = MakeShared<FJsonObject>();
	RootObject->SetStringField(TEXT("names"), InConfig.Names);
	RootObject->SetObjectField(TEXT("initConfig"), ManagedPhysicsConfigJson::SerializePhysicsSettings(InConfig.InitConfig));

	TArray<TSharedPtr<FJsonValue>> FrameArray;
	for (const FManagedPhysicsFrameConfig& FrameConfig : InConfig.ConfigOnFrame)
	{
		TSharedPtr<FJsonObject> FrameObject = MakeShared<FJsonObject>();
		FrameObject->SetNumberField(TEXT("frame"), FrameConfig.Frame);
		FrameObject->SetObjectField(TEXT("PhysicalConfig"), ManagedPhysicsConfigJson::SerializePhysicsSettings(FrameConfig.PhysicalConfig));
		FrameArray.Add(MakeShared<FJsonValueObject>(FrameObject));
	}
	RootObject->SetArrayField(TEXT("ConfigOnFrame"), FrameArray);

	FString OutputJson;
	TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&OutputJson);
	if (!FJsonSerializer::Serialize(RootObject.ToSharedRef(), Writer))
	{
		OutError = TEXT("Failed to serialize physics config json.");
		return false;
	}

	if (!FFileHelper::SaveStringToFile(OutputJson, *OutResolvedPath))
	{
		OutError = FString::Printf(TEXT("Failed to write physics config json: %s"), *OutResolvedPath);
		return false;
	}

	return true;
}
