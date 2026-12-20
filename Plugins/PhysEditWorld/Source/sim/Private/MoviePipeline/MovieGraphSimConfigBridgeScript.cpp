#include "MoviePipeline/MovieGraphSimConfigBridgeScript.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Cameras/FactoryRenderCamera.h"
#include "Cameras/FactoryCameraRepairComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Graph/MovieGraphConfig.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphPipeline.h"
#include "Input/InputReplayerComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "MoviePipeline/MovieGraphPhysicsConfigSettingNode.h"
#include "MoviePipeline/MovieGraphReplaySequenceSettingNode.h"
#include "MoviePipeline/MoviePipelinePhysicsConfigSetting.h"
#include "MoviePipelinePrimaryConfig.h"
#include "MoviePipelineQueue.h"
#include "Physics/ManagedPhysicsConfigJson.h"
#include "Physics/PhysicsSettingsController.h"
#include "Replay/ReplayBatchController.h"
#include "UObject/UObjectIterator.h"

void UMovieGraphSimConfigBridgeScript::OnJobStart_Implementation(UMoviePipelineExecutorJob* InJobCopy)
{
	Super::OnJobStart_Implementation(InJobCopy);

	bCameraProxiesAttached = false;
	CameraBindingAttempts = 0;
	CameraRepair.Reset();
	CachedPipeline = ResolvePipelineForJob(InJobCopy);
	UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: job start | Job=%s | Pipeline=%s | GraphPreset=%s"),
		*GetNameSafe(InJobCopy),
		*GetNameSafe(CachedPipeline.Get()),
		InJobCopy ? *GetNameSafe(InJobCopy->GetGraphPreset()) : TEXT("None"));
	ApplyReplaySetting(InJobCopy);
	InitializePhysicsSetting(InJobCopy);
}

void UMovieGraphSimConfigBridgeScript::OnJobFinished_Implementation(UMoviePipelineExecutorJob* InJobCopy, const FMoviePipelineOutputData& InOutputData)
{
	if (UMovieGraphPipeline* Pipeline = CachedPipeline.Get())
	{
		if (UWorld* World = Pipeline->GetWorld())
		{
			for (TActorIterator<AReplayBatchController> It(World); It; ++It)
			{
				It->FinishRawSequenceRecording();
			}
		}
	}

	if (PhysicsTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(PhysicsTickerHandle);
		PhysicsTickerHandle.Reset();
	}

	ResetPhysicsState();
	CachedPipeline.Reset();
	Super::OnJobFinished_Implementation(InJobCopy, InOutputData);
}

