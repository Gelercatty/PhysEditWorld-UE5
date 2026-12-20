#pragma once

#include "CoreMinimal.h"
#include "Physics/ManagedPhysicsConfigTypes.h"

class SIM_API FManagedPhysicsConfigJson
{
public:
	static FString GetConfigRootDirectory();
	static FString NormalizeRelativePath(const FString& InPath);
	static FString ResolveConfigPath(const FString& InPath);

	static bool TryLoadFromFile(const FString& InPath, FManagedPhysicsSequenceConfig& OutConfig, FString& OutResolvedPath, FString& OutError);
	static bool TrySaveToFile(const FManagedPhysicsSequenceConfig& InConfig, const FString& InPath, FString& OutResolvedPath, FString& OutRelativePath, FString& OutError);
};
