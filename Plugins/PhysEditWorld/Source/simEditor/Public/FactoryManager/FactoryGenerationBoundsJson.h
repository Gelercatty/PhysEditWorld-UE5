#pragma once

#include "CoreMinimal.h"

class ATriggerBox;
class UWorld;

struct SIMEDITOR_API FFactoryGenerationBoundsSaveResult
{
	bool bSuccess = false;
	int32 RegionCount = 0;
	FString LevelPackagePath;
	FString AbsoluteJsonPath;
	FString RelativeJsonPath;
	FString Message;
};

/** Shared editor/Python serializer for manually authored data-generation bounds. */
class SIMEDITOR_API FFactoryGenerationBoundsJson
{
public:
	static const FName BoundsActorTag;

	static FString GetConfigRootDirectory();
	static FString BuildAbsolutePathForLevel(const FString& LevelPackagePath);
	static FString BuildRelativePathForLevel(const FString& LevelPackagePath);

	static void CollectBoundsActors(UWorld* World, TArray<ATriggerBox*>& OutActors);
	static bool TrySaveWorldBounds(UWorld* World, FFactoryGenerationBoundsSaveResult& OutResult);
};
