#pragma once

#include "CoreMinimal.h"
#include "FInputFrame.generated.h"

UENUM(BlueprintType)
enum class ERecordedInputTriggerEvent : uint8
{
	None,
	Started,
	Ongoing,
	Triggered,
	Completed,
	Canceled
};

UENUM(BlueprintType)
enum class ERecordedInputValueType : uint8
{
	Boolean,
	Axis1D,
	Axis2D,
	Axis3D
};

USTRUCT(BlueprintType)
struct FInputFrame
{
	GENERATED_BODY()

	UPROPERTY()
	float TimeSeconds = 0.0f;

	UPROPERTY()
	FString ActionName;

	UPROPERTY()
	FString ActionAssetPath;

	UPROPERTY()
	ERecordedInputTriggerEvent TriggerEvent = ERecordedInputTriggerEvent::None;

	UPROPERTY()
	ERecordedInputValueType ValueType = ERecordedInputValueType::Boolean;

	UPROPERTY()
	FVector Value = FVector::ZeroVector;

	UPROPERTY()
	TArray<FString> KeyNames;

	UPROPERTY()
	TArray<FString> ContextAssetPaths;

	UPROPERTY()
	TArray<int32> ContextPriorities;

	UPROPERTY()
	bool bApplyContextsOnReplay = true;

	UPROPERTY()
	int32 FrameIndex = 0;
};
