#include "Viewport/FactoryViewportStatus.h"

namespace
{
	EFactoryViewportMode GFactoryViewportMode = EFactoryViewportMode::Recording;
	TMap<FString, double> GRecordedDurationByScene;
	FString GCurrentRecordingSceneID;
}

void FFactoryViewportStatus::SetMode(EFactoryViewportMode InMode)
{
	GFactoryViewportMode = InMode;
}

EFactoryViewportMode FFactoryViewportStatus::GetMode()
{
	return GFactoryViewportMode;
}

FString FFactoryViewportStatus::GetModeLabel()
{
	return GFactoryViewportMode == EFactoryViewportMode::Replay
		? TEXT("Replay")
		: TEXT("Recording");
}

FString FFactoryViewportStatus::NormalizeSceneID(const FString& InSceneID)
{
	FString NormalizedSceneID = InSceneID.TrimStartAndEnd();
	if (!NormalizedSceneID.StartsWith(TEXT("UEDPIE_"), ESearchCase::CaseSensitive))
	{
		return NormalizedSceneID;
	}

	TArray<FString> Tokens;
	NormalizedSceneID.ParseIntoArray(Tokens, TEXT("_"), true);
	if (Tokens.Num() >= 3 && Tokens[0] == TEXT("UEDPIE") && Tokens[1].IsNumeric())
	{
		TArray<FString> RemainingTokens;
		for (int32 TokenIndex = 2; TokenIndex < Tokens.Num(); ++TokenIndex)
		{
			RemainingTokens.Add(Tokens[TokenIndex]);
		}
		return FString::Join(RemainingTokens, TEXT("_"));
	}

	return NormalizedSceneID;
}

FString FFactoryViewportStatus::FormatDuration(const double InSeconds)
{
	const int32 TotalSeconds = FMath::Max(0, FMath::FloorToInt(InSeconds + KINDA_SMALL_NUMBER));
	const int32 Hours = TotalSeconds / 3600;
	const int32 Minutes = (TotalSeconds / 60) % 60;
	const int32 Seconds = TotalSeconds % 60;
	return FString::Printf(TEXT("%02d:%02d:%02d"), Hours, Minutes, Seconds);
}

void FFactoryViewportStatus::SetCurrentRecordingScene(const FString& InSceneID)
{
	GCurrentRecordingSceneID = NormalizeSceneID(InSceneID);
}

void FFactoryViewportStatus::SetRecordedDurationForScene(const FString& InSceneID, const double InSeconds)
{
	GRecordedDurationByScene.FindOrAdd(NormalizeSceneID(InSceneID)) = FMath::Max(0.0, InSeconds);
}

void FFactoryViewportStatus::AddRecordedDuration(const FString& InSceneID, const double InSeconds)
{
	if (InSeconds <= 0.0)
	{
		return;
	}

	GRecordedDurationByScene.FindOrAdd(NormalizeSceneID(InSceneID)) += InSeconds;
}

double FFactoryViewportStatus::GetRecordedDurationForScene(const FString& InSceneID)
{
	return GRecordedDurationByScene.FindRef(NormalizeSceneID(InSceneID));
}

void FFactoryViewportStatus::SetRecordingProgressMap(const TMap<FString, double>& InProgressByScene)
{
	GRecordedDurationByScene.Reset();
	for (const TPair<FString, double>& Pair : InProgressByScene)
	{
		GRecordedDurationByScene.Add(NormalizeSceneID(Pair.Key), FMath::Max(0.0, Pair.Value));
	}
}

FString FFactoryViewportStatus::GetOverlayText(const bool bRecordingActive, const float RecordingElapsedSeconds)
{
	if (GFactoryViewportMode == EFactoryViewportMode::Recording)
	{
		const FString NormalizedSceneID = NormalizeSceneID(GCurrentRecordingSceneID);
		const double CollectedSeconds = GetRecordedDurationForScene(NormalizedSceneID);
		const double TotalSecondsIncludingActive = CollectedSeconds + (bRecordingActive ? FMath::Max(0.0f, RecordingElapsedSeconds) : 0.0f);
		FString OverlayText = FString::Printf(
			TEXT("Mode: %s | Level: %s | Recorded: %s | R: Start Record | T: Stop+Save | 1/2/3: Apply Physics Preset"),
			*GetModeLabel(),
			NormalizedSceneID.IsEmpty() ? TEXT("UnknownLevel") : *NormalizedSceneID,
			*FormatDuration(TotalSecondsIncludingActive));

		if (bRecordingActive)
		{
			const int32 TotalCentiseconds = FMath::Max(0, FMath::RoundToInt(RecordingElapsedSeconds * 100.0f));
			const int32 Minutes = TotalCentiseconds / 6000;
			const int32 Seconds = (TotalCentiseconds / 100) % 60;
			const int32 Centiseconds = TotalCentiseconds % 100;
			OverlayText += FString::Printf(TEXT(" | Current Take: %02d:%02d.%02d"), Minutes, Seconds, Centiseconds);
		}

		return OverlayText;
	}

	return FString::Printf(
		TEXT("Mode: %s | Y: Start Batch | U: Skip | M: Toggle Monitor"),
		*GetModeLabel());
}
