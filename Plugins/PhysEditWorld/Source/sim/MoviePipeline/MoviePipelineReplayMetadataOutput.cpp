#include "MoviePipeline/MoviePipelineReplayMetadataOutput.h"

#include "Input/FInputFrame.h"
#include "Input/InputReplaySerialization.h"
#include "Input/InputReplayerComponent.h"
#include "MoviePipeline.h"
#include "MoviePipelineQueue.h"
#include "MoviePipeline/MoviePipelineReplaySequenceSetting.h"
#include "MoviePipelineOutputSetting.h"
#include "MoviePipelinePrimaryConfig.h"
#include "MovieRenderPipelineDataTypes.h"
#include "Physics/PhysicsSettingsController.h"
#include "JsonObjectConverter.h"
#include "Camera/CameraComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "LevelSequence.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"

namespace
{
FString JoinContextPriorityValues(const TArray<int32>& InValues)
{
	TArray<FString> Tokens;
	Tokens.Reserve(InValues.Num());
	for (const int32 Value : InValues)
	{
		Tokens.Add(FString::FromInt(Value));
	}

	return FString::Join(Tokens, TEXT("|"));
}

FString BuildCameraMapRecordKey(const FReplayCameraNameMapRecord& InRecord)
{
	return FString::Printf(
		TEXT("%d|%d|%s|%s"),
		InRecord.ShotIndex,
		InRecord.CameraIndex,
		*InRecord.BindingId,
		*InRecord.SequenceId);
}

void TrimTrailingPeriods(FString& InOutPath)
{
	while (InOutPath.EndsWith(TEXT("."), ESearchCase::CaseSensitive))
	{
		InOutPath.LeftChopInline(1, EAllowShrinking::No);
	}
}

void NormalizeResolvedExtension(FString& InOutPath, const TCHAR* InExtension)
{
	const FString DotExtension = FString::Printf(TEXT(".%s"), InExtension);
	const FString DuplicateExtension = DotExtension + DotExtension;
	while (InOutPath.EndsWith(DuplicateExtension, ESearchCase::IgnoreCase))
	{
		InOutPath.LeftChopInline(DotExtension.Len(), EAllowShrinking::No);
	}

	if (!InOutPath.EndsWith(DotExtension, ESearchCase::IgnoreCase))
	{
		InOutPath += DotExtension;
	}
}

void CollectSceneCameraTransforms(UWorld* World, TArray<FReplayCameraTransformRecord>& OutCameraTransforms)
{
	OutCameraTransforms.Reset();
	if (!World)
	{
		return;
	}

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor))
		{
			continue;
		}

		TInlineComponentArray<UCameraComponent*> CameraComponents(Actor);
		for (UCameraComponent* CameraComponent : CameraComponents)
		{
			if (!IsValid(CameraComponent) || !CameraComponent->IsRegistered() || CameraComponent->IsEditorOnly())
			{
				continue;
			}

			FReplayCameraTransformRecord CameraRecord;
			CameraRecord.CameraName = CameraComponent->GetName();
			CameraRecord.OwnerName = Actor->GetActorNameOrLabel();
			CameraRecord.CameraTransform = CameraComponent->GetComponentTransform();
			OutCameraTransforms.Add(MoveTemp(CameraRecord));
		}
	}

	OutCameraTransforms.StableSort([](const FReplayCameraTransformRecord& Left, const FReplayCameraTransformRecord& Right)
	{
		const FString LeftKey = Left.OwnerName + TEXT(".") + Left.CameraName;
		const FString RightKey = Right.OwnerName + TEXT(".") + Right.CameraName;
		return LeftKey < RightKey;
	});
}
}

void UMoviePipelineReplayMetadataOutput::SetupForPipelineImpl(UMoviePipeline* InPipeline)
{
	Super::SetupForPipelineImpl(InPipeline);
	ResetState();
}

void UMoviePipelineReplayMetadataOutput::TeardownForPipelineImpl(UMoviePipeline* InPipeline)
{
	TryAppendCaptureEndRow(InPipeline);
	TryFlushCameraNameMap(InPipeline);
	ResetState();
	Super::TeardownForPipelineImpl(InPipeline);
}

void UMoviePipelineReplayMetadataOutput::OnPostTickImpl()
{
	UMoviePipeline* Pipeline = GetPipeline();
	if (!Pipeline)
	{
		return;
	}

	const FMoviePipelineFrameOutputState& OutputState = Pipeline->GetOutputState();
	CollectCameraNameMapRecord(OutputState);

	if (!ShouldCaptureFrame(OutputState))
	{
		return;
	}

	if (LastCapturedOutputFrameNumber == OutputState.OutputFrameNumber)
	{
		return;
	}

	FReplayFrameMetadataRecord Record;
	if (!TryBuildFrameRecordFromState(OutputState, Record))
	{
		return;
	}

	PendingFrameRecords.Add(OutputState.OutputFrameNumber, MoveTemp(Record));
	LastCapturedOutputFrameNumber = OutputState.OutputFrameNumber;
}

