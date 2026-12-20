#include "Paths/FactoryPathUtils.h"

#include "HAL/FileManager.h"
#include "Misc/Paths.h"

namespace
{
	FString StripWrappingQuotes(const FString& InValue)
	{
		FString Result = InValue.TrimStartAndEnd();
		if (Result.Len() >= 2)
		{
			const TCHAR First = Result[0];
			const TCHAR Last = Result[Result.Len() - 1];
			if ((First == TEXT('"') && Last == TEXT('"')) || (First == TEXT('\'') && Last == TEXT('\'')))
			{
				Result = Result.Mid(1, Result.Len() - 2).TrimStartAndEnd();
			}
		}
		return Result;
	}

	FString NormalizeAbsoluteDirectory(const FString& InDirectory)
	{
		FString Normalized = FPaths::ConvertRelativePathToFull(InDirectory);
		FPaths::NormalizeDirectoryName(Normalized);
		return Normalized;
	}

	FString NormalizeAbsoluteFilePath(const FString& InPath)
	{
		FString Normalized = FPaths::ConvertRelativePathToFull(InPath);
		FPaths::NormalizeFilename(Normalized);
		return Normalized;
	}

	FString EnsureExtension(const FString& InPath, const FString& RequiredExtension)
	{
		if (RequiredExtension.IsEmpty() || InPath.EndsWith(RequiredExtension, ESearchCase::IgnoreCase))
		{
			return InPath;
		}

		return InPath + RequiredExtension;
	}
}

FString FFactoryPathUtils::GetRecordedInputsRootDirectory()
{
	return NormalizeAbsoluteDirectory(FPaths::ProjectSavedDir() / TEXT("RecordedInputs"));
}

FString FFactoryPathUtils::NormalizeReplayCsvPath(const FString& InPath)
{
	return NormalizeSavedSubPath(InPath, TEXT("RecordedInputs"), TEXT(".csv"));
}

FString FFactoryPathUtils::ResolveReplayCsvPath(const FString& InPath)
{
	return ResolveSavedSubPath(InPath, GetRecordedInputsRootDirectory(), TEXT("RecordedInputs"), TEXT(".csv"));
}

FString FFactoryPathUtils::NormalizeSavedSubPath(const FString& InPath, const FString& SavedSubdirName, const FString& RequiredExtension)
{
	FString NormalizedPath = StripWrappingQuotes(InPath);
	FPaths::NormalizeFilename(NormalizedPath);

	if (NormalizedPath.IsEmpty())
	{
		return NormalizedPath;
	}

	const FString DirectPrefix = SavedSubdirName / TEXT("");
	const FString SavedPrefix = TEXT("Saved/") + DirectPrefix;

	if (NormalizedPath.StartsWith(SavedPrefix, ESearchCase::IgnoreCase))
	{
		NormalizedPath.RightChopInline(SavedPrefix.Len(), EAllowShrinking::No);
	}
	else if (NormalizedPath.StartsWith(DirectPrefix, ESearchCase::IgnoreCase))
	{
		NormalizedPath.RightChopInline(DirectPrefix.Len(), EAllowShrinking::No);
	}

	return EnsureExtension(NormalizedPath, RequiredExtension);
}

FString FFactoryPathUtils::ResolveSavedSubPath(const FString& InPath, const FString& RootDirectory, const FString& SavedSubdirName, const FString& RequiredExtension)
{
	const FString TrimmedPath = StripWrappingQuotes(InPath);
	if (TrimmedPath.IsEmpty())
	{
		return FString();
	}

	if (!FPaths::IsRelative(TrimmedPath) && IFileManager::Get().FileExists(*TrimmedPath))
	{
		return NormalizeAbsoluteFilePath(TrimmedPath);
	}

	return NormalizeAbsoluteFilePath(
		NormalizeAbsoluteDirectory(RootDirectory) / NormalizeSavedSubPath(TrimmedPath, SavedSubdirName, RequiredExtension));
}

bool FFactoryPathUtils::TryConvertAbsolutePathToRelativeUnderRoot(const FString& AbsolutePath, const FString& RootDirectory, FString& OutRelativePath)
{
	const FString NormalizedRoot = NormalizeAbsoluteDirectory(RootDirectory);
	const FString RootWithSlash = NormalizedRoot / TEXT("");
	const FString NormalizedAbsolute = NormalizeAbsoluteFilePath(AbsolutePath);

	if (!NormalizedAbsolute.StartsWith(RootWithSlash, ESearchCase::IgnoreCase))
	{
		return false;
	}

	FString RelativePath = NormalizedAbsolute;
	if (!FPaths::MakePathRelativeTo(RelativePath, *NormalizedRoot))
	{
		return false;
	}

	FPaths::NormalizeFilename(RelativePath);
	OutRelativePath = RelativePath;
	return true;
}

bool FFactoryPathUtils::IsRelativePathInsideRoot(
	const FString& InPath,
	const FString& RootDirectory,
	const FString& RequiredExtension,
	FString* OutFullPath,
	FString* OutRelativePath)
{
	FString RelativePath = StripWrappingQuotes(InPath);
	FPaths::NormalizeFilename(RelativePath);

	if (RelativePath.IsEmpty())
	{
		return false;
	}

	if (!RequiredExtension.IsEmpty() && !RelativePath.EndsWith(RequiredExtension, ESearchCase::IgnoreCase))
	{
		return false;
	}

	const FString NormalizedRoot = NormalizeAbsoluteDirectory(RootDirectory);
	const FString FullPath = NormalizeAbsoluteFilePath(NormalizedRoot / RelativePath);

	FString RelativeCheck = FullPath;
	if (!FPaths::MakePathRelativeTo(RelativeCheck, *NormalizedRoot) || RelativeCheck.StartsWith(TEXT("..")))
	{
		return false;
	}

	if (OutFullPath)
	{
		*OutFullPath = FullPath;
	}

	if (OutRelativePath)
	{
		FPaths::NormalizeFilename(RelativeCheck);
		*OutRelativePath = RelativeCheck;
	}

	return true;
}
