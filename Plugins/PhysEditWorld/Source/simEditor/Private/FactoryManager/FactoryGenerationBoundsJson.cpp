#include "FactoryManager/FactoryGenerationBoundsJson.h"

#include "Components/BoxComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/TriggerBox.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

const FName FFactoryGenerationBoundsJson::BoundsActorTag(TEXT("FactoryDataGenerationBounds"));

namespace FactoryGenerationBoundsJson
{
	static TSharedRef<FJsonObject> MakeVectorObject(const FVector& Value)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("x"), Value.X);
		Object->SetNumberField(TEXT("y"), Value.Y);
		Object->SetNumberField(TEXT("z"), Value.Z);
		return Object;
	}

	static TSharedRef<FJsonObject> MakeRotationObject(const FRotator& Value)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetNumberField(TEXT("pitch"), Value.Pitch);
		Object->SetNumberField(TEXT("yaw"), Value.Yaw);
		Object->SetNumberField(TEXT("roll"), Value.Roll);
		return Object;
	}

	static FString BuildLevelRelativeJsonPath(const FString& InLevelPackagePath)
	{
		FString LevelPackagePath = InLevelPackagePath;
		FPaths::NormalizeFilename(LevelPackagePath);
		LevelPackagePath.RemoveFromStart(TEXT("/Game/"));
		LevelPackagePath.RemoveFromStart(TEXT("Game/"));
		LevelPackagePath.RemoveFromStart(TEXT("/"));

		TArray<FString> Parts;
		LevelPackagePath.ParseIntoArray(Parts, TEXT("/"), true);
		for (FString& Part : Parts)
		{
			Part = FPaths::MakeValidFileName(Part);
		}

		if (Parts.IsEmpty())
		{
			Parts.Add(TEXT("UnknownLevel"));
		}

		return FString::Join(Parts, TEXT("/")) + TEXT(".json");
	}
}

FString FFactoryGenerationBoundsJson::GetConfigRootDirectory()
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("FactorySceneBounds"));
}

FString FFactoryGenerationBoundsJson::BuildAbsolutePathForLevel(const FString& LevelPackagePath)
{
	return FPaths::ConvertRelativePathToFull(
		GetConfigRootDirectory() / FactoryGenerationBoundsJson::BuildLevelRelativeJsonPath(LevelPackagePath));
}

FString FFactoryGenerationBoundsJson::BuildRelativePathForLevel(const FString& LevelPackagePath)
{
	return FString(TEXT("FactorySceneBounds/"))
		+ FactoryGenerationBoundsJson::BuildLevelRelativeJsonPath(LevelPackagePath);
}

void FFactoryGenerationBoundsJson::CollectBoundsActors(UWorld* World, TArray<ATriggerBox*>& OutActors)
{
	OutActors.Reset();
	if (!IsValid(World) || World->bIsTearingDown)
	{
		return;
	}

	for (TActorIterator<ATriggerBox> It(World); It; ++It)
	{
		ATriggerBox* Actor = *It;
		if (IsValid(Actor)
			&& !Actor->IsActorBeingDestroyed()
			&& Actor->Tags.Contains(BoundsActorTag)
			&& IsValid(Actor->FindComponentByClass<UBoxComponent>()))
		{
			OutActors.Add(Actor);
		}
	}

	OutActors.Sort([](const ATriggerBox& Left, const ATriggerBox& Right)
	{
		const int32 LabelComparison = Left.GetActorLabel().Compare(Right.GetActorLabel(), ESearchCase::IgnoreCase);
		return LabelComparison == 0
			? Left.GetPathName() < Right.GetPathName()
			: LabelComparison < 0;
	});
}