void UMoviePipelineReplayMetadataOutput::OnReceiveImageDataImpl(FMoviePipelineMergerOutputFrame* InMergedOutputFrame)
{
	if (!InMergedOutputFrame)
	{
		return;
	}

	const FReplayFrameMetadataRecord* Record = PendingFrameRecords.Find(InMergedOutputFrame->FrameOutputState.OutputFrameNumber);
	FReplayFrameMetadataRecord FallbackRecord;
	if (!Record)
	{
		if (!TryBuildFrameRecordFromState(InMergedOutputFrame->FrameOutputState, FallbackRecord))
		{
			UE_LOG(LogTemp, Warning, TEXT("ReplayMetadata: no frame record available for output frame %d"),
				InMergedOutputFrame->FrameOutputState.OutputFrameNumber);
			return;
		}

		Record = &FallbackRecord;
	}

	WriteRecords(InMergedOutputFrame->FrameOutputState, *Record);
	CollectCameraNameMapRecord(InMergedOutputFrame->FrameOutputState);

	PendingFrameRecords.Remove(InMergedOutputFrame->FrameOutputState.OutputFrameNumber);
}

#if WITH_EDITOR
FText UMoviePipelineReplayMetadataOutput::GetDisplayText() const
{
	return NSLOCTEXT("MoviePipelineReplayMetadataOutput", "DisplayName", "Replay Metadata CSV");
}

FText UMoviePipelineReplayMetadataOutput::GetFooterText(UMoviePipelineExecutorJob* InJob) const
{
	return FText::FromString(TEXT("Captures replay input, player location, and physics state for each rendered frame."));
}
#endif

bool UMoviePipelineReplayMetadataOutput::ShouldCaptureFrame(const FMoviePipelineFrameOutputState& InOutputState) const
{
	return InOutputState.OutputFrameNumber >= 0
		&& !InOutputState.bSkipRendering
		&& !InOutputState.bDiscardRenderResult;
}

bool UMoviePipelineReplayMetadataOutput::TryBuildCurrentFrameRecord(FReplayFrameMetadataRecord& OutRecord) const
{
	UMoviePipeline* Pipeline = GetPipeline();
	if (!Pipeline)
	{
		return false;
	}

	return TryBuildFrameRecordFromState(Pipeline->GetOutputState(), OutRecord);
}

bool UMoviePipelineReplayMetadataOutput::TryBuildFrameRecordFromState(const FMoviePipelineFrameOutputState& InOutputState, FReplayFrameMetadataRecord& OutRecord) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

	OutRecord.RenderFrameNumber = InOutputState.OutputFrameNumber;
	OutRecord.ShotFrameNumber = InOutputState.ShotOutputFrameNumber;
	OutRecord.RenderTimeSeconds = ResolveRenderTimeSeconds(InOutputState);

	if (UMoviePipeline* Pipeline = GetPipeline())
	{
		if (const UMoviePipelinePrimaryConfig* PrimaryConfig = Pipeline->GetPipelinePrimaryConfig())
		{
			if (const UMoviePipelineReplaySequenceSetting* ReplaySetting = PrimaryConfig->FindSetting<UMoviePipelineReplaySequenceSetting>())
			{
				OutRecord.ReplayCsvPath = ReplaySetting->GetReplayCsvPathForMetadata();
			}
		}
	}

	ACharacter* Character = nullptr;
	UInputReplayerComponent* Replayer = nullptr;
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		if (UInputReplayerComponent* CandidateReplayer = It->FindComponentByClass<UInputReplayerComponent>())
		{
			Character = *It;
			Replayer = CandidateReplayer;
			break;
		}
	}

	if (!Character)
	{
		Character = UGameplayStatics::GetPlayerCharacter(World, 0);
		if (!Character)
		{
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				Character = *It;
				break;
			}
		}
	}

	if (!Replayer && Character)
	{
		Replayer = Character->FindComponentByClass<UInputReplayerComponent>();
	}

	if (Character)
	{
		OutRecord.PlayerTransform = Character->GetActorTransform();
		OutRecord.PlayerLocation = OutRecord.PlayerTransform.GetLocation();
	}

	if (Replayer)
	{
		Replayer->ConsumeAppliedReplayFrames(OutRecord.FrameInputEvents);
		OutRecord.ReplayDurationSeconds = Replayer->GetLoadedReplayDurationSeconds();
		OutRecord.bHasReplayTerminalMarker = Replayer->HasLoadedReplayTerminalMarker();
		OutRecord.ReplaySequenceId = Replayer->GetLoadedSequenceId();
	}

	CollectSceneCameraTransforms(World, OutRecord.CameraTransforms);

	OutRecord.PhysicsStateJson = BuildPhysicsStateJson();

	return true;
}

