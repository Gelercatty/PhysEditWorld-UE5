#pragma once

#include "CoreMinimal.h"

enum class EFactoryViewportMode : uint8
{
	Recording,
	Replay
};

class SIM_API FFactoryViewportStatus
{
public:
	static void SetMode(EFactoryViewportMode InMode);
	static EFactoryViewportMode GetMode();
	static FString GetModeLabel();
	static FString NormalizeSceneID(const FString& InSceneID);
	static FString FormatDuration(double InSeconds);
	static void SetCurrentRecordingScene(const FString& InSceneID);
	static void SetRecordedDurationForScene(const FString& InSceneID, double InSeconds);
	static void AddRecordedDuration(const FString& InSceneID, double InSeconds);
	static double GetRecordedDurationForScene(const FString& InSceneID);
	static void SetRecordingProgressMap(const TMap<FString, double>& InProgressByScene);
	static FString GetOverlayText(bool bRecordingActive = false, float RecordingElapsedSeconds = 0.0f);
};
