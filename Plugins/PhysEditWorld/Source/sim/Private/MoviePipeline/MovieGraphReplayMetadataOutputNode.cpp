#include "MoviePipeline/MovieGraphReplayMetadataOutputNode.h"

#include "Camera/CameraComponent.h"
#include "Cameras/FactoryRenderCamera.h"
#include "Cameras/FactoryCameraRepairComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "HAL/FileManager.h"
#include "Input/FInputFrame.h"
#include "Input/InputReplaySerialization.h"
#include "Input/InputReplayerComponent.h"
#include "JsonObjectConverter.h"
#include "Kismet/GameplayStatics.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MovieSceneCommonHelpers.h"
#include "MoviePipeline/MovieGraphReplaySequenceSettingNode.h"
#include "MoviePipelineQueue.h"
#include "Physics/PhysicsSettingsController.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonSerializer.h"

namespace
{
FString JoinGraphContextPriorityValues(const TArray<int32>& InValues)
{
	TArray<FString> Tokens;
	Tokens.Reserve(InValues.Num());
	for (const int32 Value : InValues)
	{
		Tokens.Add(FString::FromInt(Value));
	}

	return FString::Join(Tokens, TEXT("|"));
}

FString BuildGraphCameraMapRecordKey(const FReplayCameraNameMapRecord& InRecord)
{
	return FString::Printf(
		TEXT("%d|%d|%s|%s"),
		InRecord.ShotIndex,
		InRecord.CameraIndex,
		*InRecord.BindingId,
		*InRecord.SequenceId);
}

void TrimGraphTrailingPeriods(FString& InOutPath)
{
	while (InOutPath.EndsWith(TEXT("."), ESearchCase::CaseSensitive))
	{
		InOutPath.LeftChopInline(1, EAllowShrinking::No);
	}
}

void NormalizeGraphResolvedExtension(FString& InOutPath, const TCHAR* InExtension)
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

void CollectGraphSceneCameraTransforms(UWorld* World, TArray<FReplayCameraTransformRecord>& OutCameraTransforms)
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
			const AFactoryRenderCamera* SemanticProxy = Cast<AFactoryRenderCamera>(Actor);
			CameraRecord.CameraName = SemanticProxy ? SemanticProxy->LogicalCameraName.ToString() : CameraComponent->GetName();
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

FString StripTrailingInstanceSuffix(const FString& InName)
{
	int32 SuffixStart = INDEX_NONE;
	if (InName.FindLastChar(TEXT('('), SuffixStart) && InName.EndsWith(TEXT(")")))
	{
		const FString MaybeIndex = InName.Mid(SuffixStart + 1, InName.Len() - SuffixStart - 2);
		if (MaybeIndex.IsNumeric())
		{
			return InName.Left(SuffixStart);
		}
	}

	return InName;
}

bool GraphCameraNamesMatch(const FString& Left, const FString& Right)
{
	if (Left.IsEmpty() || Right.IsEmpty())
	{
		return false;
	}

	const FString NormalizedLeft = StripTrailingInstanceSuffix(Left);
	const FString NormalizedRight = StripTrailingInstanceSuffix(Right);
	return NormalizedLeft.Equals(NormalizedRight, ESearchCase::IgnoreCase);
}

bool IsUsableGraphCameraComponent(const UCameraComponent* CameraComponent)
{
	return IsValid(CameraComponent) && CameraComponent->IsRegistered() && !CameraComponent->IsEditorOnly();
}

UCameraComponent* TryResolveGraphCameraComponentFromActor(
	AActor* Actor,
	const FString& PreferredCameraName,
	const bool bAllowAmbiguousFallback)
{
	if (!IsValid(Actor))
	{
		return nullptr;
	}

	TArray<UCameraComponent*> CandidateComponents;
	TInlineComponentArray<UCameraComponent*> CameraComponents(Actor);
	for (UCameraComponent* CameraComponent : CameraComponents)
	{
		if (!IsUsableGraphCameraComponent(CameraComponent))
		{
			continue;
		}

		if (GraphCameraNamesMatch(CameraComponent->GetName(), PreferredCameraName))
		{
			return CameraComponent;
		}

		CandidateComponents.Add(CameraComponent);
	}

	if (CandidateComponents.Num() == 1)
	{
		return CandidateComponents[0];
	}

	if (!bAllowAmbiguousFallback)
	{
		return nullptr;
	}

	for (UCameraComponent* CameraComponent : CandidateComponents)
	{
		if (CameraComponent->IsActive())
		{
			return CameraComponent;
		}
	}

	return CandidateComponents.Num() > 0 ? CandidateComponents[0] : nullptr;
}

UCameraComponent* TryResolveGraphCameraComponentFromRuntimeObject(
	UObject* RuntimeObject,
	const FString& PreferredCameraName,
	const bool bAllowAmbiguousActorFallback)
{
	if (!IsValid(RuntimeObject))
	{
		return nullptr;
	}

	if (UCameraComponent* CameraComponent = Cast<UCameraComponent>(RuntimeObject))
	{
		return IsUsableGraphCameraComponent(CameraComponent) ? CameraComponent : nullptr;
	}

	if (AActor* Actor = Cast<AActor>(RuntimeObject))
	{
		return TryResolveGraphCameraComponentFromActor(Actor, PreferredCameraName, bAllowAmbiguousActorFallback);
	}

	UCameraComponent* CameraComponent = MovieSceneHelpers::CameraComponentFromRuntimeObject(RuntimeObject);
	return IsUsableGraphCameraComponent(CameraComponent) ? CameraComponent : nullptr;
}

UCameraComponent* TryResolveGraphCameraComponentFromBinding(
	UWorld* World,
	const FMoviePipelineSidecarCamera& SidecarCamera,
	const FString& MrqCameraName)
{
	if (!World || !SidecarCamera.BindingId.IsValid())
	{
		return nullptr;
	}

	const FString PreferredCameraName = !MrqCameraName.IsEmpty() ? MrqCameraName : SidecarCamera.Name;

	for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
	{
		ALevelSequenceActor* LevelSequenceActor = *It;
		if (!IsValid(LevelSequenceActor) || !LevelSequenceActor->GetSequencePlayer())
		{
			continue;
		}

		TArrayView<TWeakObjectPtr<UObject>> BoundObjects = LevelSequenceActor->GetSequencePlayer()->FindBoundObjects(
			SidecarCamera.BindingId,
			SidecarCamera.SequenceId);

		for (TWeakObjectPtr<UObject> BoundObject : BoundObjects)
		{
			if (UCameraComponent* CameraComponent = TryResolveGraphCameraComponentFromRuntimeObject(
				BoundObject.Get(),
				PreferredCameraName,
				false))
			{
				return CameraComponent;
			}
		}

		for (TWeakObjectPtr<UObject> BoundObject : BoundObjects)
		{
			if (UCameraComponent* CameraComponent = TryResolveGraphCameraComponentFromRuntimeObject(
				BoundObject.Get(),
				PreferredCameraName,
				true))
			{
				return CameraComponent;
			}
		}
	}

	return nullptr;
}

UCameraComponent* TryResolveGraphCameraComponentFromWorld(
	UWorld* World,
	const UMoviePipelineExecutorShot* Shot,
	const FString& MrqCameraName,
	const int32 CameraIndex)
{
	if (!World || !Shot)
	{
		return nullptr;
	}

	const FString NormalizedMrqName = StripTrailingInstanceSuffix(MrqCameraName);
	TArray<UCameraComponent*> CandidateComponents;

	for (TActorIterator<AActor> It(World); It; ++It)
	{
		AActor* Actor = *It;
		if (!IsValid(Actor))
		{
			continue;
		}

		const FString ActorName = Actor->GetName();
		const FString ActorLabel = Actor->GetActorNameOrLabel();
		const bool bActorMatches =
			(!Shot->InnerName.IsEmpty() && (ActorName == Shot->InnerName || ActorLabel == Shot->InnerName)) ||
			(!Shot->OuterName.IsEmpty() && Shot->OuterName != TEXT("no shot") && (ActorName == Shot->OuterName || ActorLabel == Shot->OuterName)) ||
			(!NormalizedMrqName.IsEmpty() && (ActorName == NormalizedMrqName || ActorLabel == NormalizedMrqName));

		if (!bActorMatches)
		{
			continue;
		}

		if (UCameraComponent* CameraComponent = TryResolveGraphCameraComponentFromActor(Actor, MrqCameraName, false))
		{
			return CameraComponent;
		}

		TInlineComponentArray<UCameraComponent*> CameraComponents(Actor);
		for (UCameraComponent* CameraComponent : CameraComponents)
		{
			if (IsUsableGraphCameraComponent(CameraComponent))
			{
				CandidateComponents.Add(CameraComponent);
			}
		}
	}

	if (CandidateComponents.Num() == 1)
	{
		return CandidateComponents[0];
	}

	for (UCameraComponent* CameraComponent : CandidateComponents)
	{
		if (CameraComponent->IsActive())
		{
			return CameraComponent;
		}
	}

	return CandidateComponents.IsValidIndex(CameraIndex) ? CandidateComponents[CameraIndex] : nullptr;
}
}

