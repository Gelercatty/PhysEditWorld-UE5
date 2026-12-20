#pragma once

#include "CoreMinimal.h"
#include "Input/FInputFrame.h"
#include "MoviePipelineOutputBase.h"
#include "MoviePipelineReplayMetadataOutput.generated.h"

struct FMoviePipelineFrameOutputState;
class UMoviePipeline;

USTRUCT()
struct FReplayCameraTransformRecord
{
	GENERATED_BODY()

	UPROPERTY()
	FString CameraName;

	UPROPERTY()
	FString OwnerName;

	UPROPERTY()
	FTransform CameraTransform = FTransform::Identity;
};

USTRUCT()
struct FReplayFrameMetadataRecord
{
	GENERATED_BODY()

	UPROPERTY()
	int32 RenderFrameNumber = INDEX_NONE;

	UPROPERTY()
	int32 ShotFrameNumber = INDEX_NONE;

	UPROPERTY()
	float RenderTimeSeconds = 0.0f;

	UPROPERTY()
	FString ReplayCsvPath;

	UPROPERTY()
	FVector PlayerLocation = FVector::ZeroVector;

	UPROPERTY()
	FTransform PlayerTransform = FTransform::Identity;

	UPROPERTY()
	TArray<FReplayCameraTransformRecord> CameraTransforms;

	UPROPERTY()
	FString PhysicsStateJson = TEXT("{}");

	UPROPERTY()
	TArray<FInputFrame> FrameInputEvents;

	UPROPERTY()
	float ReplayDurationSeconds = 0.0f;

	UPROPERTY()
	bool bHasReplayTerminalMarker = false;

	UPROPERTY()
	FString ReplaySequenceId;
};

USTRUCT()
struct FReplayCameraNameMapRecord
{
	GENERATED_BODY()

	UPROPERTY()
	FString BindingId;

	UPROPERTY()
	FString SequenceId;

	UPROPERTY()
	FString MrqCameraName;

	UPROPERTY()
	int32 ShotIndex = INDEX_NONE;

	UPROPERTY()
	FString OwnerName;

	UPROPERTY()
	FString CameraComponentName;

	UPROPERTY()
	FString ComponentPath;

	UPROPERTY()
	FString OuterName;

	UPROPERTY()
	FString InnerName;

	UPROPERTY()
	int32 CameraIndex = INDEX_NONE;

	UPROPERTY()
	bool bResolved = false;
};

UCLASS(BlueprintType)
class SIM_API UMoviePipelineReplayMetadataOutput : public UMoviePipelineOutputBase
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="File Output", meta=(DisplayName="Frame CSV File Name Format"))
	FString FrameFileNameFormat = TEXT("{level_name}/{job_name}/meta_frame.csv");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="File Output", meta=(DisplayName="Time CSV File Name Format"))
	FString TimeFileNameFormat = TEXT("{level_name}/{job_name}/meta_time.csv");

protected:
	virtual void SetupForPipelineImpl(UMoviePipeline* InPipeline) override;
	virtual void TeardownForPipelineImpl(UMoviePipeline* InPipeline) override;
	virtual void OnReceiveImageDataImpl(FMoviePipelineMergerOutputFrame* InMergedOutputFrame) override;
	virtual void OnPostTickImpl() override;

#if WITH_EDITOR
	virtual FText GetDisplayText() const override;
	virtual FText GetFooterText(UMoviePipelineExecutorJob* InJob) const override;
#endif

private:
	bool ShouldCaptureFrame(const FMoviePipelineFrameOutputState& InOutputState) const;
	bool TryBuildCurrentFrameRecord(FReplayFrameMetadataRecord& OutRecord) const;
	bool TryBuildFrameRecordFromState(const FMoviePipelineFrameOutputState& InOutputState, FReplayFrameMetadataRecord& OutRecord) const;
	bool TryResolveOutputPaths(const FMoviePipelineFrameOutputState& InOutputState, FString& OutFrameCsvPath, FString& OutTimeCsvPath) const;
	bool TryResolveCameraMapJsonPath(const FMoviePipelineFrameOutputState& InOutputState, FString& OutCameraMapJsonPath) const;
	void CollectCameraNameMapRecord(const FMoviePipelineFrameOutputState& InOutputState);
	bool TryFlushCameraNameMap(UMoviePipeline* InPipeline);
	void WriteRecords(const FMoviePipelineFrameOutputState& InOutputState, const FReplayFrameMetadataRecord& InRecord);
	float ResolveRenderTimeSeconds(const FMoviePipelineFrameOutputState& InOutputState) const;
	FString EscapeCsvField(const FString& InValue) const;
	FString BuildFrameCsvHeader() const;
	FString BuildFrameCsvRow(const FReplayFrameMetadataRecord& InRecord) const;
	FString BuildTimeCsvHeader() const;
	FString BuildTimeCsvRows(const FReplayFrameMetadataRecord& InRecord);
	FString BuildCaptureEndCsvRow(const FReplayFrameMetadataRecord& InRecord, const FString& InStatus);
	FString BuildCameraMapJson(const TArray<FReplayCameraNameMapRecord>& InRecords, const UMoviePipeline* InPipeline) const;
	FString BuildFrameEventsJson(const TArray<FInputFrame>& InEvents) const;
	FString BuildPlayerTransformJson(const FReplayFrameMetadataRecord& InRecord) const;
	FString BuildCameraTransformsJson(const FReplayFrameMetadataRecord& InRecord) const;
	FString BuildPhysicsStateJson() const;
	FString BuildCaptureEnvironmentJson(const FReplayFrameMetadataRecord& InRecord) const;
	float ResolveTerminalEventTimeSeconds(const FReplayFrameMetadataRecord& InRecord) const;
	void TryAppendCaptureEndRow(UMoviePipeline* InPipeline);
	void ResetState();

	UPROPERTY(Transient)
	TMap<int32, FReplayFrameMetadataRecord> PendingFrameRecords;

	UPROPERTY(Transient)
	TSet<FString> InitializedOutputFiles;

	UPROPERTY(Transient)
	TArray<FReplayCameraNameMapRecord> CollectedCameraNameMapRecords;

	UPROPERTY(Transient)
	TSet<FString> CollectedCameraNameMapKeys;

	UPROPERTY(Transient)
	FString CachedCameraMapJsonPath;

	UPROPERTY(Transient)
	FString LastTimeCsvPath;

	UPROPERTY(Transient)
	FReplayFrameMetadataRecord LastFrameRecord;

	int32 LastCapturedOutputFrameNumber = INDEX_NONE;
	bool bHasLoggedFirstOutputPath = false;
	bool bHasWrittenCameraNameMap = false;
	bool bHasWrittenCaptureEndRow = false;
	bool bHasLastFrameRecord = false;
	int64 NextTimeEventId = 0;
};