void UMovieGraphSimConfigBridgeScript::ApplyReplaySetting(UMoviePipelineExecutorJob* InJobCopy)
{
	UMovieGraphPipeline* Pipeline = CachedPipeline.Get();
	if (!Pipeline || !InJobCopy || !InJobCopy->GetGraphPreset())
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSimConfigBridge: skip replay init | Pipeline=%s | Job=%s | GraphPreset=%s"),
			*GetNameSafe(Pipeline),
			*GetNameSafe(InJobCopy),
			InJobCopy ? *GetNameSafe(InJobCopy->GetGraphPreset()) : TEXT("None"));
		return;
	}

	FString FlattenError;
	const FMovieGraphTraversalContext TraversalContext = Pipeline->GetCurrentTraversalContext(false);
	TObjectPtr<UMovieGraphEvaluatedConfig> EvaluatedConfig = InJobCopy->GetGraphPreset()->CreateFlattenedGraph(TraversalContext, FlattenError);
	if (!EvaluatedConfig)
	{
		UE_LOG(LogTemp, Error, TEXT("MovieGraphSimConfigBridge: failed to flatten graph for replay setting | Error=%s"), *FlattenError);
		return;
	}

	constexpr bool bIncludeCDOs = false;
	constexpr bool bExactMatch = true;
	const UMovieGraphReplaySequenceSettingNode* ReplayNode =
		EvaluatedConfig->GetSettingForBranch<UMovieGraphReplaySequenceSettingNode>(UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch);
	if (!ReplayNode)
	{
		UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: replay node not present | Node=%s"),
			*GetNameSafe(ReplayNode));
		return;
	}

	FString ResolvedCsvPath = ResolveReplayCsvPathFromNode(ReplayNode);
	UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: replay node active | OverridePath=%s | RawPath=%s | ResolvedPath=%s | Exists=%s"),
		ReplayNode->bOverride_ReplayCsvPath ? TEXT("true") : TEXT("false"),
		*ReplayNode->ReplayCsvPath,
		*ResolvedCsvPath,
		FPaths::FileExists(ResolvedCsvPath) ? TEXT("true") : TEXT("false"));
	if (ResolvedCsvPath.IsEmpty() || !FPaths::FileExists(ResolvedCsvPath))
	{
		UE_LOG(LogTemp, Error, TEXT("MovieGraphReplaySequenceSettingNode: replay csv missing for job: %s"), *ResolvedCsvPath);
		Pipeline->RequestShutdown(true);
		return;
	}

	const FString OutputRoot = FPaths::ConvertRelativePathToFull(InJobCopy->UserData);
	const FString RawSequenceOutputPath = OutputRoot / TEXT("raw_replay.csv");
	if (InJobCopy->UserData.IsEmpty() || OutputRoot.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("MovieGraphReplaySequenceSettingNode: job output root missing from UserData"));
		Pipeline->RequestShutdown(true);
		return;
	}

	if (!TryStartReplayOverride(Pipeline, ResolvedCsvPath, RawSequenceOutputPath))
	{
		UE_LOG(LogTemp, Error, TEXT("MovieGraphReplaySequenceSettingNode: failed to start replay from %s"), *ResolvedCsvPath);
		Pipeline->RequestShutdown(true);
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("MovieGraphReplaySequenceSettingNode: using replay csv %s | RawReplay=%s"), *ResolvedCsvPath, *RawSequenceOutputPath);
}

void UMovieGraphSimConfigBridgeScript::InitializePhysicsSetting(UMoviePipelineExecutorJob* InJobCopy)
{
	ResetPhysicsState();

	UMovieGraphPipeline* Pipeline = CachedPipeline.Get();
	if (!Pipeline || !InJobCopy || !InJobCopy->GetGraphPreset())
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSimConfigBridge: skip physics init | Pipeline=%s | Job=%s | GraphPreset=%s"),
			*GetNameSafe(Pipeline),
			*GetNameSafe(InJobCopy),
			InJobCopy ? *GetNameSafe(InJobCopy->GetGraphPreset()) : TEXT("None"));
		return;
	}

	FString FlattenError;
	const FMovieGraphTraversalContext TraversalContext = Pipeline->GetCurrentTraversalContext(false);
	TObjectPtr<UMovieGraphEvaluatedConfig> EvaluatedConfig = InJobCopy->GetGraphPreset()->CreateFlattenedGraph(TraversalContext, FlattenError);
	if (!EvaluatedConfig)
	{
		UE_LOG(LogTemp, Error, TEXT("MovieGraphSimConfigBridge: failed to flatten graph for physics setting | Error=%s"), *FlattenError);
		return;
	}

	constexpr bool bIncludeCDOs = false;
	constexpr bool bExactMatch = true;
	const UMovieGraphPhysicsConfigSettingNode* PhysicsNode =
		EvaluatedConfig->GetSettingForBranch<UMovieGraphPhysicsConfigSettingNode>(UMovieGraphNode::GlobalsPinName, bIncludeCDOs, bExactMatch);
	if (!PhysicsNode)
	{
		UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: physics node not present | Node=%s"),
			*GetNameSafe(PhysicsNode));
		return;
	}

	FString ResolvedPath;
	FString ErrorMessage;
	UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: physics node active | OverridePath=%s | RawPath=%s"),
		PhysicsNode->bOverride_PhysicsConfigJsonPath ? TEXT("true") : TEXT("false"),
		*PhysicsNode->PhysicsConfigJsonPath);
	FString PhysicsConfigPath = PhysicsNode->PhysicsConfigJsonPath;
	if (PhysicsConfigPath.IsEmpty())
	{
		const FString FallbackPhysicsConfigPath = ResolvePhysicsConfigPathFromJobConfig(InJobCopy);
		if (!FallbackPhysicsConfigPath.IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("MovieGraphSimConfigBridge: physics graph node path missing; falling back to primary config path %s"), *FallbackPhysicsConfigPath);
			PhysicsConfigPath = FallbackPhysicsConfigPath;
		}
	}
	if (!FManagedPhysicsConfigJson::TryLoadFromFile(PhysicsConfigPath, LoadedConfig, ResolvedPath, ErrorMessage))
	{
		UE_LOG(LogTemp, Error, TEXT("MovieGraphPhysicsConfigSettingNode: %s"), *ErrorMessage);
		Pipeline->RequestShutdown(true);
		return;
	}

	for (const FManagedPhysicsFrameConfig& FrameConfig : LoadedConfig.ConfigOnFrame)
	{
		FrameConfigLookup.Add(FrameConfig.Frame, FrameConfig);
	}

	UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: physics config parsed | ResolvedPath=%s | InitGravity=%.3fG | FrameOverrides=%d"),
		*ResolvedPath,
		LoadedConfig.InitConfig.GravityMultiplier,
		FrameConfigLookup.Num());

	if (!ResolvePhysicsController())
	{
		UE_LOG(LogTemp, Error, TEXT("MovieGraphPhysicsConfigSettingNode: no PhysicsSettingsController found in world."));
		Pipeline->RequestShutdown(true);
		return;
	}

	bInitialPhysicsConfigApplied = ApplyManagedSettings(LoadedConfig.InitConfig, INDEX_NONE);
	PhysicsTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UMovieGraphSimConfigBridgeScript::HandlePhysicsTicker));

	UE_LOG(LogTemp, Log, TEXT("MovieGraphPhysicsConfigSettingNode: loaded %s"), *ResolvedPath);
}

