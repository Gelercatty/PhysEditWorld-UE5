#include "MoviePipeline/MovieGraphReplaySequenceSettingNode.h"

#include "EdGraph/EdGraphNode.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphValueContainer.h"
#include "Input/InputReplaySerialization.h"
#include "Misc/DefaultValueHelper.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Paths/FactoryPathUtils.h"
#include "UObject/UnrealType.h"

const FName UMovieGraphReplaySequenceSettingNode::ReplayDurationSecondsPinName(TEXT("ReplayDurationSeconds"));

UMovieGraphReplaySequenceSettingNode::UMovieGraphReplaySequenceSettingNode()
{
	SyncOverrideFlags();
}

FString UMovieGraphReplaySequenceSettingNode::ResolveReplayCsvPath() const
{
	return ResolveReplayCsvPathInternal(nullptr);
}

FString UMovieGraphReplaySequenceSettingNode::ResolveReplayCsvPathInternal(const FMovieGraphTraversalContext* InContext) const
{
	FString EffectiveReplayCsvPath = ReplayCsvPath;
	FString ResolvedInputValue;
	if (ResolveConnectedInputValue(GET_MEMBER_NAME_CHECKED(UMovieGraphReplaySequenceSettingNode, ReplayCsvPath), InContext, ResolvedInputValue))
	{
		TObjectPtr<UMovieGraphValueContainer> ValueContainer = NewObject<UMovieGraphValueContainer>();
		ValueContainer->SetValueType(EMovieGraphValueType::String);
		if (ValueContainer->SetValueSerializedString(ResolvedInputValue))
		{
			FString ParsedReplayCsvPath;
			if (ValueContainer->GetValueString(ParsedReplayCsvPath) && !ParsedReplayCsvPath.IsEmpty())
			{
				EffectiveReplayCsvPath = ParsedReplayCsvPath;
			}
		}
	}

	const FString NormalizedPath = FFactoryPathUtils::NormalizeReplayCsvPath(EffectiveReplayCsvPath);
	if (NormalizedPath.IsEmpty())
	{
		return FString();
	}

	if (FPaths::FileExists(NormalizedPath))
	{
		return FPaths::ConvertRelativePathToFull(NormalizedPath);
	}

	const FString CandidatePath = FFactoryPathUtils::ResolveReplayCsvPath(NormalizedPath);
	if (FPaths::FileExists(CandidatePath))
	{
		return CandidatePath;
	}

	return CandidatePath;
}

FString UMovieGraphReplaySequenceSettingNode::GetReplayCsvPathForMetadata() const
{
	return FFactoryPathUtils::NormalizeReplayCsvPath(ReplayCsvPath);
}

float UMovieGraphReplaySequenceSettingNode::ResolveReplayDurationSeconds() const
{
	return ResolveReplayDurationSecondsInternal(nullptr);
}

TArray<FMovieGraphPinProperties> UMovieGraphReplaySequenceSettingNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties = Super::GetOutputPinProperties();
	Properties.Add(FMovieGraphPinProperties(ReplayDurationSecondsPinName, EMovieGraphValueType::Float, nullptr, false));
	return Properties;
}

FString UMovieGraphReplaySequenceSettingNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const
{
	if (InPinName == ReplayDurationSecondsPinName)
	{
		return FString::SanitizeFloat(ResolveReplayDurationSecondsInternal(InContext));
	}

	return Super::GetResolvedValueForOutputPin(InPinName, InContext);
}

bool UMovieGraphReplaySequenceSettingNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const
{
	if (InPinName == ReplayDurationSecondsPinName)
	{
		OutValueContainer = NewObject<UMovieGraphValueContainer>();
		OutValueContainer->SetValueType(EMovieGraphValueType::Float);
		return OutValueContainer->SetValueFloat(ResolveReplayDurationSecondsInternal(InContext));
	}

	return Super::GetResolvedValueForOutputPin(InPinName, InContext, OutValueContainer);
}

void UMovieGraphReplaySequenceSettingNode::PostLoad()
{
	Super::PostLoad();
	SyncOverrideFlags();
	RefreshPins();
}

void UMovieGraphReplaySequenceSettingNode::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	SyncOverrideFlags();
	RefreshPins();
}