void UMovieGraphReplayMetadataOutputNode::OnReceiveImageDataImpl(
	UMovieGraphPipeline* InPipeline,
	UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData,
	const TSet<FMovieGraphRenderDataIdentifier>& InMask)
{
	if (!InPipeline || !InRawFrameData || !InRawFrameData->EvaluatedConfig)
	{
		return;
	}

	++ReceivedImageCallbackCount;

	if (!bStateInitialized)
	{
		ResetState();
		bStateInitialized = true;
	}

	const UE::MovieGraph::FMovieGraphSampleState* SampleState = nullptr;
	FMovieGraphRenderDataIdentifier RepresentativeRenderId;

	for (const FMovieGraphPassData& PassData : InRawFrameData->ImageOutputData)
	{
		if (!InMask.IsEmpty() && !InMask.Contains(PassData.Key))
		{
			continue;
		}

		if (!PassData.Value.IsValid())
		{
			continue;
		}

		SampleState = PassData.Value->GetPayload<UE::MovieGraph::FMovieGraphSampleState>();
		if (SampleState)
		{
			RepresentativeRenderId = PassData.Key;
			break;
		}
	}

	if (!SampleState)
	{
		if (!bHasLoggedMissingSampleState)
		{
			UE_LOG(LogTemp, Warning,
				TEXT("ReplayMetadata(Graph): image callback had no sample payload. MaskSize=%d ImageOutputs=%d. This usually means the metadata node is on a branch without an upstream render pass/image output."),
				InMask.Num(),
				InRawFrameData->ImageOutputData.Num());
			bHasLoggedMissingSampleState = true;
		}
		return;
	}

	++ReceivedSampleStateCount;

	CollectCameraNameMapRecord(InPipeline, InRawFrameData->EvaluatedConfig.Get(), *SampleState, RepresentativeRenderId);

	FReplayFrameMetadataRecord Record;
	if (!TryBuildFrameRecord(InPipeline, InRawFrameData->EvaluatedConfig.Get(), *SampleState, Record))
	{
		return;
	}

	WriteRecords(InPipeline, InRawFrameData->EvaluatedConfig.Get(), *SampleState, RepresentativeRenderId, Record);
}