bool UMovieGraphSimConfigBridgeScript::HandlePhysicsTicker(float DeltaTime)
{
	UMovieGraphPipeline* Pipeline = CachedPipeline.Get();
	if (!Pipeline)
	{
		return false;
	}

	if (Pipeline->GetPipelineState() != EMovieRenderPipelineState::ProducingFrames) return true;
	{
		// Sequencer may spawn/replace runtime instances after OnJobStart.
		// Validate those instances continuously, never just the editor templates.
		const bool bWasAttached = bCameraProxiesAttached;
		bCameraProxiesAttached = AttachCameraProxies();
		if (!bCameraProxiesAttached && ++CameraBindingAttempts > 120)
		{
			UE_LOG(LogTemp, Error, TEXT("FactoryCameraRepair: binding deadline exceeded; render rejected"));
			Pipeline->RequestShutdown(true);
			return false;
		}
		if (bWasAttached && !bCameraProxiesAttached)
		{
			UE_LOG(LogTemp, Error, TEXT("FactoryCameraRepair: runtime binding lost; render rejected"));
			Pipeline->RequestShutdown(true);
			return false;
		}
	}
	if (CameraRepair.IsValid() && CameraRepair->HasStructuralFailure())
	{
		UE_LOG(LogTemp, Error, TEXT("FactoryCameraRepair: camera/FP mesh structure invalid; render rejected"));
		Pipeline->RequestShutdown(true);
		return false;
	}

	if (!Pipeline->GetTimeStepInstance())
	{
		return true;
	}

	const FMovieGraphTimeStepData& TimeStepData = Pipeline->GetTimeStepInstance()->GetCalculatedTimeData();
	if (TimeStepData.OutputFrameNumber < 0)
	{
		return true;
	}

	if (!bInitialPhysicsConfigApplied)
	{
		bInitialPhysicsConfigApplied = ApplyManagedSettings(LoadedConfig.InitConfig, INDEX_NONE);
	}

	if (LastAppliedOutputFrameNumber == TimeStepData.OutputFrameNumber)
	{
		return true;
	}

	LastAppliedOutputFrameNumber = TimeStepData.OutputFrameNumber;
	ApplyPhysicsConfigForFrame(TimeStepData.OutputFrameNumber);
	return true;
}