bool UMoviePipelineReplayMetadataOutput::TryResolveOutputPaths(
	const FMoviePipelineFrameOutputState& InOutputState,
	FString& OutFrameCsvPath,
	FString& OutTimeCsvPath) const
{
	UMoviePipeline* Pipeline = GetPipeline();
	if (!Pipeline)
	{
		return false;
	}

	const UMoviePipelinePrimaryConfig* PrimaryConfig = Pipeline->GetPipelinePrimaryConfig();
	const UMoviePipelineOutputSetting* OutputSetting = PrimaryConfig ? PrimaryConfig->FindSetting<UMoviePipelineOutputSetting>() : nullptr;

	FMoviePipelineFormatArgs FormatArgs;
	const TMap<FString, FString> FormatOverrides;
	FString FramePathFormat = FrameFileNameFormat;
	FString TimePathFormat = TimeFileNameFormat;
	if (OutputSetting)
	{
		FramePathFormat = OutputSetting->OutputDirectory.Path / FramePathFormat;
		TimePathFormat = OutputSetting->OutputDirectory.Path / TimePathFormat;
	}

	Pipeline->ResolveFilenameFormatArguments(FramePathFormat, FormatOverrides, OutFrameCsvPath, FormatArgs, &InOutputState);
	Pipeline->ResolveFilenameFormatArguments(TimePathFormat, FormatOverrides, OutTimeCsvPath, FormatArgs, &InOutputState);

	OutFrameCsvPath.ReplaceInline(TEXT("{ext}"), TEXT(""));
	OutFrameCsvPath.ReplaceInline(TEXT(".."), TEXT("."));
	OutTimeCsvPath.ReplaceInline(TEXT("{ext}"), TEXT(""));
	OutTimeCsvPath.ReplaceInline(TEXT(".."), TEXT("."));
	TrimTrailingPeriods(OutFrameCsvPath);
	TrimTrailingPeriods(OutTimeCsvPath);
	NormalizeResolvedExtension(OutFrameCsvPath, TEXT("csv"));
	NormalizeResolvedExtension(OutTimeCsvPath, TEXT("csv"));

	return !OutFrameCsvPath.IsEmpty() && !OutTimeCsvPath.IsEmpty();
}

bool UMoviePipelineReplayMetadataOutput::TryResolveCameraMapJsonPath(
	const FMoviePipelineFrameOutputState& InOutputState,
	FString& OutCameraMapJsonPath) const
{
	UMoviePipeline* Pipeline = GetPipeline();
	if (!Pipeline)
	{
		return false;
	}

	const UMoviePipelinePrimaryConfig* PrimaryConfig = Pipeline->GetPipelinePrimaryConfig();
	const UMoviePipelineOutputSetting* OutputSetting = PrimaryConfig ? PrimaryConfig->FindSetting<UMoviePipelineOutputSetting>() : nullptr;
	FMoviePipelineFormatArgs FormatArgs;
	const TMap<FString, FString> FormatOverrides;
	FString CameraMapPathFormat = TEXT("{level_name}/{job_name}/camera_name_map.json");
	if (OutputSetting)
	{
		CameraMapPathFormat = OutputSetting->OutputDirectory.Path / CameraMapPathFormat;
	}

	Pipeline->ResolveFilenameFormatArguments(CameraMapPathFormat, FormatOverrides, OutCameraMapJsonPath, FormatArgs, &InOutputState);
	OutCameraMapJsonPath.ReplaceInline(TEXT("{ext}"), TEXT(""));
	OutCameraMapJsonPath.ReplaceInline(TEXT(".."), TEXT("."));
	TrimTrailingPeriods(OutCameraMapJsonPath);
	NormalizeResolvedExtension(OutCameraMapJsonPath, TEXT("json"));

	return !OutCameraMapJsonPath.IsEmpty();
}

