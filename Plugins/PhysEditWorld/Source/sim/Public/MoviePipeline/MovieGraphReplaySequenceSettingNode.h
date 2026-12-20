#pragma once

#include "CoreMinimal.h"
#include "Graph/MovieGraphNode.h"
#include "MovieGraphReplaySequenceSettingNode.generated.h"

class UMovieGraphValueContainer;

UENUM(BlueprintType)
enum class EMovieGraphReplayDurationSource : uint8
{
	ReplayCsvEndMarker UMETA(DisplayName="Replay CSV End Marker"),
	ExplicitSeconds UMETA(DisplayName="Explicit Seconds")
};

UCLASS(BlueprintType)
class SIM_API UMovieGraphReplaySequenceSettingNode : public UMovieGraphSettingNode
{
	GENERATED_BODY()

public:
	UMovieGraphReplaySequenceSettingNode();

	static const FName ReplayDurationSecondsPinName;

	UPROPERTY(BlueprintReadWrite, Category="Overrides")
	uint8 bOverride_ReplayCsvPath : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Replay", meta=(EditCondition="bOverride_ReplayCsvPath"))
	FString ReplayCsvPath;

	UPROPERTY(BlueprintReadWrite, Category="Overrides")
	uint8 bOverride_DurationSource : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Replay", meta=(EditCondition="bOverride_DurationSource"))
	EMovieGraphReplayDurationSource DurationSource = EMovieGraphReplayDurationSource::ReplayCsvEndMarker;

	UPROPERTY(BlueprintReadWrite, Category="Overrides")
	uint8 bOverride_ExplicitDurationSeconds : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Replay", meta=(ClampMin="0.001", EditCondition="bOverride_ExplicitDurationSeconds"))
	float ExplicitDurationSeconds = 5.0f;

	UFUNCTION(BlueprintPure, Category="Replay")
	FString ResolveReplayCsvPath() const;

	UFUNCTION(BlueprintPure, Category="Replay")
	FString GetReplayCsvPathForMetadata() const;

	UFUNCTION(BlueprintPure, Category="Replay")
	float ResolveReplayDurationSeconds() const;

	virtual TArray<FMovieGraphPinProperties> GetOutputPinProperties() const override;
	virtual FString GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext) const override;
	virtual bool GetResolvedValueForOutputPin(const FName& InPinName, const FMovieGraphTraversalContext* InContext, TObjectPtr<UMovieGraphValueContainer>& OutValueContainer) const override;

	virtual EMovieGraphBranchRestriction GetBranchRestriction() const override { return EMovieGraphBranchRestriction::Globals; }

	virtual void PostLoad() override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditImport() override;
#endif

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetMenuCategory() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
#endif

private:
	void RefreshPins();
	void SyncOverrideFlags();
	bool ResolveConnectedInputValue(const FName& InPinName, const FMovieGraphTraversalContext* InContext, FString& OutResolvedValue) const;
	FString ResolveReplayCsvPathInternal(const FMovieGraphTraversalContext* InContext) const;
	float ResolveExplicitDurationSecondsInternal(const FMovieGraphTraversalContext* InContext) const;
	float ResolveReplayDurationSecondsInternal(const FMovieGraphTraversalContext* InContext = nullptr) const;
};
