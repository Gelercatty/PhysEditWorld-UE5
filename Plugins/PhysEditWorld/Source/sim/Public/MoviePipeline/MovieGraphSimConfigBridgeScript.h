#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Graph/Nodes/MovieGraphExecuteScriptNode.h"
#include "Physics/ManagedPhysicsConfigTypes.h"
#include "MovieGraphSimConfigBridgeScript.generated.h"

class APhysicsSettingsController;
class UMovieGraphPipeline;
class UMovieGraphReplaySequenceSettingNode;
class UMovieGraphPhysicsConfigSettingNode;
class UMoviePipelineExecutorJob;
class UMoviePipelinePhysicsConfigSetting;
class UFactoryCameraRepairComponent;

UCLASS(BlueprintType)
class SIM_API UMovieGraphSimConfigBridgeScript : public UMovieGraphScriptBase
{
	GENERATED_BODY()

public:
	virtual void OnJobStart_Implementation(UMoviePipelineExecutorJob* InJobCopy) override;
	virtual void OnJobFinished_Implementation(UMoviePipelineExecutorJob* InJobCopy, const FMoviePipelineOutputData& InOutputData) override;

private:
	void ApplyReplaySetting(UMoviePipelineExecutorJob* InJobCopy);
	void InitializePhysicsSetting(UMoviePipelineExecutorJob* InJobCopy);
	bool HandlePhysicsTicker(float DeltaTime);
	bool AttachCameraProxies();
	bool ApplyPhysicsConfigForFrame(int32 OutputFrameNumber);
	bool ApplyManagedSettings(const FManagedPhysicsSettings& InSettings, int32 OutputFrameNumber);
	APhysicsSettingsController* ResolvePhysicsController();
	UMovieGraphPipeline* ResolvePipelineForJob(UMoviePipelineExecutorJob* InJobCopy) const;
	void ResetPhysicsState();

	static FString ResolveReplayCsvPathFromNode(const UMovieGraphReplaySequenceSettingNode* InNode);
	static FString ResolvePhysicsConfigPathFromJobConfig(const UMoviePipelineExecutorJob* InJobCopy);
	static bool TryStartReplayOverride(UMovieGraphPipeline* InPipeline, const FString& ResolvedCsvPath, const FString& RawSequenceOutputPath);
	static bool TryStartReplayDirectly(UWorld* InWorld, const FString& ResolvedCsvPath);

private:
	TWeakObjectPtr<UMovieGraphPipeline> CachedPipeline;
	TWeakObjectPtr<APhysicsSettingsController> CachedPhysicsController;
	FManagedPhysicsSequenceConfig LoadedConfig;
	TMap<int32, FManagedPhysicsFrameConfig> FrameConfigLookup;
	FTSTicker::FDelegateHandle PhysicsTickerHandle;
	int32 LastAppliedOutputFrameNumber = INDEX_NONE;
	bool bInitialPhysicsConfigApplied = false;
	bool bCameraProxiesAttached = false;
	int32 CameraBindingAttempts = 0;
	TWeakObjectPtr<UFactoryCameraRepairComponent> CameraRepair;
};
