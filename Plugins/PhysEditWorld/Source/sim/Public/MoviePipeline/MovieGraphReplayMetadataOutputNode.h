#pragma once

#include "CoreMinimal.h"
#include "Graph/Nodes/MovieGraphFileOutputNode.h"
#include "MoviePipeline/MoviePipelineReplayMetadataOutput.h"

#include "MovieGraphReplayMetadataOutputNode.generated.h"

UCLASS(BlueprintType)
class SIM_API UMovieGraphReplayMetadataOutputNode : public UMovieGraphFileOutputNode
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="File Output", meta=(DisplayName="Frame CSV File Name Format"))
	FString FrameFileNameFormat = TEXT("{level_name}/{job_name}/meta_frame.csv");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="File Output", meta=(DisplayName="Time CSV File Name Format"))
	FString TimeFileNameFormat = TEXT("{level_name}/{job_name}/meta_time.csv");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="File Output", meta=(DisplayName="Camera Map JSON File Name Format"))
	FString CameraMapFileNameFormat = TEXT("{level_name}/{job_name}/camera_name_map.json");

	virtual void OnReceiveImageDataImpl(UMovieGraphPipeline* InPipeline, UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData, const TSet<FMovieGraphRenderDataIdentifier>& InMask) override;
	virtual void OnAllFramesSubmittedImpl(UMovieGraphPipeline* InPipeline, TObjectPtr<UMovieGraphEvaluatedConfig>& InPrimaryJobEvaluatedGraph) override;

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
#endif

private:
	bool TryBuildFrameRecord(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig, const UE::MovieGraph::FMovieGraphSampleState& InSampleState, FReplayFrameMetadataRecord& OutRecord) const;
	bool TryResolveOutputPaths(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig, const UE::MovieGraph::FMovieGraphSampleState& InSampleState, const FMovieGraphRenderDataIdentifier& InRenderId, FString& OutFrameCsvPath, FString& OutTimeCsvPath) const;
	bool TryResolveCameraMapJsonPath(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig, const UE::MovieGraph::FMovieGraphSampleState& InSampleState, const FMovieGraphRenderDataIdentifier& InRenderId, FString& OutCameraMapJsonPath) const;
	void CollectCameraNameMapRecord(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig, const UE::MovieGraph::FMovieGraphSampleState& InSampleState, const FMovieGraphRenderDataIdentifier& InRenderId) const;
	bool TryFlushCameraNameMap(const UMovieGraphPipeline* InPipeline) const;
	void WriteRecords(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig, const UE::MovieGraph::FMovieGraphSampleState& InSampleState, const FMovieGraphRenderDataIdentifier& InRenderId, const FReplayFrameMetadataRecord& InRecord) const;
	float ResolveRenderTimeSeconds(const UMovieGraphEvaluatedConfig* InEvaluatedConfig, const UE::MovieGraph::FMovieGraphSampleState& InSampleState) const;
	FString ResolveReplayCsvPathForMetadata(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig) const;
	FString ResolveOutputPath(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig, const UE::MovieGraph::FMovieGraphSampleState& InSampleState, const FMovieGraphRenderDataIdentifier& InRenderId, const FString& InPathFormat, const TCHAR* InExtension) const;

	FString EscapeCsvField(const FString& InValue) const;
	FString BuildFrameCsvHeader() const;
	FString BuildFrameCsvRow(const FReplayFrameMetadataRecord& InRecord) const;
	FString BuildTimeCsvHeader() const;
	FString BuildTimeCsvRows(const FReplayFrameMetadataRecord& InRecord) const;
	FString BuildCaptureEndCsvRow(const FReplayFrameMetadataRecord& InRecord, const UWorld* InWorld, const FString& InStatus) const;
	FString BuildCameraMapJson(const TArray<FReplayCameraNameMapRecord>& InRecords, const UMovieGraphPipeline* InPipeline) const;
	FString BuildFrameEventsJson(const TArray<FInputFrame>& InEvents) const;
	FString BuildPlayerTransformJson(const FReplayFrameMetadataRecord& InRecord) const;
	FString BuildCameraTransformsJson(const FReplayFrameMetadataRecord& InRecord) const;
	FString BuildPhysicsStateJson(const UWorld* InWorld) const;
	FString BuildCaptureEnvironmentJson(const FReplayFrameMetadataRecord& InRecord, const UWorld* InWorld) const;
	float ResolveTerminalEventTimeSeconds(const FReplayFrameMetadataRecord& InRecord) const;
	void TryAppendCaptureEndRow(const UMovieGraphPipeline* InPipeline) const;
	void ResetState() const;

private:
	mutable TSet<FString> InitializedOutputFiles;
	mutable TArray<FReplayCameraNameMapRecord> CollectedCameraNameMapRecords;
	mutable TSet<FString> CollectedCameraNameMapKeys;
	mutable FString CachedCameraMapJsonPath;
	mutable FString LastTimeCsvPath;
	mutable FReplayFrameMetadataRecord LastFrameRecord;
	mutable int32 ReceivedImageCallbackCount = 0;
	mutable int32 ReceivedSampleStateCount = 0;
	mutable bool bHasLoggedFirstOutputPath = false;
	mutable bool bHasLoggedMissingSampleState = false;
	mutable bool bHasWrittenCameraNameMap = false;
	mutable bool bHasWrittenCaptureEndRow = false;
	mutable bool bStateInitialized = false;
	mutable bool bHasLastFrameRecord = false;
	mutable int64 NextTimeEventId = 0;
};