void UMovieGraphReplayMetadataOutputNode::OnAllFramesSubmittedImpl(
	UMovieGraphPipeline* InPipeline,
	TObjectPtr<UMovieGraphEvaluatedConfig>& InPrimaryJobEvaluatedGraph)
{
	if (ReceivedImageCallbackCount == 0)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("ReplayMetadata(Graph): node never received any image callbacks, so no metadata files were written. The graph branch likely has no upstream render pass."));
	}
	else if (ReceivedSampleStateCount == 0)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("ReplayMetadata(Graph): node received %d image callbacks but no sample payloads, so no metadata files were written."),
			ReceivedImageCallbackCount);
	}
	else if (InitializedOutputFiles.IsEmpty())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("ReplayMetadata(Graph): node received %d sample-bearing callbacks but wrote no files. Check output path resolution and branch tokens."),
			ReceivedSampleStateCount);
	}

	TryAppendCaptureEndRow(InPipeline);
	TryFlushCameraNameMap(InPipeline);
	ResetState();
}

#if WITH_EDITOR
FText UMovieGraphReplayMetadataOutputNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("MovieGraphReplayMetadataOutputNode", "NodeTitle", "Replay Metadata CSV");
}

FText UMovieGraphReplayMetadataOutputNode::GetKeywords() const
{
	return NSLOCTEXT("MovieGraphReplayMetadataOutputNode", "Keywords", "replay metadata csv time input physics camera");
}