void UMoviePipelineReplayMetadataOutput::CollectCameraNameMapRecord(const FMoviePipelineFrameOutputState& InOutputState)
{
	if (bHasWrittenCameraNameMap)
	{
		return;
	}

	UMoviePipeline* InPipeline = GetPipeline();
	if (!InPipeline)
	{
		return;
	}

	const TArray<UMoviePipelineExecutorShot*>& Shots = InPipeline->GetActiveShotList();
	if (!Shots.IsValidIndex(InOutputState.ShotIndex))
	{
		return;
	}

	UMoviePipelineExecutorShot* Shot = Shots[InOutputState.ShotIndex];
	if (!Shot)
	{
		return;
	}

	if (InOutputState.CameraIndex < 0 || !Shot->SidecarCameras.IsValidIndex(InOutputState.CameraIndex))
	{
		return;
	}

	if (CachedCameraMapJsonPath.IsEmpty())
	{
		TryResolveCameraMapJsonPath(InOutputState, CachedCameraMapJsonPath);
	}

	for (int32 CameraIndex = 0; CameraIndex < Shot->SidecarCameras.Num(); ++CameraIndex)
	{
		const FMoviePipelineSidecarCamera& SidecarCamera = Shot->SidecarCameras[CameraIndex];
		FReplayCameraNameMapRecord Record;
		Record.ShotIndex = InOutputState.ShotIndex;
		Record.MrqCameraName = Shot->GetCameraName(CameraIndex);
		Record.OuterName = Shot->OuterName;
		Record.InnerName = Shot->InnerName;
		Record.CameraIndex = CameraIndex;
		Record.BindingId = SidecarCamera.BindingId.ToString(EGuidFormats::DigitsWithHyphensInBraces);
		Record.SequenceId = LexToString(SidecarCamera.SequenceId);

		FMinimalViewInfo ViewInfo;
		UCameraComponent* CameraComponent = nullptr;
		InPipeline->GetSidecarCameraData(Shot, CameraIndex, ViewInfo, &CameraComponent);
		if (CameraComponent)
		{
			AActor* OwnerActor = CameraComponent->GetOwner();
			Record.OwnerName = OwnerActor ? OwnerActor->GetActorNameOrLabel() : FString();
			Record.CameraComponentName = CameraComponent->GetName();
			Record.ComponentPath = CameraComponent->GetPathName();
			Record.bResolved = true;
		}

		const FString RecordKey = BuildCameraMapRecordKey(Record);
		if (!CollectedCameraNameMapKeys.Contains(RecordKey))
		{
			CollectedCameraNameMapKeys.Add(RecordKey);
			CollectedCameraNameMapRecords.Add(MoveTemp(Record));
		}
	}
}

bool UMoviePipelineReplayMetadataOutput::TryFlushCameraNameMap(UMoviePipeline* InPipeline)
{
	if (!InPipeline || bHasWrittenCameraNameMap)
	{
		return bHasWrittenCameraNameMap;
	}

	if (CollectedCameraNameMapRecords.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("ReplayMetadata: no camera mappings were collected. Ensure Replay Metadata CSV is enabled and MRQ is rendering all cameras."));
		return false;
	}

	if (CachedCameraMapJsonPath.IsEmpty())
	{
		const FMoviePipelineFrameOutputState& OutputState = InPipeline->GetOutputState();
		if (!TryResolveCameraMapJsonPath(OutputState, CachedCameraMapJsonPath))
		{
			UE_LOG(LogTemp, Warning, TEXT("ReplayMetadata: failed to resolve camera map output path."));
			return false;
		}
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(CachedCameraMapJsonPath), true);
	const FString JsonText = BuildCameraMapJson(CollectedCameraNameMapRecords, InPipeline);
	if (!FFileHelper::SaveStringToFile(JsonText, *CachedCameraMapJsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTemp, Warning, TEXT("ReplayMetadata: failed to write camera name map json to %s"), *CachedCameraMapJsonPath);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("ReplayMetadata: wrote %d camera mapping entries to %s"),
		CollectedCameraNameMapRecords.Num(),
		*CachedCameraMapJsonPath);
	bHasWrittenCameraNameMap = true;
	return true;
}

