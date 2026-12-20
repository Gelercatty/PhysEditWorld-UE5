#include "MoviePipeline/MovieGraphCurrentSequenceDurationNode.h"

#include "EdGraph/EdGraphNode.h"
#include "Graph/MovieGraphValueContainer.h"
#include "LevelSequence.h"
#include "MoviePipelineQueue.h"
#include "MovieScene.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphCurrentSequenceDurationNode)

const FName UMovieGraphCurrentSequenceDurationNode::DurationSecondsPinName(TEXT("DurationSeconds"));

UMovieGraphCurrentSequenceDurationNode::UMovieGraphCurrentSequenceDurationNode()
{
}

TArray<FMovieGraphPinProperties> UMovieGraphCurrentSequenceDurationNode::GetOutputPinProperties() const
{
	TArray<FMovieGraphPinProperties> Properties;
	Properties.Add(FMovieGraphPinProperties(DurationSecondsPinName, EMovieGraphValueType::Float, nullptr, false));
	return Properties;
}

FString UMovieGraphCurrentSequenceDurationNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const
{
	if (InPinName != DurationSecondsPinName)
	{
		return FString();
	}

	return FString::SanitizeFloat(ResolveSequenceDurationSecondsInternal(InContext));
}

bool UMovieGraphCurrentSequenceDurationNode::GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const
{
	if (InPinName != DurationSecondsPinName)
	{
		return false;
	}

	OutValueContainer = NewObject<UMovieGraphValueContainer>();
	OutValueContainer->SetValueType(EMovieGraphValueType::Float);
	return OutValueContainer->SetValueFloat(ResolveSequenceDurationSecondsInternal(InContext));
}

float UMovieGraphCurrentSequenceDurationNode::ResolveCurrentSequenceDurationSeconds(const FMovieGraphTraversalContext& InContext) const
{
	return ResolveSequenceDurationSecondsInternal(&InContext);
}

void UMovieGraphCurrentSequenceDurationNode::PostLoad()
{
	Super::PostLoad();
	RefreshPins();
}

void UMovieGraphCurrentSequenceDurationNode::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode);
	RefreshPins();
}

#if WITH_EDITOR
void UMovieGraphCurrentSequenceDurationNode::PostEditImport()
{
	Super::PostEditImport();
	RefreshPins();
}
#endif

void UMovieGraphCurrentSequenceDurationNode::RefreshPins()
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

float UMovieGraphCurrentSequenceDurationNode::ResolveSequenceDurationSecondsInternal(const FMovieGraphTraversalContext* InContext) const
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
	if (TickResolution.Numerator == 0 || TickResolution.Denominator == 0)
	{
		return 0.0f;
	}

	const FFrameTime DurationInTickFrames = PlaybackRange.GetUpperBoundValue() - PlaybackRange.GetLowerBoundValue();
	return static_cast<float>(DurationInTickFrames.AsDecimal() / TickResolution.AsDecimal());
}

#if WITH_EDITOR
FText UMovieGraphCurrentSequenceDurationNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("MovieGraphCurrentSequenceDurationNode", "NodeTitle", "Current Sequence Duration");
}

FText UMovieGraphCurrentSequenceDurationNode::GetMenuCategory() const
{
	return NSLOCTEXT("MovieGraphCurrentSequenceDurationNode", "MenuCategory", "Utility");
}

FText UMovieGraphCurrentSequenceDurationNode::GetKeywords() const
{
	return NSLOCTEXT("MovieGraphCurrentSequenceDurationNode", "Keywords", "sequence duration seconds playback length level sequence");
}

FLinearColor UMovieGraphCurrentSequenceDurationNode::GetNodeTitleColor() const
{
	return FLinearColor(0.18f, 0.48f, 0.64f);
}
#endif