FLinearColor UMovieGraphReplayMetadataOutputNode::GetNodeTitleColor() const
{
	return FLinearColor(0.18f, 0.48f, 0.30f);
}
#endif

bool UMovieGraphReplayMetadataOutputNode::TryBuildFrameRecord(
	const UMovieGraphPipeline* InPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
	FReplayFrameMetadataRecord& OutRecord) const
{
	const UWorld* World = InPipeline ? InPipeline->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}

	OutRecord.RenderFrameNumber = InSampleState.TraversalContext.Time.OutputFrameNumber;
	OutRecord.ShotFrameNumber = InSampleState.TraversalContext.Time.ShotOutputFrameNumber;
	OutRecord.RenderTimeSeconds = ResolveRenderTimeSeconds(InEvaluatedConfig, InSampleState);
	OutRecord.ReplayCsvPath = ResolveReplayCsvPathForMetadata(InPipeline, InEvaluatedConfig);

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

	CollectGraphSceneCameraTransforms(const_cast<UWorld*>(World), OutRecord.CameraTransforms);
	OutRecord.PhysicsStateJson = BuildPhysicsStateJson(World);

	return true;
}

bool UMovieGraphReplayMetadataOutputNode::TryResolveOutputPaths(
	const UMovieGraphPipeline* InPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
	const FMovieGraphRenderDataIdentifier& InRenderId,
	FString& OutFrameCsvPath,
	FString& OutTimeCsvPath) const
{
	OutFrameCsvPath = ResolveOutputPath(InPipeline, InEvaluatedConfig, InSampleState, InRenderId, FrameFileNameFormat, TEXT("csv"));
	OutTimeCsvPath = ResolveOutputPath(InPipeline, InEvaluatedConfig, InSampleState, InRenderId, TimeFileNameFormat, TEXT("csv"));
	return !OutFrameCsvPath.IsEmpty() && !OutTimeCsvPath.IsEmpty();
}

bool UMovieGraphReplayMetadataOutputNode::TryResolveCameraMapJsonPath(
	const UMovieGraphPipeline* InPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
	const FMovieGraphRenderDataIdentifier& InRenderId,
	FString& OutCameraMapJsonPath) const
{
	OutCameraMapJsonPath = ResolveOutputPath(InPipeline, InEvaluatedConfig, InSampleState, InRenderId, CameraMapFileNameFormat, TEXT("json"));
	return !OutCameraMapJsonPath.IsEmpty();
}