void UMoviePipelineReplayMetadataOutput::WriteRecords(const FMoviePipelineFrameOutputState& InOutputState, const FReplayFrameMetadataRecord& InRecord)
{
	FString FrameCsvPath;
	FString TimeCsvPath;
	if (!TryResolveOutputPaths(InOutputState, FrameCsvPath, TimeCsvPath))
	{
		return;
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FrameCsvPath), true);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(TimeCsvPath), true);

	if (!bHasLoggedFirstOutputPath)
	{
		UE_LOG(LogTemp, Log, TEXT("ReplayMetadata: writing frame metadata to %s"), *FrameCsvPath);
		UE_LOG(LogTemp, Log, TEXT("ReplayMetadata: writing time metadata to %s"), *TimeCsvPath);
		bHasLoggedFirstOutputPath = true;
	}

	const FString FrameRow = BuildFrameCsvRow(InRecord);
	const FString TimeRows = BuildTimeCsvRows(InRecord);
	LastTimeCsvPath = TimeCsvPath;
	LastFrameRecord = InRecord;
	bHasLastFrameRecord = true;

	if (!InitializedOutputFiles.Contains(FrameCsvPath))
	{
		FFileHelper::SaveStringToFile(
			BuildFrameCsvHeader() + FrameRow,
			*FrameCsvPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		InitializedOutputFiles.Add(FrameCsvPath);
	}
	else
	{
		FFileHelper::SaveStringToFile(
			FrameRow,
			*FrameCsvPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&IFileManager::Get(),
			FILEWRITE_Append);
	}

	if (!InitializedOutputFiles.Contains(TimeCsvPath))
	{
		FFileHelper::SaveStringToFile(
			BuildTimeCsvHeader() + TimeRows,
			*TimeCsvPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		InitializedOutputFiles.Add(TimeCsvPath);
	}
	else if (!TimeRows.IsEmpty())
	{
		FFileHelper::SaveStringToFile(
			TimeRows,
			*TimeCsvPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&IFileManager::Get(),
			FILEWRITE_Append);
	}
}

float UMoviePipelineReplayMetadataOutput::ResolveRenderTimeSeconds(const FMoviePipelineFrameOutputState& InOutputState) const
{
	float FramesPerSecond = 0.0f;
	if (UMoviePipeline* Pipeline = GetPipeline())
	{
		if (const UMoviePipelinePrimaryConfig* PrimaryConfig = Pipeline->GetPipelinePrimaryConfig())
		{
			if (const UMoviePipelineOutputSetting* OutputSetting = PrimaryConfig->FindSetting<UMoviePipelineOutputSetting>())
			{
				FramesPerSecond = OutputSetting->OutputFrameRate.AsDecimal();
			}
		}
	}

	return FramesPerSecond > KINDA_SMALL_NUMBER
		? static_cast<float>(InOutputState.OutputFrameNumber) / FramesPerSecond
		: 0.0f;
}

FString UMoviePipelineReplayMetadataOutput::EscapeCsvField(const FString& InValue) const
{
	FString Escaped = InValue;
	Escaped.ReplaceInline(TEXT("\""), TEXT("\"\""));
	if (Escaped.Contains(TEXT(",")) || Escaped.Contains(TEXT("\"")) || Escaped.Contains(TEXT("\n")))
	{
		return FString::Printf(TEXT("\"%s\""), *Escaped);
	}

	return Escaped;
}

FString UMoviePipelineReplayMetadataOutput::BuildFrameCsvHeader() const
{
	return TEXT("render_frame,shot_frame,render_time_seconds,replay_csv_path,frame_event_count,frame_events_json,player_transform,camera_transforms_json,physics_state_json\n");
}

FString UMoviePipelineReplayMetadataOutput::BuildFrameCsvRow(const FReplayFrameMetadataRecord& InRecord) const
{
	return FString::Printf(
		TEXT("%d,%d,%.6f,%s,%d,%s,%s,%s,%s\n"),
		InRecord.RenderFrameNumber,
		InRecord.ShotFrameNumber,
		InRecord.RenderTimeSeconds,
		*EscapeCsvField(InRecord.ReplayCsvPath),
		InRecord.FrameInputEvents.Num(),
		*EscapeCsvField(BuildFrameEventsJson(InRecord.FrameInputEvents)),
		*EscapeCsvField(BuildPlayerTransformJson(InRecord)),
		*EscapeCsvField(BuildCameraTransformsJson(InRecord)),
		*EscapeCsvField(InRecord.PhysicsStateJson));
}

FString UMoviePipelineReplayMetadataOutput::BuildTimeCsvHeader() const
{
	return TEXT("event_id,render_frame,render_time_seconds,input_action,input_type,input_value_x,input_value_y,input_value_z,physics_state_json,event_kind,event_status,event_time_seconds,event_environment_json\n");
}

FString UMoviePipelineReplayMetadataOutput::BuildTimeCsvRows(const FReplayFrameMetadataRecord& InRecord)
{
	FString Rows;
	for (const FInputFrame& Event : InRecord.FrameInputEvents)
	{
		Rows += FString::Printf(
			TEXT("%lld,%d,%.6f,%s,%d,%.6f,%.6f,%.6f,%s,%s,%s,%.6f,%s\n"),
			NextTimeEventId++,
			InRecord.RenderFrameNumber,
			InRecord.RenderTimeSeconds,
			*EscapeCsvField(Event.ActionName),
			static_cast<int32>(Event.TriggerEvent),
			Event.Value.X,
			Event.Value.Y,
			Event.Value.Z,
			*EscapeCsvField(InRecord.PhysicsStateJson),
			*EscapeCsvField(InputReplaySerialization::GetMetaEventKindInput()),
			TEXT(""),
			Event.TimeSeconds,
			TEXT(""));
	}

	return Rows;
}

FString UMoviePipelineReplayMetadataOutput::BuildCaptureEndCsvRow(const FReplayFrameMetadataRecord& InRecord, const FString& InStatus)
{
	const float TerminalEventTimeSeconds = ResolveTerminalEventTimeSeconds(InRecord);
	return FString::Printf(
		TEXT("%lld,%d,%.6f,%s,%d,%.6f,%.6f,%.6f,%s,%s,%s,%.6f,%s\n"),
		NextTimeEventId++,
		InRecord.RenderFrameNumber,
		InRecord.RenderTimeSeconds,
		*EscapeCsvField(InputReplaySerialization::GetMetaCaptureEndActionName()),
		static_cast<int32>(ERecordedInputTriggerEvent::Completed),
		0.0f,
		0.0f,
		0.0f,
		*EscapeCsvField(InRecord.PhysicsStateJson),
		*EscapeCsvField(InputReplaySerialization::GetMetaEventKindCaptureEnd()),
		*EscapeCsvField(InStatus),
		TerminalEventTimeSeconds,
		*EscapeCsvField(BuildCaptureEnvironmentJson(InRecord)));
}

FString UMoviePipelineReplayMetadataOutput::BuildCameraMapJson(
	const TArray<FReplayCameraNameMapRecord>& InRecords,
	const UMoviePipeline* InPipeline) const
{
	const TSharedPtr<FJsonObject> RootObject = MakeShared<FJsonObject>();
	const FString JobName = InPipeline && InPipeline->GetCurrentJob() ? InPipeline->GetCurrentJob()->JobName : FString();
	const ULevelSequence* TargetSequence = InPipeline ? InPipeline->GetTargetSequence() : nullptr;
	const FString LevelName = TargetSequence ? TargetSequence->GetName() : FString();
	RootObject->SetStringField(TEXT("generated_at_utc"), FDateTime::UtcNow().ToIso8601());
	RootObject->SetStringField(TEXT("job_name"), JobName);
	RootObject->SetStringField(TEXT("level_name"), LevelName);

	TArray<TSharedPtr<FJsonValue>> RecordValues;
	RecordValues.Reserve(InRecords.Num());
	for (const FReplayCameraNameMapRecord& Record : InRecords)
	{
		const TSharedPtr<FJsonObject> RecordObject = MakeShared<FJsonObject>();
		RecordObject->SetNumberField(TEXT("shot_index"), Record.ShotIndex);
		RecordObject->SetStringField(TEXT("outer_name"), Record.OuterName);
		RecordObject->SetStringField(TEXT("inner_name"), Record.InnerName);
		RecordObject->SetNumberField(TEXT("camera_index"), Record.CameraIndex);
		RecordObject->SetStringField(TEXT("binding_id"), Record.BindingId);
		RecordObject->SetStringField(TEXT("sequence_id"), Record.SequenceId);
		RecordObject->SetStringField(TEXT("mrq_camera_name"), Record.MrqCameraName);
		RecordObject->SetStringField(TEXT("owner_name"), Record.OwnerName);
		RecordObject->SetStringField(TEXT("camera_component_name"), Record.CameraComponentName);
		RecordObject->SetStringField(TEXT("component_path"), Record.ComponentPath);
		RecordObject->SetBoolField(TEXT("resolved"), Record.bResolved);
		RecordValues.Add(MakeShared<FJsonValueObject>(RecordObject));
	}

	RootObject->SetArrayField(TEXT("camera_mappings"), RecordValues);

	FString OutputJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutputJson);
	FJsonSerializer::Serialize(RootObject.ToSharedRef(), Writer);
	return OutputJson;
}