bool UMovieGraphSimConfigBridgeScript::AttachCameraProxies()
{
	UMovieGraphPipeline* Pipeline = CachedPipeline.Get();
	UWorld* World = Pipeline ? Pipeline->GetWorld() : nullptr;
	if (!World)
	{
		return false;
	}

	ACharacter* ReplayCharacter = nullptr;
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		if (It->FindComponentByClass<UInputReplayerComponent>())
		{
			ReplayCharacter = *It;
			break;
		}
	}
	if (!ReplayCharacter)
	{
		return false;
	}

	static const TCHAR* LogicalCameraNames[] = {
		TEXT("FW_Camera"), TEXT("BK_Camera"), TEXT("LF_Camera"), TEXT("RT_Camera"),
		TEXT("FP_Camera"), TEXT("TP_Camera"), TEXT("FL_Camera"), TEXT("FR_Camera")
	};

	TMap<FString, UCameraComponent*> CharacterCameras;
	TArray<UCameraComponent*> CameraComponents;
	ReplayCharacter->GetComponents<UCameraComponent>(CameraComponents);
	for (UCameraComponent* CameraComponent : CameraComponents)
	{
		if (CameraComponent)
		{
			CharacterCameras.Add(CameraComponent->GetName(), CameraComponent);
		}
	}

	TMap<FName, AFactoryRenderCamera*> Proxies;
	TArray<FName> ExpectedNames;
	for (TActorIterator<AFactoryRenderCamera> It(World); It; ++It)
	{
		if (!It->ActorHasTag(TEXT("SequencerActor"))) continue;
		TArray<FName> DeclaredNames = It->ExpectedLogicalCameraNames;
		if (DeclaredNames.IsEmpty()) for (const TCHAR* Name : LogicalCameraNames) DeclaredNames.Add(FName(Name));
		if (ExpectedNames.IsEmpty()) ExpectedNames = DeclaredNames;
		TSet<FName> UniqueNames;
		for (FName Name : DeclaredNames) UniqueNames.Add(Name);
		if (DeclaredNames != ExpectedNames || UniqueNames.Num() != DeclaredNames.Num() || !DeclaredNames.Contains(It->LogicalCameraName))
		{
			Pipeline->RequestShutdown(true);
			return false;
		}
		if (It->LogicalCameraName.IsNone() || Proxies.Contains(It->LogicalCameraName))
		{
			UE_LOG(LogTemp, Error, TEXT("FactoryCameraRepair: missing/duplicate semantic proxy identity"));
			Pipeline->RequestShutdown(true);
			return false;
		}
		Proxies.Add(It->LogicalCameraName, *It);
	}
	if (ExpectedNames.IsEmpty() || Proxies.Num() != ExpectedNames.Num()) return false;
	int32 AttachedCount = 0;
	for (int32 CameraIndex = 0; CameraIndex < UE_ARRAY_COUNT(LogicalCameraNames); ++CameraIndex)
	{
		if (!ExpectedNames.Contains(FName(LogicalCameraNames[CameraIndex]))) continue;
		UCameraComponent* const* TargetCamera = CharacterCameras.Find(LogicalCameraNames[CameraIndex]);
		if (!TargetCamera || !*TargetCamera)
		{
			continue;
		}

		const FString ProxyLabel = LogicalCameraNames[CameraIndex];
		AFactoryRenderCamera* ProxyActor = Proxies.FindRef(FName(LogicalCameraNames[CameraIndex]));
		if (!ProxyActor)
		{
			continue;
		}

		if (ProxyActor->GetAttachParentActor() != ReplayCharacter
			|| ProxyActor->GetRootComponent()->GetAttachParent() != *TargetCamera)
		{
			ProxyActor->AttachToComponent(*TargetCamera, FAttachmentTransformRules::SnapToTargetNotIncludingScale);
			UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: attached %s to %s"), *ProxyLabel, LogicalCameraNames[CameraIndex]);
		}
		// Keep intrinsics tied to the same semantic source as extrinsics.
		UCameraComponent* RenderCamera = ProxyActor->GetCameraComponent();
		if (!RenderCamera) return false;
		RenderCamera->SetFieldOfView((*TargetCamera)->FieldOfView);
		RenderCamera->SetAspectRatio((*TargetCamera)->AspectRatio);
		RenderCamera->SetProjectionMode((*TargetCamera)->ProjectionMode);
		RenderCamera->SetOrthoWidth((*TargetCamera)->OrthoWidth);
		++AttachedCount;
	}
	if (AttachedCount != ExpectedNames.Num()) return false;
	if (!CameraRepair.IsValid())
	{
		UFactoryCameraRepairComponent* Repair = NewObject<UFactoryCameraRepairComponent>(ReplayCharacter);
		ReplayCharacter->AddInstanceComponent(Repair);
		Repair->RegisterComponent();
		CameraRepair = Repair;
		if (!Repair->Initialize(ReplayCharacter, ExpectedNames))
		{
			Pipeline->RequestShutdown(true);
			return false;
		}
	}
	if (!bCameraProxiesAttached) UE_LOG(LogTemp, Log, TEXT("FactoryCameraRepair: runtime semantic binding verified %d/%d"), AttachedCount, ExpectedNames.Num());
	return true;
}