void UMovieGraphReplayMetadataOutputNode::CollectCameraNameMapRecord(
	const UMovieGraphPipeline* InPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
	const FMovieGraphRenderDataIdentifier& InRenderId) const
{
	if (!InPipeline || bHasWrittenCameraNameMap)
	{
		return;
	}

	const TArray<TObjectPtr<UMoviePipelineExecutorShot>>& Shots = InPipeline->GetActiveShotList();
	const int32 ShotIndex = InSampleState.TraversalContext.ShotIndex;
	if (!Shots.IsValidIndex(ShotIndex) || !Shots[ShotIndex])
	{
		return;
	}

	const UMoviePipelineExecutorShot* Shot = Shots[ShotIndex];
	if (Shot->SidecarCameras.IsEmpty())
	{
		UE_LOG(LogTemp, Warning,
			TEXT("ReplayMetadata(Graph): shot %d has no sidecar cameras. Camera mapping cannot be resolved for Outer=%s Inner=%s."),
			ShotIndex,
			*Shot->OuterName,
			*Shot->InnerName);
		return;
	}

	if (CachedCameraMapJsonPath.IsEmpty())
	{
		TryResolveCameraMapJsonPath(InPipeline, InEvaluatedConfig, InSampleState, InRenderId, CachedCameraMapJsonPath);
	}

	for (int32 CameraIndex = 0; CameraIndex < Shot->SidecarCameras.Num(); ++CameraIndex)
	{
		const FMoviePipelineSidecarCamera& SidecarCamera = Shot->SidecarCameras[CameraIndex];

		FReplayCameraNameMapRecord Record;
		Record.ShotIndex = ShotIndex;
		Record.MrqCameraName = Shot->GetCameraName(CameraIndex);
		Record.OuterName = Shot->OuterName;
		Record.InnerName = Shot->InnerName;
		Record.CameraIndex = CameraIndex;
		Record.BindingId = SidecarCamera.BindingId.ToString(EGuidFormats::DigitsWithHyphensInBraces);
		Record.SequenceId = LexToString(SidecarCamera.SequenceId);

		UCameraComponent* CameraComponent = TryResolveGraphCameraComponentFromBinding(
			InPipeline->GetWorld(),
			SidecarCamera,
			Record.MrqCameraName);
		if (!CameraComponent)
		{
			CameraComponent = TryResolveGraphCameraComponentFromWorld(
				InPipeline->GetWorld(),
				Shot,
				Record.MrqCameraName,
				CameraIndex);
		}
		if (CameraComponent)
		{
			AActor* OwnerActor = CameraComponent->GetOwner();
			Record.OwnerName = OwnerActor ? OwnerActor->GetActorNameOrLabel() : FString();
			Record.CameraComponentName = CameraComponent->GetName();
			Record.ComponentPath = CameraComponent->GetPathName();
			Record.bResolved = true;
		}
		else
		{
			UE_LOG(LogTemp, Warning,
				TEXT("ReplayMetadata(Graph): failed to resolve sidecar camera component for shot=%d camera=%d mrq_name=%s binding=%s sequence=%s"),
				ShotIndex,
				CameraIndex,
				*Record.MrqCameraName,
				*Record.BindingId,
				*Record.SequenceId);
		}

		const FString RecordKey = BuildGraphCameraMapRecordKey(Record);
		if (!CollectedCameraNameMapKeys.Contains(RecordKey))
		{
			CollectedCameraNameMapKeys.Add(RecordKey);
			CollectedCameraNameMapRecords.Add(MoveTemp(Record));
		}
	}
}

bool UMovieGraphReplayMetadataOutputNode::TryFlushCameraNameMap(const UMovieGraphPipeline* InPipeline) const
{
	if (!InPipeline || bHasWrittenCameraNameMap)
	{
		return bHasWrittenCameraNameMap;
	}

	if (CollectedCameraNameMapRecords.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("ReplayMetadata(Graph): no camera mappings were collected."));
		return false;
	}

	if (CachedCameraMapJsonPath.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("ReplayMetadata(Graph): failed to resolve camera map output path."));
		return false;
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(CachedCameraMapJsonPath), true);
	const FString JsonText = BuildCameraMapJson(CollectedCameraNameMapRecords, InPipeline);
	if (!FFileHelper::SaveStringToFile(JsonText, *CachedCameraMapJsonPath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
	{
		UE_LOG(LogTemp, Warning, TEXT("ReplayMetadata(Graph): failed to write camera name map json to %s"), *CachedCameraMapJsonPath);
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("ReplayMetadata(Graph): wrote %d camera mapping entries to %s"),
		CollectedCameraNameMapRecords.Num(),
		*CachedCameraMapJsonPath);
	bHasWrittenCameraNameMap = true;
	return true;
}

void UMovieGraphReplayMetadataOutputNode::WriteRecords(
	const UMovieGraphPipeline* InPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
	const FMovieGraphRenderDataIdentifier& InRenderId,
	const FReplayFrameMetadataRecord& InRecord) const
{
	FString FrameCsvPath;
	FString TimeCsvPath;
	if (!TryResolveOutputPaths(InPipeline, InEvaluatedConfig, InSampleState, InRenderId, FrameCsvPath, TimeCsvPath))
	{
		return;
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(FrameCsvPath), true);
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(TimeCsvPath), true);

	if (!bHasLoggedFirstOutputPath)
	{
		UE_LOG(LogTemp, Log, TEXT("ReplayMetadata(Graph): writing frame metadata to %s"), *FrameCsvPath);
		UE_LOG(LogTemp, Log, TEXT("ReplayMetadata(Graph): writing time metadata to %s"), *TimeCsvPath);
		bHasLoggedFirstOutputPath = true;
	}

	const FString FrameRow = BuildFrameCsvRow(InRecord);
	const FString TimeRows = BuildTimeCsvRows(InRecord);
	// Additive sidecar: keep the old meta_frame/meta_time CSV contract unchanged.
	// Sample adaptation state in the same callback as this output-frame record.
	if (UWorld* World = InPipeline ? InPipeline->GetWorld() : nullptr)
	{
		for (TActorIterator<ACharacter> It(World); It; ++It)
		{
			const UFactoryCameraRepairComponent* Repair = It->FindComponentByClass<UFactoryCameraRepairComponent>();
			if (!Repair || !It->FindComponentByClass<UInputReplayerComponent>()) continue;
			auto Quality = Repair->BuildAdaptationMetadata();
			Quality->SetNumberField(TEXT("render_frame"), InRecord.RenderFrameNumber);
			Quality->SetNumberField(TEXT("render_time_seconds"), InRecord.RenderTimeSeconds);
			FString Json;
			const auto Writer = TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Json);
			FJsonSerializer::Serialize(Quality.ToSharedRef(), Writer);
			const FString QualityPath = FPaths::Combine(FPaths::GetPath(FrameCsvPath), TEXT("camera_adaptation.jsonl"));
			const bool bAppend = InitializedOutputFiles.Contains(QualityPath);
			if (FFileHelper::SaveStringToFile(Json + TEXT("\n"), *QualityPath,
				FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), bAppend ? FILEWRITE_Append : 0))
				InitializedOutputFiles.Add(QualityPath);
			else UE_LOG(LogTemp, Warning, TEXT("FactoryCameraAdaptation: diagnostic sidecar write failed"));
			break;
		}
	}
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