FString UMoviePipelineReplayMetadataOutput::BuildFrameEventsJson(const TArray<FInputFrame>& InEvents) const
{
	TArray<TSharedPtr<FJsonValue>> JsonEvents;
	JsonEvents.Reserve(InEvents.Num());
	for (const FInputFrame& Event : InEvents)
	{
		const TSharedPtr<FJsonObject> EventObject = MakeShared<FJsonObject>();
		EventObject->SetNumberField(TEXT("frame_index"), Event.FrameIndex);
		EventObject->SetNumberField(TEXT("time_seconds"), Event.TimeSeconds);
		EventObject->SetStringField(TEXT("action_name"), Event.ActionName);
		EventObject->SetStringField(TEXT("action_asset_path"), Event.ActionAssetPath);
		EventObject->SetNumberField(TEXT("trigger_event"), static_cast<int32>(Event.TriggerEvent));
		EventObject->SetNumberField(TEXT("value_type"), static_cast<int32>(Event.ValueType));
		EventObject->SetNumberField(TEXT("value_x"), Event.Value.X);
		EventObject->SetNumberField(TEXT("value_y"), Event.Value.Y);
		EventObject->SetNumberField(TEXT("value_z"), Event.Value.Z);
		EventObject->SetStringField(TEXT("key_names"), FString::Join(Event.KeyNames, TEXT("|")));
		EventObject->SetStringField(TEXT("context_paths"), FString::Join(Event.ContextAssetPaths, TEXT("|")));
		EventObject->SetStringField(TEXT("context_priorities"), JoinContextPriorityValues(Event.ContextPriorities));
		EventObject->SetBoolField(TEXT("apply_contexts_on_replay"), Event.bApplyContextsOnReplay);
		JsonEvents.Add(MakeShared<FJsonValueObject>(EventObject));
	}

	FString OutputJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutputJson);
	FJsonSerializer::Serialize(JsonEvents, Writer);
	return OutputJson;
}