bool UMovieGraphSimConfigBridgeScript::ApplyPhysicsConfigForFrame(int32 OutputFrameNumber)
{
	const FManagedPhysicsFrameConfig* FrameConfig = FrameConfigLookup.Find(OutputFrameNumber);
	if (!FrameConfig)
	{
		return false;
	}

	return ApplyManagedSettings(FrameConfig->PhysicalConfig, OutputFrameNumber);
}

bool UMovieGraphSimConfigBridgeScript::ApplyManagedSettings(const FManagedPhysicsSettings& InSettings, int32 OutputFrameNumber)
{
	APhysicsSettingsController* Controller = ResolvePhysicsController();
	if (!Controller)
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSimConfigBridge: cannot apply physics config at frame %d because controller is missing"), OutputFrameNumber);
		return false;
	}

	Controller->SetGraphics(InSettings);
	UE_LOG(LogTemp, Log, TEXT("MovieGraphPhysicsConfigSettingNode: applied physics config at frame %d (gravity %.3fG)."),
		OutputFrameNumber,
		InSettings.GravityMultiplier);
	return true;
}

APhysicsSettingsController* UMovieGraphSimConfigBridgeScript::ResolvePhysicsController()
{
	if (APhysicsSettingsController* ExistingController = CachedPhysicsController.Get())
	{
		UE_LOG(LogTemp, Verbose, TEXT("MovieGraphSimConfigBridge: using cached physics controller %s"), *GetNameSafe(ExistingController));
		return ExistingController;
	}

	UMovieGraphPipeline* Pipeline = CachedPipeline.Get();
	UWorld* World = Pipeline ? Pipeline->GetWorld() : nullptr;
	if (!World)
	{
		return nullptr;
	}

	for (TActorIterator<APhysicsSettingsController> It(World); It; ++It)
	{
		CachedPhysicsController = *It;
		UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: found physics controller %s"), *GetNameSafe(*It));
		return *It;
	}

	UE_LOG(LogTemp, Warning, TEXT("MovieGraphSimConfigBridge: no physics controller found in world %s"), *GetNameSafe(World));
	return nullptr;
}

UMovieGraphPipeline* UMovieGraphSimConfigBridgeScript::ResolvePipelineForJob(UMoviePipelineExecutorJob* InJobCopy) const
{
	for (TObjectIterator<UMovieGraphPipeline> It; It; ++It)
	{
		if (It->GetCurrentJob() == InJobCopy)
		{
			return *It;
		}
	}

	return nullptr;
}

