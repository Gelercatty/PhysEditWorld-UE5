#include "MoviePipeline/MovieGraphSequenceEndFrameFromDurationNode.h"

#include "EdGraph/EdGraphNode.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphPin.h"
#include "Graph/MovieGraphValueContainer.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "LevelSequence.h"
#include "Misc/FrameRate.h"
#include "MoviePipelineQueue.h"
#include "MovieScene.h"
#include "StructUtils/StructView.h"
#include "UObject/Class.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphSequenceEndFrameFromDurationNode)

const FName UMovieGraphSequenceEndFrameFromDurationNode::FrameRatePinName(TEXT("FrameRate"));
const FName UMovieGraphSequenceEndFrameFromDurationNode::DurationSecondsPinName(TEXT("DurationSeconds"));
const FName UMovieGraphSequenceEndFrameFromDurationNode::ResolvedDurationSecondsPinName(TEXT("ResolvedDurationSeconds"));
const FName UMovieGraphSequenceEndFrameFromDurationNode::EndFramePinName(TEXT("EndFrame"));
const FName UMovieGraphSequenceEndFrameFromDurationNode::CustomPlaybackRangeEndPinName(TEXT("CustomPlaybackRangeEnd"));

UMovieGraphSequenceEndFrameFromDurationNode::UMovieGraphSequenceEndFrameFromDurationNode()
{
}

TArray<FMovieGraphPinProperties> UMovieGraphSequenceEndFrameFromDurationNode::GetInputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;

	FMovieGraphPinProperties FrameRatePin(FrameRatePinName, EMovieGraphValueType::Struct, nullptr, false);
	FrameRatePin.TypeObject = TBaseStructure<FFrameRate>::Get();
	Properties.Add(FrameRatePin);

	Properties.Add(FMovieGraphPinProperties(DurationSecondsPinName, EMovieGraphValueType::Float, nullptr, false));

	return Properties;
}

TArray<FMovieGraphPinProperties> UMovieGraphSequenceEndFrameFromDurationNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	Properties.Add(FMovieGraphPinProperties(ResolvedDurationSecondsPinName, EMovieGraphValueType::Float, nullptr, false));
	Properties.Add(FMovieGraphPinProperties(EndFramePinName, EMovieGraphValueType::Int32, nullptr, false));

	FMovieGraphPinProperties PlaybackRangeEndPin(CustomPlaybackRangeEndPinName, EMovieGraphValueType::Struct, nullptr, false);
	PlaybackRangeEndPin.TypeObject = FMovieGraphSequencePlaybackRangeBound::StaticStruct();
	Properties.Add(PlaybackRangeEndPin);

	return Properties;
}

FString UMovieGraphSequenceEndFrameFromDurationNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const
{
	float ResolvedDurationSeconds = 0.0f;
	int32 EndFrame = 0;
	FMovieGraphSequencePlaybackRangeBound PlaybackRangeEnd;
	BuildResolvedOutputs(InContext, ResolvedDurationSeconds, EndFrame, PlaybackRangeEnd);

	if (InPinName == ResolvedDurationSecondsPinName)
	{
		return FString::SanitizeFloat(ResolvedDurationSeconds);
	}

	if (InPinName == EndFramePinName)
	{
		return FString::FromInt(EndFrame);
	}

	if (InPinName == CustomPlaybackRangeEndPinName)
	{
		return SerializePlaybackRangeEnd(PlaybackRangeEnd);
	}

	return FString();
}