float UMovieGraphReplayMetadataOutputNode::ResolveRenderTimeSeconds(
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState) const
{
	const bool bIncludeCDOs = true;
	UMovieGraphGlobalOutputSettingNode* OutputSettingNode = InEvaluatedConfig
		? InEvaluatedConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphNode::GlobalsPinName, bIncludeCDOs)
		: nullptr;

	const FFrameRate OutputFrameRate = UMovieGraphBlueprintLibrary::GetEffectiveFrameRate(OutputSettingNode, FFrameRate(24, 1));
	const double FramesPerSecond = OutputFrameRate.AsDecimal();

	return FramesPerSecond > KINDA_SMALL_NUMBER
		? static_cast<float>(InSampleState.TraversalContext.Time.OutputFrameNumber / FramesPerSecond)
		: 0.0f;
}

FString UMovieGraphReplayMetadataOutputNode::ResolveReplayCsvPathForMetadata(const UMovieGraphPipeline* InPipeline, const UMovieGraphEvaluatedConfig* InEvaluatedConfig) const
{
	if (InEvaluatedConfig)
	{
		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = true;
		if (const UMovieGraphReplaySequenceSettingNode* ReplayNode =
			InEvaluatedConfig->GetSettingForBranch<UMovieGraphReplaySequenceSettingNode>(UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch))
		{
			return ReplayNode->GetReplayCsvPathForMetadata();
		}
	}

	return FString();
}