FString UMoviePipelineReplayMetadataOutput::BuildPlayerTransformJson(const FReplayFrameMetadataRecord& InRecord) const
{
	const FVector Position = InRecord.PlayerTransform.GetLocation();
	const FRotator Rotation = InRecord.PlayerTransform.Rotator();
	const FVector Scale = InRecord.PlayerTransform.GetScale3D();
	const FQuat RotationQuat = InRecord.PlayerTransform.GetRotation();

	const TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();

	const TSharedPtr<FJsonObject> PositionObj = MakeShared<FJsonObject>();
	PositionObj->SetNumberField(TEXT("x"), Position.X);
	PositionObj->SetNumberField(TEXT("y"), Position.Y);
	PositionObj->SetNumberField(TEXT("z"), Position.Z);
	Root->SetObjectField(TEXT("position"), PositionObj);

	const TSharedPtr<FJsonObject> RotationObj = MakeShared<FJsonObject>();
	RotationObj->SetNumberField(TEXT("roll"), Rotation.Roll);
	RotationObj->SetNumberField(TEXT("pitch"), Rotation.Pitch);
	RotationObj->SetNumberField(TEXT("yaw"), Rotation.Yaw);
	Root->SetObjectField(TEXT("rotation"), RotationObj);

	const TSharedPtr<FJsonObject> RotationQuatObj = MakeShared<FJsonObject>();
	RotationQuatObj->SetNumberField(TEXT("x"), RotationQuat.X);
	RotationQuatObj->SetNumberField(TEXT("y"), RotationQuat.Y);
	RotationQuatObj->SetNumberField(TEXT("z"), RotationQuat.Z);
	RotationQuatObj->SetNumberField(TEXT("w"), RotationQuat.W);
	Root->SetObjectField(TEXT("rotation_quat"), RotationQuatObj);

	const TSharedPtr<FJsonObject> ScaleObj = MakeShared<FJsonObject>();
	ScaleObj->SetNumberField(TEXT("x"), Scale.X);
	ScaleObj->SetNumberField(TEXT("y"), Scale.Y);
	ScaleObj->SetNumberField(TEXT("z"), Scale.Z);
	Root->SetObjectField(TEXT("scale"), ScaleObj);

	FString OutputJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutputJson);
	FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
	return OutputJson;
}

FString UMoviePipelineReplayMetadataOutput::BuildCameraTransformsJson(const FReplayFrameMetadataRecord& InRecord) const
{
	TArray<TSharedPtr<FJsonValue>> CameraArray;
	CameraArray.Reserve(InRecord.CameraTransforms.Num());
	for (const FReplayCameraTransformRecord& CameraRecord : InRecord.CameraTransforms)
	{
		const FVector Position = CameraRecord.CameraTransform.GetLocation();
		const FRotator Rotation = CameraRecord.CameraTransform.Rotator();
		const FVector Scale = CameraRecord.CameraTransform.GetScale3D();
		const FQuat RotationQuat = CameraRecord.CameraTransform.GetRotation();

		const TSharedPtr<FJsonObject> CameraObject = MakeShared<FJsonObject>();
		CameraObject->SetStringField(TEXT("camera_name"), CameraRecord.CameraName);
		CameraObject->SetStringField(TEXT("owner_name"), CameraRecord.OwnerName);

		const TSharedPtr<FJsonObject> PositionObj = MakeShared<FJsonObject>();
		PositionObj->SetNumberField(TEXT("x"), Position.X);
		PositionObj->SetNumberField(TEXT("y"), Position.Y);
		PositionObj->SetNumberField(TEXT("z"), Position.Z);
		CameraObject->SetObjectField(TEXT("position"), PositionObj);

		const TSharedPtr<FJsonObject> RotationObj = MakeShared<FJsonObject>();
		RotationObj->SetNumberField(TEXT("roll"), Rotation.Roll);
		RotationObj->SetNumberField(TEXT("pitch"), Rotation.Pitch);
		RotationObj->SetNumberField(TEXT("yaw"), Rotation.Yaw);
		CameraObject->SetObjectField(TEXT("rotation"), RotationObj);

		const TSharedPtr<FJsonObject> RotationQuatObj = MakeShared<FJsonObject>();
		RotationQuatObj->SetNumberField(TEXT("x"), RotationQuat.X);
		RotationQuatObj->SetNumberField(TEXT("y"), RotationQuat.Y);
		RotationQuatObj->SetNumberField(TEXT("z"), RotationQuat.Z);
		RotationQuatObj->SetNumberField(TEXT("w"), RotationQuat.W);
		CameraObject->SetObjectField(TEXT("rotation_quat"), RotationQuatObj);

		const TSharedPtr<FJsonObject> ScaleObj = MakeShared<FJsonObject>();
		ScaleObj->SetNumberField(TEXT("x"), Scale.X);
		ScaleObj->SetNumberField(TEXT("y"), Scale.Y);
		ScaleObj->SetNumberField(TEXT("z"), Scale.Z);
		CameraObject->SetObjectField(TEXT("scale"), ScaleObj);

		CameraArray.Add(MakeShared<FJsonValueObject>(CameraObject));
	}

	FString OutputJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutputJson);
	FJsonSerializer::Serialize(CameraArray, Writer);
	return OutputJson;
}

