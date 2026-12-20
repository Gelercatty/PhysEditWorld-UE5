#pragma once

#include "CoreMinimal.h"

class SIM_API FFactoryPathUtils
{
public:
	static FString GetRecordedInputsRootDirectory();

	static FString NormalizeReplayCsvPath(const FString& InPath);
	static FString ResolveReplayCsvPath(const FString& InPath);

	static FString NormalizeSavedSubPath(const FString& InPath, const FString& SavedSubdirName, const FString& RequiredExtension = FString());
	static FString ResolveSavedSubPath(const FString& InPath, const FString& RootDirectory, const FString& SavedSubdirName, const FString& RequiredExtension = FString());

	static bool TryConvertAbsolutePathToRelativeUnderRoot(const FString& AbsolutePath, const FString& RootDirectory, FString& OutRelativePath);
	static bool IsRelativePathInsideRoot(
		const FString& InPath,
		const FString& RootDirectory,
		const FString& RequiredExtension = FString(),
		FString* OutFullPath = nullptr,
		FString* OutRelativePath = nullptr);
};
