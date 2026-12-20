#include "MoviePipeline/MoviePipelineReplaySequenceSetting.h"

#include "Input/InputReplayerComponent.h"
#include "MoviePipeline.h"
#include "Paths/FactoryPathUtils.h"
#include "Replay/ReplayBatchController.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"

FString UMoviePipelineReplaySequenceSetting::ResolveReplayCsvPath() const
{
	const FString NormalizedPath = FFactoryPathUtils::NormalizeReplayCsvPath(ReplayCsvPath);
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

FString UMoviePipelineReplaySequenceSetting::GetReplayCsvPathForMetadata() const
{
	return FFactoryPathUtils::NormalizeReplayCsvPath(ReplayCsvPath);
}

void UMoviePipelineReplaySequenceSetting::SetupForPipelineImpl(UMoviePipeline* InPipeline)
{
	Super::SetupForPipelineImpl(InPipeline);

	const FString ResolvedCsvPath = ResolveReplayCsvPath();
	if (ResolvedCsvPath.IsEmpty())
	{
		return;
	}

	if (!FPaths::FileExists(ResolvedCsvPath))
	{
		UE_LOG(LogTemp, Error, TEXT("ReplaySequenceSetting: replay csv missing for job: %s"), *ResolvedCsvPath);
		if (InPipeline)
		{
			InPipeline->RequestShutdown(true);
		}
		return;
	}

	if (!TryStartReplayOverride(InPipeline, ResolvedCsvPath))
	{
		UE_LOG(LogTemp, Error, TEXT("ReplaySequenceSetting: failed to start replay from %s"), *ResolvedCsvPath);
		if (InPipeline)
		{
			InPipeline->RequestShutdown(true);
		}
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("ReplaySequenceSetting: using replay csv %s"), *ResolvedCsvPath);
}

void UMoviePipelineReplaySequenceSetting::ValidateStateImpl()
{
	Super::ValidateStateImpl();

	if (ReplayCsvPath.TrimStartAndEnd().IsEmpty())
	{
		return;
	}

	const FString ResolvedCsvPath = ResolveReplayCsvPath();
	if (!FPaths::FileExists(ResolvedCsvPath))
	{
		ValidationState = EMoviePipelineValidationState::Errors;
		ValidationResults.Add(FText::FromString(FString::Printf(TEXT("Replay CSV does not exist: %s"), *ResolvedCsvPath)));
	}
}

#if WITH_EDITOR
FText UMoviePipelineReplaySequenceSetting::GetDisplayText() const
{
	return NSLOCTEXT("MoviePipelineReplaySequenceSetting", "DisplayName", "Replay Sequence");
}

FText UMoviePipelineReplaySequenceSetting::GetCategoryText() const
{
	return NSLOCTEXT("MoviePipelineReplaySequenceSetting", "Category", "Settings");
}

FText UMoviePipelineReplaySequenceSetting::GetFooterText(UMoviePipelineExecutorJob* InJob) const
{
	return FText::FromString(TEXT("Optionally starts a replay CSV for this MRQ job. If the file is missing, the job fails early."));
}
#endif

bool UMoviePipelineReplaySequenceSetting::TryStartReplayOverride(UMoviePipeline* InPipeline, const FString& ResolvedCsvPath) const
{
	UWorld* World = GetWorld();
	if (!World && InPipeline)
	{
		World = InPipeline->GetWorld();
	}

	if (!World)
	{
		return false;
	}

	for (TActorIterator<AReplayBatchController> It(World); It; ++It)
	{
		if (It->StartReplayFromCsv(ResolvedCsvPath))
		{
			return true;
		}
	}

	return TryStartReplayDirectly(ResolvedCsvPath);
}

bool UMoviePipelineReplaySequenceSetting::TryStartReplayDirectly(const FString& ResolvedCsvPath) const
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return false;
	}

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

	if (!Replayer && Character)
	{
		Replayer = Character->FindComponentByClass<UInputReplayerComponent>();
	}

	if (!Replayer)
	{
		return false;
	}

	Replayer->StopReplay();
	if (!Replayer->LoadFromCSV(ResolvedCsvPath))
	{
		return false;
	}

	Replayer->StartReplay();
	return true;
}