FString UMoviePipelineReplayMetadataOutput::BuildPhysicsStateJson() const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return TEXT("{}");
	}

	for (TActorIterator<APhysicsSettingsController> It(World); It; ++It)
	{
		FString Json;
		if (FJsonObjectConverter::UStructToJsonObjectString(It->CurrentSettings, Json))
		{
			return Json;
		}

		break;
	}

	return TEXT("{}");
}

FString UMoviePipelineReplayMetadataOutput::BuildCaptureEnvironmentJson(const FReplayFrameMetadataRecord& InRecord) const
{
	const TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("captured_at_local"), FDateTime::Now().ToIso8601());
	Root->SetStringField(TEXT("captured_at_utc"), FDateTime::UtcNow().ToIso8601());
	Root->SetNumberField(TEXT("world_time_seconds"), GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0);
	Root->SetStringField(TEXT("map_name"), GetWorld() ? GetWorld()->GetMapName() : FString());
	Root->SetStringField(TEXT("replay_csv_path"), InRecord.ReplayCsvPath);
	Root->SetStringField(TEXT("replay_sequence_id"), InRecord.ReplaySequenceId);
	Root->SetBoolField(TEXT("has_terminal_marker"), InRecord.bHasReplayTerminalMarker);
	Root->SetNumberField(TEXT("replay_duration_seconds"), InRecord.ReplayDurationSeconds);
	Root->SetStringField(TEXT("player_transform"), BuildPlayerTransformJson(InRecord));
	Root->SetNumberField(TEXT("camera_count"), InRecord.CameraTransforms.Num());

	FString OutputJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutputJson);
	FJsonSerializer::Serialize(Root.ToSharedRef(), Writer);
	return OutputJson;
}

float UMoviePipelineReplayMetadataOutput::ResolveTerminalEventTimeSeconds(const FReplayFrameMetadataRecord& InRecord) const
{
	if (InRecord.ReplayDurationSeconds > KINDA_SMALL_NUMBER)
	{
		return InRecord.ReplayDurationSeconds;
	}

	float LastEventTimeSeconds = 0.0f;
	bool bFoundEventTime = false;
	for (const FInputFrame& Event : InRecord.FrameInputEvents)
	{
		LastEventTimeSeconds = FMath::Max(LastEventTimeSeconds, Event.TimeSeconds);
		bFoundEventTime = true;
	}

	return bFoundEventTime ? LastEventTimeSeconds : InRecord.RenderTimeSeconds;
}

void UMoviePipelineReplayMetadataOutput::TryAppendCaptureEndRow(UMoviePipeline* InPipeline)
{
	if (bHasWrittenCaptureEndRow || LastTimeCsvPath.IsEmpty())
	{
		return;
	}

	FReplayFrameMetadataRecord FinalRecord;
	if (!TryBuildCurrentFrameRecord(FinalRecord))
	{
		if (!bHasLastFrameRecord)
		{
			return;
		}

		FinalRecord = LastFrameRecord;
	}

	if (InPipeline)
	{
		const FMoviePipelineFrameOutputState& OutputState = InPipeline->GetOutputState();
		FinalRecord.RenderFrameNumber = OutputState.OutputFrameNumber;
		FinalRecord.ShotFrameNumber = OutputState.ShotOutputFrameNumber;
		FinalRecord.RenderTimeSeconds = ResolveRenderTimeSeconds(OutputState);
	}

	const FString CaptureEndRow = BuildCaptureEndCsvRow(FinalRecord, InputReplaySerialization::GetReplayEndStatusCompleted());
	if (!InitializedOutputFiles.Contains(LastTimeCsvPath))
	{
		FFileHelper::SaveStringToFile(
			BuildTimeCsvHeader() + CaptureEndRow,
			*LastTimeCsvPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		InitializedOutputFiles.Add(LastTimeCsvPath);
	}
	else
	{
		FFileHelper::SaveStringToFile(
			CaptureEndRow,
			*LastTimeCsvPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&IFileManager::Get(),
			FILEWRITE_Append);
	}

	bHasWrittenCaptureEndRow = true;
}

void UMoviePipelineReplayMetadataOutput::ResetState()
{
	PendingFrameRecords.Reset();
	InitializedOutputFiles.Reset();
	CollectedCameraNameMapRecords.Reset();
	CollectedCameraNameMapKeys.Reset();
	CachedCameraMapJsonPath.Reset();
	LastTimeCsvPath.Reset();
	LastFrameRecord = FReplayFrameMetadataRecord();
	LastCapturedOutputFrameNumber = INDEX_NONE;
	bHasLoggedFirstOutputPath = false;
	bHasWrittenCameraNameMap = false;
	bHasWrittenCaptureEndRow = false;
	bHasLastFrameRecord = false;
	NextTimeEventId = 0;
}