void UMovieGraphSimConfigBridgeScript::ResetPhysicsState()
{
	LoadedConfig = FManagedPhysicsSequenceConfig();
	FrameConfigLookup.Reset();
	CachedPhysicsController.Reset();
	LastAppliedOutputFrameNumber = INDEX_NONE;
	bInitialPhysicsConfigApplied = false;
}

FString UMovieGraphSimConfigBridgeScript::ResolveReplayCsvPathFromNode(const UMovieGraphReplaySequenceSettingNode* InNode)
{
	return InNode ? InNode->ResolveReplayCsvPath() : FString();
}

FString UMovieGraphSimConfigBridgeScript::ResolvePhysicsConfigPathFromJobConfig(const UMoviePipelineExecutorJob* InJobCopy)
{
	if (!InJobCopy)
	{
		return FString();
	}

	const UMoviePipelinePrimaryConfig* PrimaryConfig = InJobCopy->GetConfiguration();
	if (!PrimaryConfig)
	{
		return FString();
	}

	const UMoviePipelinePhysicsConfigSetting* PhysicsSetting = PrimaryConfig->FindSetting<UMoviePipelinePhysicsConfigSetting>();
	if (!PhysicsSetting || !PhysicsSetting->bEnablePhysicsConfig)
	{
		return FString();
	}

	return PhysicsSetting->ResolvePhysicsConfigJsonPath();
}

bool UMovieGraphSimConfigBridgeScript::TryStartReplayOverride(UMovieGraphPipeline* InPipeline, const FString& ResolvedCsvPath, const FString& RawSequenceOutputPath)
{
	if (!InPipeline)
	{
		return false;
	}

	UWorld* World = InPipeline->GetWorld();
	if (!World)
	{
		return false;
	}

	for (TActorIterator<AReplayBatchController> It(World); It; ++It)
	{
		UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: trying replay controller %s with csv %s"), *GetNameSafe(*It), *ResolvedCsvPath);
		It->bRecordRawSequenceData = true;
		It->SetRawSequenceOutputPathOverride(RawSequenceOutputPath);
		if (It->StartReplayFromCsv(ResolvedCsvPath))
		{
			UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: replay started via controller %s"), *GetNameSafe(*It));
			return true;
		}
	}

	UE_LOG(LogTemp, Error, TEXT("MovieGraphSimConfigBridge: no replay controller accepted csv %s; raw replay is required"), *ResolvedCsvPath);
	return false;
}

bool UMovieGraphSimConfigBridgeScript::TryStartReplayDirectly(UWorld* InWorld, const FString& ResolvedCsvPath)
{
	if (!InWorld)
	{
		return false;
	}

	ACharacter* Character = nullptr;
	UInputReplayerComponent* Replayer = nullptr;
	for (TActorIterator<ACharacter> It(InWorld); It; ++It)
	{
		if (UInputReplayerComponent* CandidateReplayer = It->FindComponentByClass<UInputReplayerComponent>())
		{
			Character = *It;
			Replayer = CandidateReplayer;
			break;
		}
	}

	if (!Character)
	{
		Character = UGameplayStatics::GetPlayerCharacter(InWorld, 0);
	}

	if (!Replayer && Character)
	{
		Replayer = Character->FindComponentByClass<UInputReplayerComponent>();
	}

	if (!Replayer)
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSimConfigBridge: direct replay start failed because no InputReplayerComponent was found"));
		return false;
	}

	Replayer->StopReplay();
	if (!Replayer->LoadFromCSV(ResolvedCsvPath))
	{
		UE_LOG(LogTemp, Warning, TEXT("MovieGraphSimConfigBridge: direct replay load failed for %s"), *ResolvedCsvPath);
		return false;
	}

	Replayer->StartReplay();
	UE_LOG(LogTemp, Log, TEXT("MovieGraphSimConfigBridge: direct replay started from %s on %s"), *ResolvedCsvPath, *GetNameSafe(Replayer->GetOwner()));
	return true;
}
