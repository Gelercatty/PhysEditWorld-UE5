#pragma once

#include "CoreMinimal.h"
#include "MoviePipelineSetting.h"
#include "MoviePipelineReplaySequenceSetting.generated.h"

class UInputReplayerComponent;

UCLASS(BlueprintType)
class SIM_API UMoviePipelineReplaySequenceSetting : public UMoviePipelineSetting
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Replay")
	FString ReplayCsvPath;

	UFUNCTION(BlueprintPure, Category="Replay")
	FString ResolveReplayCsvPath() const;

	UFUNCTION(BlueprintPure, Category="Replay")
	FString GetReplayCsvPathForMetadata() const;

protected:
	virtual void SetupForPipelineImpl(UMoviePipeline* InPipeline) override;
	virtual void ValidateStateImpl() override;
	virtual bool IsValidOnShots() const override { return false; }
	virtual bool IsValidOnPrimary() const override { return true; }

#if WITH_EDITOR
	virtual FText GetDisplayText() const override;
	virtual FText GetCategoryText() const override;
	virtual FText GetFooterText(UMoviePipelineExecutorJob* InJob) const override;
#endif

private:
	bool TryStartReplayOverride(UMoviePipeline* InPipeline, const FString& ResolvedCsvPath) const;
	bool TryStartReplayDirectly(const FString& ResolvedCsvPath) const;
};