bool UMovieGraphSequenceEndFrameFromDurationNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const
{
	float ResolvedDurationSeconds = 0.0f;
	int32 EndFrame = 0;
	FMovieGraphSequencePlaybackRangeBound PlaybackRangeEnd;
	BuildResolvedOutputs(InContext, ResolvedDurationSeconds, EndFrame, PlaybackRangeEnd);

	if (InPinName == ResolvedDurationSecondsPinName)
	{
		OutValueContainer = NewObject<UMovieGraphValueContainer>();
		OutValueContainer->SetValueType(EMovieGraphValueType::Float);
		return OutValueContainer->SetValueFloat(ResolvedDurationSeconds);
	}

	if (InPinName == EndFramePinName)
	{
		OutValueContainer = NewObject<UMovieGraphValueContainer>();
		OutValueContainer->SetValueType(EMovieGraphValueType::Int32);
		return OutValueContainer->SetValueInt32(EndFrame);
	}

	if (InPinName == CustomPlaybackRangeEndPinName)
	{
		OutValueContainer = NewObject<UMovieGraphValueContainer>();
		OutValueContainer->SetValueType(EMovieGraphValueType::Struct, const_cast<UScriptStruct*>(FMovieGraphSequencePlaybackRangeBound::StaticStruct()));
		return OutValueContainer->SetValueStruct(PlaybackRangeEnd);
	}

	return false;
}

void UMovieGraphSequenceEndFrameFromDurationNode::PostLoad()
{
	Super::PostLoad();
	RefreshPins();
}

void UMovieGraphSequenceEndFrameFromDurationNode::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	RefreshPins();
}

#if WITH_EDITOR
void UMovieGraphSequenceEndFrameFromDurationNode::PostEditImport()
{
	Super::PostEditImport();
	RefreshPins();
}
#endif

void UMovieGraphSequenceEndFrameFromDurationNode::RefreshPins()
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

bool UMovieGraphSequenceEndFrameFromDurationNode::ResolveConnectedInputValue(const FName& InPinName, const FMovieGraphTraversalContext* InContext, FString& OutResolvedValue) const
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

bool UMovieGraphSequenceEndFrameFromDurationNode::ResolveFrameRateInput(const FMovieGraphTraversalContext* InContext, FFrameRate& OutFrameRate) const
{
	FString SerializedValue;
	if (!ResolveConnectedInputValue(FrameRatePinName, InContext, SerializedValue))
	{
		OutFrameRate = ResolveCurrentSequenceDisplayRate(InContext);
		return OutFrameRate.IsValid() && OutFrameRate.Numerator > 0;
	}

	TObjectPtr<UMovieGraphValueContainer> ValueContainer = NewObject<UMovieGraphValueContainer>();
	ValueContainer->SetValueType(EMovieGraphValueType::Struct, const_cast<UScriptStruct*>(TBaseStructure<FFrameRate>::Get()));
	if (!ValueContainer->SetValueSerializedString(SerializedValue))
	{
		OutFrameRate = ResolveCurrentSequenceDisplayRate(InContext);
		return OutFrameRate.IsValid() && OutFrameRate.Numerator > 0;
	}

	FStructView StructView;
	if (!ValueContainer->GetValueStruct(StructView, TBaseStructure<FFrameRate>::Get()))
	{
		OutFrameRate = ResolveCurrentSequenceDisplayRate(InContext);
		return OutFrameRate.IsValid() && OutFrameRate.Numerator > 0;
	}

	const FFrameRate* FrameRate = StructView.GetPtr<FFrameRate>();
	if (!FrameRate || !FrameRate->IsValid() || FrameRate->Numerator <= 0)
	{
		OutFrameRate = ResolveCurrentSequenceDisplayRate(InContext);
		return OutFrameRate.IsValid() && OutFrameRate.Numerator > 0;
	}

	OutFrameRate = *FrameRate;
	return true;
}

bool UMovieGraphSequenceEndFrameFromDurationNode::ResolveDurationSecondsInput(const FMovieGraphTraversalContext* InContext, float& OutDurationSeconds) const
{
	FString SerializedValue;
	if (!ResolveConnectedInputValue(DurationSecondsPinName, InContext, SerializedValue))
	{
		OutDurationSeconds = ResolveCurrentSequenceDurationSeconds(InContext);
		return true;
	}

	TObjectPtr<UMovieGraphValueContainer> ValueContainer = NewObject<UMovieGraphValueContainer>();
	ValueContainer->SetValueType(EMovieGraphValueType::Float);
	if (!ValueContainer->SetValueSerializedString(SerializedValue))
	{
		OutDurationSeconds = ResolveCurrentSequenceDurationSeconds(InContext);
		return true;
	}

	if (ValueContainer->GetValueFloat(OutDurationSeconds))
	{
		return true;
	}

	OutDurationSeconds = ResolveCurrentSequenceDurationSeconds(InContext);
	return true;
}