FString UMovieGraphReplayMetadataOutputNode::ResolveOutputPath(
	const UMovieGraphPipeline* InPipeline,
	const UMovieGraphEvaluatedConfig* InEvaluatedConfig,
	const UE::MovieGraph::FMovieGraphSampleState& InSampleState,
	const FMovieGraphRenderDataIdentifier& InRenderId,
	const FString& InPathFormat,
	const TCHAR* InExtension) const
{
	if (!InPipeline || !InEvaluatedConfig)
	{
		return FString();
	}

	const bool bIncludeCDOs = true;
	UMovieGraphGlobalOutputSettingNode* OutputSettingNode =
		InEvaluatedConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(UMovieGraphNode::GlobalsPinName, bIncludeCDOs);

	FString PathFormat = InPathFormat;
	if (OutputSettingNode)
	{
		PathFormat = OutputSettingNode->OutputDirectory.Path / PathFormat;
	}

	const TMap<FString, FString> AdditionalFormatArgs = { { TEXT("ext"), InExtension } };
	FMovieGraphFilenameResolveParams Params = FMovieGraphFilenameResolveParams::MakeResolveParams(
		InRenderId,
		InPipeline,
		const_cast<UMovieGraphEvaluatedConfig*>(InEvaluatedConfig),
		InSampleState.TraversalContext,
		AdditionalFormatArgs);
	Params.FileMetadata.Add(TEXT("ext"), InExtension);

	FMovieGraphResolveArgs ResolvedArgs;
	FString ResolvedPath = UMovieGraphBlueprintLibrary::ResolveFilenameFormatArguments(PathFormat, Params, ResolvedArgs);
	ResolvedPath.ReplaceInline(TEXT("{ext}"), TEXT(""));
	ResolvedPath.ReplaceInline(TEXT(".."), TEXT("."));
	TrimGraphTrailingPeriods(ResolvedPath);
	NormalizeGraphResolvedExtension(ResolvedPath, InExtension);

	return ResolvedPath;
}

FString UMovieGraphReplayMetadataOutputNode::EscapeCsvField(const FString& InValue) const
{
	FString Escaped = InValue;
	Escaped.ReplaceInline(TEXT("\""), TEXT("\"\""));
	if (Escaped.Contains(TEXT(",")) || Escaped.Contains(TEXT("\"")) || Escaped.Contains(TEXT("\n")))
	{
		return FString::Printf(TEXT("\"%s\""), *Escaped);
	}

	return Escaped;
}

FString UMovieGraphReplayMetadataOutputNode::BuildFrameCsvHeader() const
{
	return TEXT("render_frame,shot_frame,render_time_seconds,replay_csv_path,frame_event_count,frame_events_json,player_transform,camera_transforms_json,physics_state_json\n");
}

FString UMovieGraphReplayMetadataOutputNode::BuildFrameCsvRow(const FReplayFrameMetadataRecord& InRecord) const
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

FString UMovieGraphReplayMetadataOutputNode::BuildTimeCsvHeader() const
{
	return TEXT("event_id,render_frame,render_time_seconds,input_action,input_type,input_value_x,input_value_y,input_value_z,physics_state_json,event_kind,event_status,event_time_seconds,event_environment_json\n");
}

FString UMovieGraphReplayMetadataOutputNode::BuildTimeCsvRows(const FReplayFrameMetadataRecord& InRecord) const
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

FString UMovieGraphReplayMetadataOutputNode::BuildCaptureEndCsvRow(const FReplayFrameMetadataRecord& InRecord, const UWorld* InWorld, const FString& InStatus) const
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
		*EscapeCsvField(BuildCaptureEnvironmentJson(InRecord, InWorld)));
}

