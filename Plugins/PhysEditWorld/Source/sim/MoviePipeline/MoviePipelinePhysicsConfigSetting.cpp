#include "MoviePipeline/MoviePipelinePhysicsConfigSetting.h"

#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/Paths.h"
#include "MoviePipeline.h"
#include "Physics/ManagedPhysicsConfigJson.h"
#include "Physics/PhysicsSettingsController.h"

#define LOCTEXT_NAMESPACE "MoviePipelinePhysicsConfigSetting"

FString UMoviePipelinePhysicsConfigSetting::ResolvePhysicsConfigJsonPath() const
{
	return bEnablePhysicsConfig
		? FManagedPhysicsConfigJson::ResolveConfigPath(PhysicsConfigJsonPath)
		: FString();
}

void UMoviePipelinePhysicsConfigSetting::SetupForPipelineImpl(UMoviePipeline* InPipeline)
{
	Super::SetupForPipelineImpl(InPipeline);
	ResetState();

	if (!bEnablePhysicsConfig)
	{
		return;
	}

	FString ResolvedPath;
	FString ErrorMessage;
	if (!FManagedPhysicsConfigJson::TryLoadFromFile(PhysicsConfigJsonPath, LoadedConfig, ResolvedPath, ErrorMessage))
	{
		UE_LOG(LogTemp, Error, TEXT("MoviePipelinePhysicsConfigSetting: %s"), *ErrorMessage);
		if (InPipeline)
		{
			InPipeline->RequestShutdown(true);
		}
		return;
	}

	for (const FManagedPhysicsFrameConfig& FrameConfig : LoadedConfig.ConfigOnFrame)
	{
		FrameConfigLookup.Add(FrameConfig.Frame, FrameConfig);
	}

	if (!ResolvePhysicsController())
	{
		UE_LOG(LogTemp, Error, TEXT("MoviePipelinePhysicsConfigSetting: no PhysicsSettingsController found in world."));
		if (InPipeline)
		{
			InPipeline->RequestShutdown(true);
		}
		return;
	}

	bInitialConfigApplied = ApplyManagedSettings(LoadedConfig.InitConfig, INDEX_NONE);
	TickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMoviePipelinePhysicsConfigSetting::HandleTicker));

	UE_LOG(LogTemp, Log, TEXT("MoviePipelinePhysicsConfigSetting: loaded %s"), *ResolvedPath);
}

void UMoviePipelinePhysicsConfigSetting::TeardownForPipelineImpl(UMoviePipeline* InPipeline)
{
	if (TickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(TickerHandle);
		TickerHandle.Reset();
	}

	ResetState();
	Super::TeardownForPipelineImpl(InPipeline);
}

void UMoviePipelinePhysicsConfigSetting::ValidateStateImpl()
{
	Super::ValidateStateImpl();

	if (!bEnablePhysicsConfig)
	{
		return;
	}

	if (PhysicsConfigJsonPath.TrimStartAndEnd().IsEmpty())
	{
		ValidationState = EMoviePipelineValidationState::Errors;
		ValidationResults.Add(LOCTEXT("MissingPhysicsJsonPath", "Physics config json path is required when physics config is enabled."));
		return;
	}

	const FString ResolvedPath = ResolvePhysicsConfigJsonPath();
	if (!FPaths::FileExists(ResolvedPath))
	{
		ValidationState = EMoviePipelineValidationState::Errors;
		ValidationResults.Add(FText::FromString(FString::Printf(TEXT("Physics config json does not exist: %s"), *ResolvedPath)));
	}
}

#if WITH_EDITOR
FText UMoviePipelinePhysicsConfigSetting::GetDisplayText() const
{
	return LOCTEXT("DisplayName", "Physics Config");
}

FText UMoviePipelinePhysicsConfigSetting::GetCategoryText() const
{
	return LOCTEXT("Category", "Settings");
}

FText UMoviePipelinePhysicsConfigSetting::GetFooterText(UMoviePipelineExecutorJob* InJob) const
{
	return FText::FromString(TEXT("Loads a physics json and calls SetGraphics on the PhysicsSettingsController when the configured output frame is reached."));
}
#endif

bool UMoviePipelinePhysicsConfigSetting::HandleTicker(float DeltaTime)
{
	UMoviePipeline* Pipeline = GetPipeline();
	if (!Pipeline || !bEnablePhysicsConfig)
	{
		return true;
	}

	const FMoviePipelineFrameOutputState& OutputState = Pipeline->GetOutputState();
	if (OutputState.OutputFrameNumber < 0 || OutputState.bSkipRendering || OutputState.bDiscardRenderResult)
	{
		return true;
	}

	if (!bInitialConfigApplied)
	{
		bInitialConfigApplied = ApplyManagedSettings(LoadedConfig.InitConfig, INDEX_NONE);
	}

	if (LastAppliedOutputFrameNumber == OutputState.OutputFrameNumber)
	{
		return true;
	}

	LastAppliedOutputFrameNumber = OutputState.OutputFrameNumber;
	ApplyConfigForFrame(OutputState.OutputFrameNumber);
	return true;
}

bool UMoviePipelinePhysicsConfigSetting::ApplyConfigForFrame(int32 OutputFrameNumber)
{
	const FManagedPhysicsFrameConfig* FrameConfig = FrameConfigLookup.Find(OutputFrameNumber);
	if (!FrameConfig)
	{
		return false;
	}

	return ApplyManagedSettings(FrameConfig->PhysicalConfig, OutputFrameNumber);
}

bool UMoviePipelinePhysicsConfigSetting::ApplyManagedSettings(const FManagedPhysicsSettings& InSettings, int32 OutputFrameNumber)
{
	APhysicsSettingsController* Controller = ResolvePhysicsController();
	if (!Controller)
	{
		return false;
	}

	Controller->SetGraphics(InSettings);
	UE_LOG(LogTemp, Log, TEXT("MoviePipelinePhysicsConfigSetting: applied physics config at frame %d (gravity %.3fG)."),
		OutputFrameNumber,
		InSettings.GravityMultiplier);
	return true;
}

APhysicsSettingsController* UMoviePipelinePhysicsConfigSetting::ResolvePhysicsController() const
{
	if (APhysicsSettingsController* ExistingController = CachedPhysicsController.Get())
	{
		return ExistingController;
	}

	UWorld* World = GetWorld();
	if (!World)
	{
		if (UMoviePipeline* Pipeline = GetPipeline())
		{
			World = Pipeline->GetWorld();
		}
	}

	if (!World)
	{
		return nullptr;
	}

	for (TActorIterator<APhysicsSettingsController> It(World); It; ++It)
	{
		CachedPhysicsController = *It;
		return *It;
	}

	return nullptr;
}

void UMoviePipelinePhysicsConfigSetting::ResetState()
{
	LoadedConfig = FManagedPhysicsSequenceConfig();
	FrameConfigLookup.Reset();
	CachedPhysicsController.Reset();
	LastAppliedOutputFrameNumber = INDEX_NONE;
	bInitialConfigApplied = false;
}

#undef LOCTEXT_NAMESPACE