FFrameRate UMovieGraphSequenceEndFrameFromDurationNode::ResolveCurrentSequenceDisplayRate(const FMovieGraphTraversalContext* InContext) const
{
	if (!InContext || !InContext->Job)
	{
		return FFrameRate();
	}

	const ULevelSequence* Sequence = Cast<ULevelSequence>(InContext->Job->Sequence.TryLoad());
	if (!Sequence)
	{
		return FFrameRate();
	}

	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	return MovieScene ? MovieScene->GetDisplayRate() : FFrameRate();
}

float UMovieGraphSequenceEndFrameFromDurationNode::ResolveCurrentSequenceDurationSeconds(const FMovieGraphTraversalContext* InContext) const
{
	if (!InContext || !InContext->Job)
	{
		return 0.0f;
	}

	const ULevelSequence* Sequence = Cast<ULevelSequence>(InContext->Job->Sequence.TryLoad());
	if (!Sequence)
	{
		return 0.0f;
	}

	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return 0.0f;
	}

	const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
	if (!PlaybackRange.HasLowerBound() || !PlaybackRange.HasUpperBound())
	{
		return 0.0f;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	if (!TickResolution.IsValid() || TickResolution.Numerator <= 0)
	{
		return 0.0f;
	}

	const FFrameTime DurationInTickFrames = PlaybackRange.GetUpperBoundValue() - PlaybackRange.GetLowerBoundValue();
	return static_cast<float>(DurationInTickFrames.AsDecimal() / TickResolution.AsDecimal());
}

int32 UMovieGraphSequenceEndFrameFromDurationNode::ResolveCurrentSequenceStartFrame(const FFrameRate& InTargetRate, const FMovieGraphTraversalContext* InContext) const
{
	if (!InContext || !InContext->Job || !InTargetRate.IsValid() || InTargetRate.Numerator <= 0)
	{
		return 0;
	}

	const ULevelSequence* Sequence = Cast<ULevelSequence>(InContext->Job->Sequence.TryLoad());
	if (!Sequence)
	{
		return 0;
	}

	const UMovieScene* MovieScene = Sequence->GetMovieScene();
	if (!MovieScene)
	{
		return 0;
	}

	const TRange<FFrameNumber> PlaybackRange = MovieScene->GetPlaybackRange();
	if (!PlaybackRange.HasLowerBound())
	{
		return 0;
	}

	const FFrameRate TickResolution = MovieScene->GetTickResolution();
	if (!TickResolution.IsValid() || TickResolution.Numerator <= 0)
	{
		return 0;
	}

	const FFrameTime StartFrameInTargetRate = FFrameRate::TransformTime(FFrameTime(PlaybackRange.GetLowerBoundValue()), TickResolution, InTargetRate);
	return StartFrameInTargetRate.FloorToFrame().Value;
}