FString UMovieGraphReplayMetadataOutputNode::BuildCameraMapJson(
	const TArray<FReplayCameraNameMapRecord>& InRecords,
	const UMovieGraphPipeline* InPipeline) const
{
	const TSharedPtr<FJsonObject> RootObject = MakeShared<FJsonObject>();
	const FString JobName = InPipeline && InPipeline->GetCurrentJob() ? InPipeline->GetCurrentJob()->JobName : FString();
	const FString LevelName = (InPipeline && InPipeline->GetCurrentJob())
		? InPipeline->GetCurrentJob()->Sequence.GetAssetName()
		: FString();
	RootObject->SetStringField(TEXT("generated_at_utc"), FDateTime::UtcNow().ToIso8601());
	RootObject->SetStringField(TEXT("job_name"), JobName);
	RootObject->SetStringField(TEXT("level_name"), LevelName);
	RootObject->SetStringField(TEXT("camera_adaptation_policy"), TEXT("best_effort_v1"));
	RootObject->SetBoolField(TEXT("camera_quality_rejection_enabled"), false);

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
		if (const UCameraComponent* Component = FindObject<UCameraComponent>(nullptr, *Record.ComponentPath))
		{
			if (const AFactoryRenderCamera* Proxy = Cast<AFactoryRenderCamera>(Component->GetOwner()))
			{
				RecordObject->SetStringField(TEXT("logical_camera_name"), Proxy->LogicalCameraName.ToString());
				RecordObject->SetBoolField(TEXT("runtime_sequencer_proxy"), Proxy->ActorHasTag(TEXT("SequencerActor")));
				RecordObject->SetNumberField(TEXT("field_of_view"), Component->FieldOfView);
				RecordObject->SetNumberField(TEXT("aspect_ratio"), Component->AspectRatio);
				if (const UCameraComponent* Source = Cast<UCameraComponent>(Proxy->GetRootComponent()->GetAttachParent()))
				{
					RecordObject->SetStringField(TEXT("source_camera_name"), Source->GetName());
					RecordObject->SetStringField(TEXT("source_owner_name"), Source->GetOwner()->GetActorNameOrLabel());
					RecordObject->SetNumberField(TEXT("source_field_of_view"), Source->FieldOfView);
					RecordObject->SetNumberField(TEXT("source_aspect_ratio"), Source->AspectRatio);
				}
			}
		}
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

FString UMovieGraphReplayMetadataOutputNode::BuildFrameEventsJson(const TArray<FInputFrame>& InEvents) const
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
		EventObject->SetStringField(TEXT("context_priorities"), JoinGraphContextPriorityValues(Event.ContextPriorities));
		EventObject->SetBoolField(TEXT("apply_contexts_on_replay"), Event.bApplyContextsOnReplay);
		JsonEvents.Add(MakeShared<FJsonValueObject>(EventObject));
	}

	FString OutputJson;
	const TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&OutputJson);
	FJsonSerializer::Serialize(JsonEvents, Writer);
	return OutputJson;
}

FString UMovieGraphReplayMetadataOutputNode::BuildPlayerTransformJson(const FReplayFrameMetadataRecord& InRecord) const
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

FString UMovieGraphReplayMetadataOutputNode::BuildCameraTransformsJson(const FReplayFrameMetadataRecord& InRecord) const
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

FString UMovieGraphReplayMetadataOutputNode::BuildPhysicsStateJson(const UWorld* InWorld) const
{
	if (!InWorld)
	{
		return TEXT("{}");
	}

	for (TActorIterator<APhysicsSettingsController> It(InWorld); It; ++It)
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

FString UMovieGraphReplayMetadataOutputNode::BuildCaptureEnvironmentJson(const FReplayFrameMetadataRecord& InRecord, const UWorld* InWorld) const
{
	const TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("captured_at_local"), FDateTime::Now().ToIso8601());
	Root->SetStringField(TEXT("captured_at_utc"), FDateTime::UtcNow().ToIso8601());
	Root->SetNumberField(TEXT("world_time_seconds"), InWorld ? InWorld->GetTimeSeconds() : 0.0);
	Root->SetStringField(TEXT("map_name"), InWorld ? InWorld->GetMapName() : FString());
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

float UMovieGraphReplayMetadataOutputNode::ResolveTerminalEventTimeSeconds(const FReplayFrameMetadataRecord& InRecord) const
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

void UMovieGraphReplayMetadataOutputNode::TryAppendCaptureEndRow(const UMovieGraphPipeline* InPipeline) const
{
	if (bHasWrittenCaptureEndRow || LastTimeCsvPath.IsEmpty() || !bHasLastFrameRecord)
	{
		return;
	}

	const FString CaptureEndRow = BuildCaptureEndCsvRow(
		LastFrameRecord,
		InPipeline ? InPipeline->GetWorld() : nullptr,
		InputReplaySerialization::GetReplayEndStatusCompleted());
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

void UMovieGraphReplayMetadataOutputNode::ResetState() const
{
	InitializedOutputFiles.Reset();
	CollectedCameraNameMapRecords.Reset();
	CollectedCameraNameMapKeys.Reset();
	CachedCameraMapJsonPath.Reset();
	LastTimeCsvPath.Reset();
	LastFrameRecord = FReplayFrameMetadataRecord();
	ReceivedImageCallbackCount = 0;
	ReceivedSampleStateCount = 0;
	bHasLoggedFirstOutputPath = false;
	bHasLoggedMissingSampleState = false;
	bHasWrittenCameraNameMap = false;
	bHasWrittenCaptureEndRow = false;
	bStateInitialized = false;
	bHasLastFrameRecord = false;
	NextTimeEventId = 0;
}