#if WITH_EDITOR
void UMovieGraphReplaySequenceSettingNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	SyncOverrideFlags();
	RefreshPins();
}

void UMovieGraphReplaySequenceSettingNode::PostEditImport()
{
	Super::PostEditImport();
	SyncOverrideFlags();
	RefreshPins();
}
#endif

void UMovieGraphReplaySequenceSettingNode::RefreshPins()
{
	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		return;
	}

	UpdatePins();

#if WITH_EDITOR
	if (GraphNode)
	{
		GraphNode->ReconstructNode();
	}
#endif
}

void UMovieGraphReplaySequenceSettingNode::SyncOverrideFlags()
{
	// These settings are authored as explicit graph settings, so they should always flatten
	// with their current values instead of falling back to the class defaults.
	bOverride_ReplayCsvPath = true;
	bOverride_DurationSource = true;
	bOverride_ExplicitDurationSeconds = true;
}

bool UMovieGraphReplaySequenceSettingNode::ResolveConnectedInputValue(const FName& InPinName, const FMovieGraphTraversalContext* InContext, FString& OutResolvedValue) const
{
	if (!InContext)
	{
		return false;
	}

	UMovieGraphPin* InputPin = GetInputPin(InPinName, EMovieGraphPinQueryRequirement::BuiltIn);
	if (!InputPin)
	{
		return false;
	}

	FMovieGraphEvaluationContext EvaluationContext;
	EvaluationContext.UserContext = *InContext;
	EvaluationContext.PinBeingFollowed = InputPin;

	TArray<UMovieGraphPin*> ConnectionPath;
	TArray<UMovieGraphPin*> ConnectedValuePins = InputPin->Node->EvaluatePinsToFollow(EvaluationContext);
	while (!ConnectedValuePins.IsEmpty())
	{
		UMovieGraphPin* ConnectedValuePin = ConnectedValuePins[0];
		if (!ConnectedValuePin)
		{
			break;
		}

		if (ConnectionPath.Contains(ConnectedValuePin))
		{
			break;
		}

		if (InputPin->IsTypeCompatibleWith(ConnectedValuePin) && ConnectedValuePin->Node && !ConnectedValuePin->Node->IsDisabled())
		{
			ConnectionPath.Add(ConnectedValuePin);
		}

		EvaluationContext.PinBeingFollowed = ConnectedValuePin;
		ConnectedValuePins = ConnectedValuePin->Node->EvaluatePinsToFollow(EvaluationContext);
	}

	for (int32 Index = ConnectionPath.Num() - 1; Index >= 0; --Index)
	{
		const UMovieGraphPin* ConnectedPin = ConnectionPath[Index];
		const FString ResolvedValue = ConnectedPin->Node->GetResolvedValueForOutputPin(ConnectedPin->Properties.Label, InContext);
		if (ResolvedValue.IsEmpty())
		{
			continue;
		}

		OutResolvedValue = ResolvedValue;
		return true;
	}

	return false;
}

float UMovieGraphReplaySequenceSettingNode::ResolveExplicitDurationSecondsInternal(const FMovieGraphTraversalContext* InContext) const
{
	float EffectiveDurationSeconds = ExplicitDurationSeconds;
	FString ResolvedInputValue;
	if (ResolveConnectedInputValue(GET_MEMBER_NAME_CHECKED(UMovieGraphReplaySequenceSettingNode, ExplicitDurationSeconds), InContext, ResolvedInputValue))
	{
		TObjectPtr<UMovieGraphValueContainer> ValueContainer = NewObject<UMovieGraphValueContainer>();
		ValueContainer->SetValueType(EMovieGraphValueType::Float);
		if (ValueContainer->SetValueSerializedString(ResolvedInputValue))
		{
			float ParsedDurationSeconds = 0.0f;
			if (ValueContainer->GetValueFloat(ParsedDurationSeconds))
			{
				EffectiveDurationSeconds = ParsedDurationSeconds;
			}
		}
	}

	return FMath::Max(0.0f, EffectiveDurationSeconds);
}