bool UMovieGraphSequenceEndFrameFromDurationNode::BuildResolvedOutputs(const FMovieGraphTraversalContext* InContext, float& OutResolvedDurationSeconds, int32& OutEndFrame, FMovieGraphSequencePlaybackRangeBound& OutPlaybackRangeEnd) const
{
	OutResolvedDurationSeconds = 0.0f;
	OutEndFrame = 0;
	OutPlaybackRangeEnd.Type = EMovieGraphSequenceRangeType::SequenceDefault;
	OutPlaybackRangeEnd.Value = 0;

	FFrameRate FrameRate;
	if (!ResolveFrameRateInput(InContext, FrameRate))
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSequenceEndFrameFromDurationNode: failed to resolve frame rate input, leaving playback range as SequenceDefault."));
		return false;
	}

	if (!ResolveDurationSecondsInput(InContext, OutResolvedDurationSeconds))
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSequenceEndFrameFromDurationNode: failed to resolve duration input, leaving playback range as SequenceDefault."));
		return false;
	}

	if (!FMath::IsFinite(OutResolvedDurationSeconds))
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSequenceEndFrameFromDurationNode: duration input is not finite (%.6f), leaving playback range as SequenceDefault."),
			OutResolvedDurationSeconds);
		return false;
	}

	// If the upstream duration could not be resolved (eg, missing replay CSV), do not override the
	// sequence playback range with a zero-length custom range. Falling back to SequenceDefault keeps
	// MRG from registering an invalid [n, n) playback range.
	if (OutResolvedDurationSeconds <= KINDA_SMALL_NUMBER)
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSequenceEndFrameFromDurationNode: resolved duration %.6fs is too small, leaving playback range as SequenceDefault."),
			OutResolvedDurationSeconds);
		return false;
	}

	const int32 StartFrame = ResolveCurrentSequenceStartFrame(FrameRate, InContext);
	const int64 RoundedFrameCount = FMath::Max<int64>(0, static_cast<int64>(FMath::RoundToDouble(static_cast<double>(OutResolvedDurationSeconds) * FrameRate.AsDecimal())));
	if (RoundedFrameCount <= 0)
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSequenceEndFrameFromDurationNode: rounded frame count is %lld for duration %.6fs at rate %.6f fps, leaving playback range as SequenceDefault."),
			RoundedFrameCount,
			OutResolvedDurationSeconds,
			FrameRate.AsDecimal());
		return false;
	}

	const int64 EndFrame64 = static_cast<int64>(StartFrame) + RoundedFrameCount;

	OutEndFrame = static_cast<int32>(FMath::Clamp<int64>(EndFrame64, TNumericLimits<int32>::Min(), TNumericLimits<int32>::Max()));
	OutPlaybackRangeEnd.Type = EMovieGraphSequenceRangeType::Custom;
	OutPlaybackRangeEnd.Value = OutEndFrame;
	UE_LOG(LogTemp, Log, TEXT("MovieGraphSequenceEndFrameFromDurationNode: resolved duration %.6fs at %.6f fps -> start=%d rounded_frames=%lld end=%d playback_range_end=Custom(%d)"),
		OutResolvedDurationSeconds,
		FrameRate.AsDecimal(),
		StartFrame,
		RoundedFrameCount,
		OutEndFrame,
		OutPlaybackRangeEnd.Value);
	return true;
}

FString UMovieGraphSequenceEndFrameFromDurationNode::SerializePlaybackRangeEnd(const FMovieGraphSequencePlaybackRangeBound& InPlaybackRangeEnd) const
{
	TObjectPtr<UMovieGraphValueContainer> ValueContainer = NewObject<UMovieGraphValueContainer>();
	ValueContainer->SetValueType(EMovieGraphValueType::Struct, const_cast<UScriptStruct*>(FMovieGraphSequencePlaybackRangeBound::StaticStruct()));
	ValueContainer->SetValueStruct(InPlaybackRangeEnd);
	return ValueContainer->GetValueSerializedString();
}

#if WITH_EDITOR
FText UMovieGraphSequenceEndFrameFromDurationNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("MovieGraphSequenceEndFrameFromDurationNode", "NodeTitle", "Sequence End Frame From Duration");
}

FText UMovieGraphSequenceEndFrameFromDurationNode::GetMenuCategory() const
{
	return NSLOCTEXT("MovieGraphSequenceEndFrameFromDurationNode", "MenuCategory", "Utility");
}

FText UMovieGraphSequenceEndFrameFromDurationNode::GetKeywords() const
{
	return NSLOCTEXT("MovieGraphSequenceEndFrameFromDurationNode", "Keywords", "frame rate duration seconds end frame playback range custom playback range end sequence duration");
}

FLinearColor UMovieGraphSequenceEndFrameFromDurationNode::GetNodeTitleColor() const
{
	return FLinearColor(0.24f, 0.46f, 0.72f);
}
#endif
