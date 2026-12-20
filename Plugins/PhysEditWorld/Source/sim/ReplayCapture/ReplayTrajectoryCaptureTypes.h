#pragma once

#include "CoreMinimal.h"

struct FReplayTrajectoryCaptureSequence
{
	FString SequenceId;
	FString CsvPath;
	double ExpectedDurationSeconds = 0.0;
};

struct FReplayTrajectoryCapturePlan
{
	int32 Version = 1;
	FString RunId;
	FString WorkerId;
	FString LevelPath;
	FString CharacterClassPath = TEXT("/Game/ThirdPerson/Blueprints/BP_ThirdPersonCharacter.BP_ThirdPersonCharacter_C");
	FString OutputDirectory;
	double FixedFps = 60.0;
	double StartupTimeoutSeconds = 30.0;
	bool bExitWhenDone = true;
	bool bOverwrite = false;
	TArray<FReplayTrajectoryCaptureSequence> Sequences;
};

struct FReplayTrajectoryCaptureResult
{
	FString SequenceId;
	FString CsvPath;
	FString TrajectoryPath;
	FString Status;
	FString Message;
	int64 SampleCount = 0;
	double ReplayDurationSeconds = 0.0;
};
