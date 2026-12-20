#pragma once

#include "CoreMinimal.h"
#include "Graph/MovieGraphNode.h"
#include "MovieGraphSequenceEndFrameFromDurationNode.generated.h"

struct FFrameRate;
struct FMovieGraphSequencePlaybackRangeBound;
struct FMovieGraphTraversalContext;
class UMovieGraphValueContainer;

UCLASS(BlueprintType)
class SIM_API UMovieGraphSequenceEndFrameFromDurationNode : public UMovieGraphNode
{
	GENERATED_BODY()

public:
	UMovieGraphSequenceEndFrameFromDurationNode();

	static const FName FrameRatePinName;
	static const FName DurationSecondsPinName;
	static const FName ResolvedDurationSecondsPinName;
	static const FName EndFramePinName;
	static const FName CustomPlaybackRangeEndPinName;

	virtual TArray<FMovieGraphPinProperties> GetInputPinProperties() const override;
	virtual TArray<FMovieGraphPinProperties> GetOutputPinProperties() const override;
	virtual FString GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const override;
	virtual bool GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const override;

	virtual void PostLoad() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;

#if WITH_EDITOR
	virtual void PostEditImport() override;
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetMenuCategory() const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
#endif

private:
	void RefreshPins();
	bool ResolveConnectedInputValue(const FName& InPinName, const FMovieGraphTraversalContext* InContext, FString& OutResolvedValue) const;
	bool ResolveFrameRateInput(const FMovieGraphTraversalContext* InContext, FFrameRate& OutFrameRate) const;
	bool ResolveDurationSecondsInput(const FMovieGraphTraversalContext* InContext, float& OutDurationSeconds) const;
	FFrameRate ResolveCurrentSequenceDisplayRate(const FMovieGraphTraversalContext* InContext) const;
	float ResolveCurrentSequenceDurationSeconds(const FMovieGraphTraversalContext* InContext) const;
	int32 ResolveCurrentSequenceStartFrame(const FFrameRate& InTargetRate, const FMovieGraphTraversalContext* InContext) const;
	bool BuildResolvedOutputs(const FMovieGraphTraversalContext* InContext, float& OutResolvedDurationSeconds, int32& OutEndFrame, FMovieGraphSequencePlaybackRangeBound& OutPlaybackRangeEnd) const;
	FString SerializePlaybackRangeEnd(const FMovieGraphSequencePlaybackRangeBound& InPlaybackRangeEnd) const;
};