bool FFactoryGenerationBoundsJson::TrySaveWorldBounds(
	UWorld* World,
	FFactoryGenerationBoundsSaveResult& OutResult)
{
	OutResult = FFactoryGenerationBoundsSaveResult();
	if (!IsValid(World) || World->bIsTearingDown)
	{
		OutResult.Message = TEXT("No usable editor world is loaded.");
		return false;
	}

	OutResult.LevelPackagePath = World->GetOutermost()->GetName();
	if (OutResult.LevelPackagePath.IsEmpty()
		|| OutResult.LevelPackagePath.StartsWith(TEXT("/Temp/"), ESearchCase::IgnoreCase))
	{
		OutResult.Message = TEXT("Save the level before exporting its data-generation bounds.");
		return false;
	}

	TArray<ATriggerBox*> BoundsActors;
	CollectBoundsActors(World, BoundsActors);
	if (BoundsActors.IsEmpty())
	{
		OutResult.Message = TEXT("No Factory data-generation bounds exist in the current level. Add and resize a bounds box first.");
		return false;
	}

	TArray<TSharedPtr<FJsonValue>> RegionValues;
	RegionValues.Reserve(BoundsActors.Num());
	for (ATriggerBox* BoundsActor : BoundsActors)
	{
		UBoxComponent* BoxComponent = BoundsActor->FindComponentByClass<UBoxComponent>();
		if (!IsValid(BoxComponent))
		{
			continue;
		}

		BoxComponent->UpdateBounds();
		const FTransform ComponentTransform = BoxComponent->GetComponentTransform();
		const FVector Center = ComponentTransform.GetLocation();
		const FVector HalfExtent = BoxComponent->GetScaledBoxExtent();
		const FBox WorldAabb = BoxComponent->Bounds.GetBox();

		TSharedRef<FJsonObject> RegionObject = MakeShared<FJsonObject>();
		RegionObject->SetStringField(TEXT("name"), BoundsActor->GetActorLabel());
		RegionObject->SetStringField(TEXT("actor_path"), BoundsActor->GetPathName());
		RegionObject->SetStringField(TEXT("shape"), TEXT("oriented_box"));
		RegionObject->SetObjectField(TEXT("center_cm"), FactoryGenerationBoundsJson::MakeVectorObject(Center));
		RegionObject->SetObjectField(TEXT("rotation_deg"), FactoryGenerationBoundsJson::MakeRotationObject(ComponentTransform.Rotator()));
		RegionObject->SetObjectField(TEXT("half_extent_cm"), FactoryGenerationBoundsJson::MakeVectorObject(HalfExtent));
		RegionObject->SetObjectField(TEXT("aabb_min_cm"), FactoryGenerationBoundsJson::MakeVectorObject(WorldAabb.Min));
		RegionObject->SetObjectField(TEXT("aabb_max_cm"), FactoryGenerationBoundsJson::MakeVectorObject(WorldAabb.Max));
		RegionValues.Add(MakeShared<FJsonValueObject>(RegionObject));
	}

	if (RegionValues.IsEmpty())
	{
		OutResult.Message = TEXT("Factory bounds actors were found, but none had a usable BoxComponent.");
		return false;
	}

	TSharedRef<FJsonObject> RootObject = MakeShared<FJsonObject>();
	RootObject->SetNumberField(TEXT("schema_version"), 1);
	RootObject->SetStringField(TEXT("level_package_path"), OutResult.LevelPackagePath);
	RootObject->SetStringField(TEXT("coordinate_system"), TEXT("UnrealEngine_ZUp"));
	RootObject->SetStringField(TEXT("units"), TEXT("centimeters"));
	RootObject->SetStringField(TEXT("generated_utc"), FDateTime::UtcNow().ToIso8601());
	RootObject->SetArrayField(TEXT("regions"), RegionValues);

	FString JsonText;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&JsonText);
	if (!FJsonSerializer::Serialize(RootObject, Writer))
	{
		OutResult.Message = TEXT("Failed to serialize data-generation bounds JSON.");
		return false;
	}

	OutResult.AbsoluteJsonPath = BuildAbsolutePathForLevel(OutResult.LevelPackagePath);
	OutResult.RelativeJsonPath = BuildRelativePathForLevel(OutResult.LevelPackagePath);
	if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutResult.AbsoluteJsonPath), true))
	{
		OutResult.Message = FString::Printf(
			TEXT("Failed to create bounds output directory: %s"),
			*FPaths::GetPath(OutResult.AbsoluteJsonPath));
		return false;
	}

	if (!FFileHelper::SaveStringToFile(
		JsonText,
		*OutResult.AbsoluteJsonPath,
		FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		OutResult.Message = FString::Printf(TEXT("Failed to save bounds JSON: %s"), *OutResult.AbsoluteJsonPath);
		return false;
	}

	OutResult.bSuccess = true;
	OutResult.RegionCount = RegionValues.Num();
	OutResult.Message = FString::Printf(
		TEXT("Saved %d data-generation region(s) to %s"),
		OutResult.RegionCount,
		*OutResult.AbsoluteJsonPath);
	return true;
}
