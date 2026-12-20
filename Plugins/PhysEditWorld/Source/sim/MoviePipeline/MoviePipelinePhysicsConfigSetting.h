#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "MoviePipelineSetting.h"
#include "Physics/ManagedPhysicsConfigTypes.h"
#include "MoviePipelinePhysicsConfigSetting.generated.h"

class APhysicsSettingsController;

UCLASS(BlueprintType)
class SIM_API UMoviePipelinePhysicsConfigSetting : public UMoviePipelineSetting
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics")
	bool bEnablePhysicsConfig = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics", meta=(EditCondition="bEnablePhysicsConfig"))
	FString PhysicsConfigJsonPath;

	UFUNCTION(BlueprintPure, Category="Physics")
	FString ResolvePhysicsConfigJsonPath() const;

protected:
	virtual void SetupForPipelineImpl(UMoviePipeline* InPipeline) override;
	virtual void TeardownForPipelineImpl(UMoviePipeline* InPipeline) override;
	virtual void ValidateStateImpl() override;
	virtual bool IsValidOnShots() const override { return false; }
	virtual bool IsValidOnPrimary() const override { return true; }

#if WITH_EDITOR
	virtual FText GetDisplayText() const override;
	virtual FText GetCategoryText() const override;
	virtual FText GetFooterText(UMoviePipelineExecutorJob* InJob) const override;
#endif

private:
	bool HandleTicker(float DeltaTime);
	bool ApplyConfigForFrame(int32 OutputFrameNumber);
	bool ApplyManagedSettings(const FManagedPhysicsSettings& InSettings, int32 OutputFrameNumber);
	APhysicsSettingsController* ResolvePhysicsController() const;
	void ResetState();

private:
	FManagedPhysicsSequenceConfig LoadedConfig;
	TMap<int32, FManagedPhysicsFrameConfig> FrameConfigLookup;
	mutable TWeakObjectPtr<APhysicsSettingsController> CachedPhysicsController;
	FTSTicker::FDelegateHandle TickerHandle;
	int32 LastAppliedOutputFrameNumber = INDEX_NONE;
	bool bInitialConfigApplied = false;
};