float UMovieGraphReplaySequenceSettingNode::ResolveReplayDurationSecondsInternal(const FMovieGraphTraversalContext* InContext) const
{
	if (DurationSource == EMovieGraphReplayDurationSource::ExplicitSeconds)
	{
		const float ExplicitDuration = ResolveExplicitDurationSecondsInternal(InContext);
		UE_LOG(LogTemp, Log, TEXT("MovieGraphReplaySequenceSettingNode: resolved replay duration %.3fs from explicit seconds."), ExplicitDuration);
		return ExplicitDuration;
	}

	const FString ResolvedCsvPath = ResolveReplayCsvPathInternal(InContext);
	if (ResolvedCsvPath.IsEmpty() || !FPaths::FileExists(ResolvedCsvPath))
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphReplaySequenceSettingNode: replay csv missing or unresolved. RawPath=%s ResolvedPath=%s"),
			*ReplayCsvPath,
			*ResolvedCsvPath);
		return 0.0f;
	}

	FString FileContent;
	if (!FFileHelper::LoadFileToString(FileContent, *ResolvedCsvPath))
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphReplaySequenceSettingNode: failed to read replay csv %s"), *ResolvedCsvPath);
		return 0.0f;
	}

	TArray<FString> Lines;
	FileContent.ParseIntoArrayLines(Lines);
	if (Lines.Num() <= 1)
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphReplaySequenceSettingNode: replay csv has insufficient lines. Path=%s LineCount=%d"),
			*ResolvedCsvPath,
			Lines.Num());
		return 0.0f;
	}

	const int32 DataStartLineIndex = Lines[0].StartsWith(TEXT("player_initial_transform,"), ESearchCase::IgnoreCase) ? 2 : 1;

	float ReplayDurationSeconds = 0.0f;
	float FallbackDurationSeconds = 0.0f;
	bool bFoundFallbackTimeSeconds = false;
	bool bFoundTerminalMarker = false;

	for (int32 LineIndex = DataStartLineIndex; LineIndex < Lines.Num(); ++LineIndex)
	{
		TArray<FString> Columns;
		Lines[LineIndex].ParseIntoArray(Columns, TEXT(","), false);
		if (Columns.Num() < 2)
		{
			continue;
		}

		float ParsedTimeSeconds = 0.0f;
		if (!FDefaultValueHelper::ParseFloat(Columns[1], ParsedTimeSeconds))
		{
			continue;
		}

		if (Columns.Num() >= 3 && InputReplaySerialization::IsReplayEndActionName(Columns[2]))
		{
			ReplayDurationSeconds = FMath::Max(ReplayDurationSeconds, ParsedTimeSeconds);
			bFoundTerminalMarker = true;
			continue;
		}

		FallbackDurationSeconds = FMath::Max(FallbackDurationSeconds, ParsedTimeSeconds);
		bFoundFallbackTimeSeconds = true;
	}

	if (bFoundTerminalMarker)
	{
		UE_LOG(LogTemp, Log, TEXT("MovieGraphReplaySequenceSettingNode: resolved replay duration %.3fs from terminal marker. Path=%s Lines=%d"),
			ReplayDurationSeconds,
			*ResolvedCsvPath,
			Lines.Num());
		return ReplayDurationSeconds;
	}

	if (bFoundFallbackTimeSeconds)
	{
		UE_LOG(LogTemp, Log, TEXT("MovieGraphReplaySequenceSettingNode: resolved replay duration %.3fs from legacy last event. Path=%s Lines=%d"),
			FallbackDurationSeconds,
			*ResolvedCsvPath,
			Lines.Num());
		return FMath::Max(5.0f, FallbackDurationSeconds); // Temporary: older recordings were effectively 5s captures but may not contain a terminal timestamp.
	}

	UE_LOG(LogTemp, Warning, TEXT("MovieGraphReplaySequenceSettingNode: replay csv contained no parsable time values. Path=%s Lines=%d"),
		*ResolvedCsvPath,
		Lines.Num());
	return 0.0f;
}

#if WITH_EDITOR
FText UMovieGraphReplaySequenceSettingNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("MovieGraphReplaySequenceSettingNode", "NodeTitle", "Replay Sequence");
}

FText UMovieGraphReplaySequenceSettingNode::GetMenuCategory() const
{
	return NSLOCTEXT("MovieGraphReplaySequenceSettingNode", "MenuCategory", "Settings");
}

FLinearColor UMovieGraphReplaySequenceSettingNode::GetNodeTitleColor() const
{
	return FLinearColor(0.16f, 0.43f, 0.72f);
}
#endif
