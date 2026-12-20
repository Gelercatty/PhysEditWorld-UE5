#pragma once

#include "CoreMinimal.h"
#include "Input/FInputFrame.h"

namespace InputReplaySerialization
{
inline const TCHAR* GetReplayEndActionName()
{
	return TEXT("__replay_end__");
}

inline const TCHAR* GetReplayEndStatusCompleted()
{
	return TEXT("completed");
}

inline const TCHAR* GetMetaCaptureEndActionName()
{
	return TEXT("__capture_end__");
}

inline const TCHAR* GetMetaEventKindInput()
{
	return TEXT("input");
}

inline const TCHAR* GetMetaEventKindCaptureEnd()
{
	return TEXT("capture_end");
}

inline bool IsReplayEndActionName(const FString& InActionName)
{
	return InActionName.Equals(GetReplayEndActionName(), ESearchCase::IgnoreCase);
}

inline FInputFrame BuildReplayEndMarkerFrame(const int32 InFrameIndex, const float InTimeSeconds)
{
	FInputFrame Frame;
	Frame.FrameIndex = InFrameIndex;
	Frame.TimeSeconds = InTimeSeconds;
	Frame.ActionName = GetReplayEndActionName();
	Frame.TriggerEvent = ERecordedInputTriggerEvent::Completed;
	Frame.ValueType = ERecordedInputValueType::Boolean;
	Frame.Value = FVector::ZeroVector;
	Frame.bApplyContextsOnReplay = false;
	return Frame;
}
}
