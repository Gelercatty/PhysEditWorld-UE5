#include "Replay/ReplayBatchController.h"

#include "Cameras/MonitorCameraActor.h"
#include "Input/FInputFrame.h"
#include "Input/InputRecorderComponent.h"
#include "Input/InputReplayerComponent.h"
#include "Physics/PhysicsSettingsController.h"
#include "Paths/FactoryPathUtils.h"
#include "Viewport/FactoryViewportStatus.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/DateTime.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/Archive.h"

namespace
{
	FString FormatReplayTime(const float InSeconds)
	{
		const int32 TotalCentiseconds = FMath::Max(0, FMath::RoundToInt(InSeconds * 100.0f));
		const int32 Hours = TotalCentiseconds / 360000;
		const int32 Minutes = (TotalCentiseconds / 6000) % 60;
		const int32 Seconds = (TotalCentiseconds / 100) % 60;
		const int32 Centiseconds = TotalCentiseconds % 100;
		return Hours > 0
			? FString::Printf(TEXT("%02d:%02d:%02d.%02d"), Hours, Minutes, Seconds, Centiseconds)
			: FString::Printf(TEXT("%02d:%02d.%02d"), Minutes, Seconds, Centiseconds);
	}

	FString MakeReplayDisplayPath(const FString& InputPath, const FString& FullPath)
	{
		FString RelativePath;
		if (FFactoryPathUtils::TryConvertAbsolutePathToRelativeUnderRoot(
			FullPath,
			FFactoryPathUtils::GetRecordedInputsRootDirectory(),
			RelativePath))
		{
			return FFactoryPathUtils::NormalizeReplayCsvPath(RelativePath);
		}

		const FString NormalizedInput = FFactoryPathUtils::NormalizeReplayCsvPath(InputPath);
		return FPaths::IsRelative(NormalizedInput)
			? NormalizedInput
			: FPaths::GetCleanFilename(FullPath);
	}

	void EnsureReplayControllerPossessesTarget(APlayerController* PlayerController, UInputReplayerComponent* ReplayerComp)
	{
		if (!PlayerController || !ReplayerComp)
		{
			return;
		}

		APawn* TargetPawn = Cast<APawn>(ReplayerComp->GetOwner());
		if (!TargetPawn)
		{
			UE_LOG(LogTemp, Warning, TEXT("ReplayBatch: replayer owner %s is not a pawn, cannot possess"), *GetNameSafe(ReplayerComp->GetOwner()));
			return;
		}

		if (PlayerController->GetPawn() == TargetPawn)
		{
			UE_LOG(LogTemp, Log, TEXT("ReplayBatch: player controller %s already possesses %s"), *GetNameSafe(PlayerController), *GetNameSafe(TargetPawn));
			return;
		}

		PlayerController->Possess(TargetPawn);
		UE_LOG(LogTemp, Log, TEXT("ReplayBatch: player controller %s now possesses %s"), *GetNameSafe(PlayerController), *GetNameSafe(TargetPawn));
	}
}

AReplayBatchController::AReplayBatchController()
{
	PrimaryActorTick.bCanEverTick = true;
}

void AReplayBatchController::BeginPlay()
{
	Super::BeginPlay();

	for (TActorIterator<APhysicsSettingsController> It(GetWorld()); It; ++It)
	{
		PhysicsSettingsController = *It;
		break;
	}

	if (ACharacter* Char = UGameplayStatics::GetPlayerCharacter(this, 0))
	{
		ReplayerComp = Char->FindComponentByClass<UInputReplayerComponent>();
		RecorderComp = Char->FindComponentByClass<UInputRecorderComponent>();
		SpawnLocation = Char->GetActorLocation();
		SpawnRotation = Char->GetActorRotation();
	}

	CachedPlayerController = UGameplayStatics::GetPlayerController(this, 0);
	if (CachedPlayerController && CachedPlayerController->InputComponent)
	{
		CachedPlayerController->InputComponent->BindKey(EKeys::Y, IE_Pressed, this, &AReplayBatchController::OnYPressed);
		CachedPlayerController->InputComponent->BindKey(EKeys::U, IE_Pressed, this, &AReplayBatchController::OnUPressed);
		CachedPlayerController->InputComponent->BindKey(EKeys::M, IE_Pressed, this, &AReplayBatchController::OnMPressed);
	}

	if (bReplayEnabled)
	{
		EnsureMonitorCamera();
		SetMonitorViewActive(true);
	}

	UE_LOG(LogTemp, Log, TEXT("ReplayBatch: ready | Enabled=%s | AutoAdvance=%s | RecordRaw=%s | Entries=%d | Replayer=%s | Recorder=%s | PhysicsController=%s"),
		bReplayEnabled ? TEXT("true") : TEXT("false"),
		bAutoAdvance ? TEXT("true") : TEXT("false"),
		bRecordRawSequenceData ? TEXT("true") : TEXT("false"),
		ReplayQueue.Num(),
		ReplayerComp ? TEXT("OK") : TEXT("Missing"),
		RecorderComp ? TEXT("OK") : TEXT("Missing"),
		PhysicsSettingsController ? TEXT("OK") : TEXT("Missing"));
	for (int32 EntryIndex = 0; EntryIndex < ReplayQueue.Num(); ++EntryIndex)
	{
		const FReplayEntry& Entry = ReplayQueue[EntryIndex];
		UE_LOG(LogTemp, Log, TEXT("ReplayBatch: queued entry [%d/%d] | Csv=%s | Gravity=%.3fG"),
			EntryIndex + 1,
			ReplayQueue.Num(),
			*Entry.CSVPath,
			Entry.PhysicsSettings.GravityMultiplier);
	}

	FTimerHandle TimerHandle;
	if (bReplayEnabled && ReplayQueue.Num() > 0)
	{
		GetWorld()->GetTimerManager().SetTimer(TimerHandle, this, &AReplayBatchController::StartBatchReplay, 0.1f, false);
	}
}

void AReplayBatchController::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	UpdateViewportOverlay();
	UpdateMonitorCamera(DeltaTime);

	if (bRecordRawSequenceData && ReplayerComp)
	{
		if (ReplayerComp->bIsReplaying)
		{
			if (!bRawSequenceRecordingActive)
			{
				StartRawSequenceRecording(ActiveReplayCsvPath);
			}
			RecordRawSequenceFrame(DeltaTime);
		}
		else if (bRawSequenceRecordingActive)
		{
			FinalizeRawSequenceRecording();
		}
	}

	if (!bBatchRunning || !ReplayerComp)
	{
		return;
	}

	if (bAutoAdvance && !ReplayerComp->bIsReplaying)
	{
		FinalizeRawSequenceRecording();
		StartNextReplay();
	}
}

void AReplayBatchController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FinalizeRawSequenceRecording();
	Super::EndPlay(EndPlayReason);
}

void AReplayBatchController::OnYPressed()
{
	StartBatchReplay();
}

void AReplayBatchController::StartBatchReplay()
{
	if (!bReplayEnabled)
	{
		UE_LOG(LogTemp, Log, TEXT("ReplayBatch: replay disabled in recording mode"));
		return;
	}

	if (bBatchRunning)
	{
		UE_LOG(LogTemp, Warning, TEXT("ReplayBatch: already running"));
		return;
	}

	if (!ReplayerComp)
	{
		ACharacter* FoundChar = UGameplayStatics::GetPlayerCharacter(this, 0);
		if (!FoundChar)
		{
			for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
			{
				FoundChar = *It;
				UE_LOG(LogTemp, Log, TEXT("ReplayBatch: found character %s by iteration"), *FoundChar->GetName());
				break;
			}
		}

		if (FoundChar)
		{
			ReplayerComp = FoundChar->FindComponentByClass<UInputReplayerComponent>();
			SpawnLocation = FoundChar->GetActorLocation();
			SpawnRotation = FoundChar->GetActorRotation();
		}
	}

	if (!PhysicsSettingsController)
	{
		for (TActorIterator<APhysicsSettingsController> It(GetWorld()); It; ++It)
		{
			PhysicsSettingsController = *It;
			break;
		}
	}

	if (!CachedPlayerController)
	{
		CachedPlayerController = UGameplayStatics::GetPlayerController(this, 0);
	}

	if (!ReplayerComp)
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayBatch: InputReplayerComponent not found"));
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("ReplayBatch: StartBatchReplay requested | QueueEntries=%d | PhysicsController=%s"),
		ReplayQueue.Num(),
		*GetNameSafe(PhysicsSettingsController));

	EnsureReplayControllerPossessesTarget(CachedPlayerController, ReplayerComp);
	UE_LOG(LogTemp, Log, TEXT("ReplayBatch: StartBatchReplay | Controller=%s | ControlledPawn=%s | ReplayerOwner=%s"),
		*GetNameSafe(CachedPlayerController),
		CachedPlayerController ? *GetNameSafe(CachedPlayerController->GetPawn()) : TEXT("None"),
		*GetNameSafe(ReplayerComp->GetOwner()));

	EnsureMonitorCamera();

	CurrentIndex = -1;
	ActiveReplayCsvPath.Reset();
	bBatchRunning = true;
	StartNextReplay();
}

bool AReplayBatchController::StartReplayFromCsv(const FString& InCsvPath)
{
	if (!ReplayerComp)
	{
		ACharacter* FoundChar = UGameplayStatics::GetPlayerCharacter(this, 0);
		if (!FoundChar)
		{
			for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
			{
				FoundChar = *It;
				UE_LOG(LogTemp, Log, TEXT("ReplayBatch: found character %s by iteration"), *FoundChar->GetName());
				break;
			}
		}

		if (FoundChar)
		{
			ReplayerComp = FoundChar->FindComponentByClass<UInputReplayerComponent>();
			SpawnLocation = FoundChar->GetActorLocation();
			SpawnRotation = FoundChar->GetActorRotation();
		}
	}

	if (!CachedPlayerController)
	{
		CachedPlayerController = UGameplayStatics::GetPlayerController(this, 0);
	}

	if (!ReplayerComp)
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayBatch: InputReplayerComponent not found"));
		return false;
	}

	const FString FullPath = FPaths::FileExists(InCsvPath)
		? InCsvPath
		: FFactoryPathUtils::ResolveReplayCsvPath(InCsvPath);

	UE_LOG(LogTemp, Log, TEXT("ReplayBatch: StartReplayFromCsv | Input=%s | Resolved=%s | Exists=%s"),
		*InCsvPath,
		*FullPath,
		FPaths::FileExists(FullPath) ? TEXT("true") : TEXT("false"));

	if (!FPaths::FileExists(FullPath))
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayBatch: replay csv not found %s"), *FullPath);
		return false;
	}

	bReplayEnabled = true;
	bBatchRunning = false;
	CurrentIndex = -1;
	ReplayQueue.Reset();
	ActiveReplayCsvPath.Reset();
	FinalizeRawSequenceRecording();

	ResetReplayCharacterToSpawn();

	EnsureMonitorCamera();
	SetMonitorViewActive(bMonitorViewActive);
	EnsureReplayControllerPossessesTarget(CachedPlayerController, ReplayerComp);

	ReplayerComp->StopReplay();
	if (!ReplayerComp->LoadFromCSV(FullPath))
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayBatch: failed to load replay csv %s"), *FullPath);
		return false;
	}

	ReplayerComp->StartReplay();
	ActiveReplayCsvPath = MakeReplayDisplayPath(InCsvPath, FullPath);
	if (bRecordRawSequenceData)
	{
		StartRawSequenceRecording(FullPath);
	}
	UE_LOG(LogTemp, Log, TEXT("ReplayBatch: replay override started from %s"), *FullPath);
	return true;
}

void AReplayBatchController::SetRawSequenceOutputPathOverride(const FString& InOutputPath)
{
	RawSequenceOutputPathOverride = InOutputPath.IsEmpty()
		? FString()
		: FPaths::ConvertRelativePathToFull(InOutputPath);
}

void AReplayBatchController::FinishRawSequenceRecording()
{
	FinalizeRawSequenceRecording();
}

void AReplayBatchController::OnUPressed()
{
	if (!bBatchRunning)
	{
		return;
	}

	UE_LOG(LogTemp, Log, TEXT("ReplayBatch: skip current entry"));
	if (ReplayerComp)
	{
		ReplayerComp->StopReplay();
	}

	FinalizeRawSequenceRecording();
	StartNextReplay();
}

void AReplayBatchController::OnMPressed()
{
	if (!bReplayEnabled)
	{
		return;
	}

	SetMonitorViewActive(!bMonitorViewActive);
}

void AReplayBatchController::StartNextReplay()
{
	CurrentIndex++;

	if (CurrentIndex >= ReplayQueue.Num())
	{
		bBatchRunning = false;
		FinalizeRawSequenceRecording();
		UE_LOG(LogTemp, Log, TEXT("ReplayBatch: finished all %d entries"), ReplayQueue.Num());
		return;
	}

	const FReplayEntry& Entry = ReplayQueue[CurrentIndex];

	ResetReplayCharacterToSpawn();

	if (PhysicsSettingsController)
	{
		PhysicsSettingsController->ApplyPhysicsSettings(Entry.PhysicsSettings);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("ReplayBatch: no PhysicsSettingsController available for entry [%d/%d]"), CurrentIndex + 1, ReplayQueue.Num());
	}

	EnsureMonitorCamera();
	if (MonitorCamera)
	{
		MonitorCamera->SyncToReferenceTransform(SpawnLocation + FVector(-300.0f, 0.0f, 220.0f), FRotator(-15.0f, SpawnRotation.Yaw, 0.0f));
	}

	const FString NormalizedCsvPath = FFactoryPathUtils::NormalizeReplayCsvPath(Entry.CSVPath);
	const FString FullPath = FFactoryPathUtils::ResolveReplayCsvPath(Entry.CSVPath);
	if (ReplayerComp && ReplayerComp->LoadFromCSV(FullPath))
	{
		EnsureReplayControllerPossessesTarget(CachedPlayerController, ReplayerComp);
		SetMonitorViewActive(bMonitorViewActive);
		ReplayerComp->StartReplay();
		ActiveReplayCsvPath = NormalizedCsvPath;

		if (bRecordRawSequenceData)
		{
			StartRawSequenceRecording(FullPath);
		}

		UE_LOG(LogTemp, Log, TEXT("ReplayBatch: [%d/%d] replay %s (physics gravity %.3fG)"),
			CurrentIndex + 1, ReplayQueue.Num(), *NormalizedCsvPath, Entry.PhysicsSettings.GravityMultiplier);
	}
	else
	{
		FinalizeRawSequenceRecording();
		UE_LOG(LogTemp, Warning, TEXT("ReplayBatch: skip %s (missing or load failed) | Resolved=%s | Exists=%s | Replayer=%s"),
			*NormalizedCsvPath,
			*FullPath,
			FPaths::FileExists(FullPath) ? TEXT("true") : TEXT("false"),
			*GetNameSafe(ReplayerComp));
		StartNextReplay();
	}
}

void AReplayBatchController::StartRawSequenceRecording(const FString& FullCsvPath)
{
	FinalizeRawSequenceRecording();

	const FString LevelName = SanitizeFileNamePart(FPackageName::GetShortName(GetWorld()->GetOutermost()->GetName()));
	FString InputSequenceId = ReplayerComp ? ReplayerComp->GetLoadedSequenceId() : FString();
	if (InputSequenceId.IsEmpty())
	{
		InputSequenceId = FPaths::GetBaseFilename(FullCsvPath);
	}
	InputSequenceId = SanitizeFileNamePart(InputSequenceId);

	const FString RecordId = BuildRawSequenceRecordId();
	const FString Directory = RawSequenceOutputPathOverride.IsEmpty()
		? FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RecordedRawSequence"))
		: FPaths::GetPath(RawSequenceOutputPathOverride);
	IFileManager::Get().MakeDirectory(*Directory, true);

	const FString FinalOutputPath = RawSequenceOutputPathOverride.IsEmpty()
		? Directory / FString::Printf(TEXT("%s_%s_%s.csv"), *LevelName, *InputSequenceId, *RecordId)
		: RawSequenceOutputPathOverride;
	ActiveRawSequencePath = RawSequenceOutputPathOverride.IsEmpty()
		? FinalOutputPath
		: FinalOutputPath + TEXT(".part");
	if (!RawSequenceOutputPathOverride.IsEmpty())
	{
		IFileManager::Get().Delete(*ActiveRawSequencePath, false, true);
	}
	RawSequenceWriter.Reset(IFileManager::Get().CreateFileWriter(*ActiveRawSequencePath));
	if (!RawSequenceWriter)
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayBatch: failed to create raw sequence file %s"), *ActiveRawSequencePath);
		ActiveRawSequencePath.Reset();
		return;
	}

	const FString Header = BuildRawSequenceHeader();
	FTCHARToUTF8 HeaderUtf8(*Header);
	RawSequenceWriter->Serialize((UTF8CHAR*)HeaderUtf8.Get(), HeaderUtf8.Length());
	bRawSequenceRecordingActive = true;

	UE_LOG(LogTemp, Log, TEXT("ReplayBatch: raw sequence recording started %s"), *ActiveRawSequencePath);
}

void AReplayBatchController::RecordRawSequenceFrame(float DeltaTime)
{
	if (!bRawSequenceRecordingActive || !RawSequenceWriter || !ReplayerComp)
	{
		return;
	}

	FInputFrame InputFrame;
	if (!ReplayerComp->GetCurrentReplayFrame(InputFrame))
	{
		return;
	}

	const ACharacter* Character = Cast<ACharacter>(ReplayerComp->GetOwner());
	if (!Character)
	{
		return;
	}

	const FString Row = BuildRawSequenceRow(InputFrame, Character, DeltaTime);
	FTCHARToUTF8 RowUtf8(*Row);
	RawSequenceWriter->Serialize((UTF8CHAR*)RowUtf8.Get(), RowUtf8.Length());
}

void AReplayBatchController::FinalizeRawSequenceRecording()
{
	const FString CompletedOutputPath = RawSequenceOutputPathOverride.IsEmpty()
		? ActiveRawSequencePath
		: RawSequenceOutputPathOverride;
	if (RawSequenceWriter)
	{
		RawSequenceWriter->Close();
		RawSequenceWriter.Reset();
	}

	if (bRawSequenceRecordingActive)
	{
		if (!RawSequenceOutputPathOverride.IsEmpty()
			&& !IFileManager::Get().Move(*RawSequenceOutputPathOverride, *ActiveRawSequencePath, true, true))
		{
			UE_LOG(LogTemp, Error, TEXT("ReplayBatch: failed to finalize raw sequence file %s -> %s"), *ActiveRawSequencePath, *RawSequenceOutputPathOverride);
		}
		else
		{
			UE_LOG(LogTemp, Log, TEXT("ReplayBatch: raw sequence recording saved %s"), *CompletedOutputPath);
		}
	}

	ActiveRawSequencePath.Reset();
	bRawSequenceRecordingActive = false;
}

FString AReplayBatchController::BuildRawSequenceHeader() const
{
	return TEXT("replay_frame,replay_time_seconds,delta_seconds,input_action,input_trigger,input_value_x,input_value_y,input_value_z,input_keys,character_px,character_py,character_pz,character_vx,character_vy,character_vz,character_speed,character_is_grounded,world_gravity_z,world_gravity_set,time_dilation,min_global_time_dilation,max_global_time_dilation,demo_play_time_dilation,world_to_meters\n");
}

FString AReplayBatchController::BuildRawSequenceRow(const FInputFrame& InputFrame, const ACharacter* Character, float DeltaTime) const
{
	FString InputKeys = FString::Join(InputFrame.KeyNames, TEXT("+"));
	const FString InputAction = InputFrame.ActionName;
	const FVector Position = Character->GetActorLocation();
	const FVector Velocity = Character->GetVelocity();
	const float Speed = Velocity.Size();

	bool bIsGrounded = false;
	if (const UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
	{
		bIsGrounded = Movement->IsMovingOnGround();
	}

	float WorldGravityZ = 0.0f;
	bool bWorldGravitySet = false;
	float TimeDilation = 1.0f;
	float MinGlobalTimeDilation = 0.0f;
	float MaxGlobalTimeDilation = 0.0f;
	float DemoPlayTimeDilation = 1.0f;
	float WorldToMeters = 100.0f;

	if (const AWorldSettings* WorldSettings = GetWorld() ? GetWorld()->GetWorldSettings() : nullptr)
	{
		WorldGravityZ = WorldSettings->WorldGravityZ;
		bWorldGravitySet = WorldSettings->bWorldGravitySet;
		TimeDilation = WorldSettings->TimeDilation;
		MinGlobalTimeDilation = WorldSettings->MinGlobalTimeDilation;
		MaxGlobalTimeDilation = WorldSettings->MaxGlobalTimeDilation;
		DemoPlayTimeDilation = WorldSettings->DemoPlayTimeDilation;
		WorldToMeters = WorldSettings->WorldToMeters;
	}

	return FString::Printf(
		TEXT("%d,%.6f,%.6f,%s,%d,%.6f,%.6f,%.6f,%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%.6f,%d,%.6f,%.6f,%.6f,%.6f,%.6f\n"),
		InputFrame.FrameIndex,
		InputFrame.TimeSeconds,
		DeltaTime,
		*InputAction,
		static_cast<int32>(InputFrame.TriggerEvent),
		InputFrame.Value.X,
		InputFrame.Value.Y,
		InputFrame.Value.Z,
		*InputKeys,
		Position.X, Position.Y, Position.Z,
		Velocity.X, Velocity.Y, Velocity.Z,
		Speed,
		bIsGrounded ? 1 : 0,
		WorldGravityZ,
		bWorldGravitySet ? 1 : 0,
		TimeDilation,
		MinGlobalTimeDilation,
		MaxGlobalTimeDilation,
		DemoPlayTimeDilation,
		WorldToMeters);
}

FString AReplayBatchController::BuildRawSequenceRecordId()
{
	++RawSequenceRecordCounter;
	const FString Timestamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	return FString::Printf(TEXT("%s_%03d"), *Timestamp, RawSequenceRecordCounter);
}

FString AReplayBatchController::SanitizeFileNamePart(const FString& InValue) const
{
	FString Sanitized = InValue;
	FPaths::MakeValidFileName(Sanitized, TEXT('_'));
	return Sanitized;
}

void AReplayBatchController::EnsureMonitorCamera()
{
	if (MonitorCamera || !GetWorld())
	{
		return;
	}

	FVector InitialLocation = SpawnLocation + FVector(-300.0f, 0.0f, 220.0f);
	FRotator InitialRotation = FRotator(-15.0f, SpawnRotation.Yaw, 0.0f);

	if (ACharacter* Character = Cast<ACharacter>(ReplayerComp ? ReplayerComp->GetOwner() : nullptr))
	{
		InitialLocation = Character->GetActorLocation() + Character->GetActorForwardVector() * -300.0f + FVector(0.0f, 0.0f, 220.0f);
		InitialRotation = FRotator(-15.0f, Character->GetActorRotation().Yaw, 0.0f);
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = TEXT("ReplayMonitorCamera");
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	MonitorCamera = GetWorld()->SpawnActor<AMonitorCameraActor>(AMonitorCameraActor::StaticClass(), InitialLocation, InitialRotation, SpawnParameters);
	if (MonitorCamera)
	{
#if WITH_EDITOR
		MonitorCamera->SetActorLabel(TEXT("ReplayMonitorCamera"));
#endif
		ApplyMonitorCameraTuning();
		UE_LOG(LogTemp, Log, TEXT("ReplayBatch: spawned monitor camera"));
	}
}

void AReplayBatchController::ApplyMonitorCameraTuning()
{
	if (!MonitorCamera)
	{
		return;
	}

	MonitorCamera->MoveSpeed = MonitorMoveSpeed;
	MonitorCamera->LookSpeed = MonitorLookSpeed;
	MonitorCamera->bInvertPitch = bMonitorInvertPitch;
}

void AReplayBatchController::UpdateMonitorCamera(float DeltaTime)
{
	if (!bReplayEnabled || !bMonitorViewActive || !MonitorCamera)
	{
		return;
	}

	if (!CachedPlayerController)
	{
		CachedPlayerController = UGameplayStatics::GetPlayerController(this, 0);
	}

	if (CachedPlayerController)
	{
		ApplyMonitorCameraTuning();
		MonitorCamera->ApplyPlayerInput(CachedPlayerController, DeltaTime);
	}
}

AActor* AReplayBatchController::ResolveReplayViewTarget() const
{
	if (ACharacter* Character = Cast<ACharacter>(ReplayerComp ? ReplayerComp->GetOwner() : nullptr))
	{
		return Character;
	}

	return UGameplayStatics::GetPlayerCharacter(this, 0);
}

void AReplayBatchController::ResetReplayCharacterToSpawn() const
{
	ACharacter* Character = UGameplayStatics::GetPlayerCharacter(this, 0);
	if (!Character)
	{
		Character = Cast<ACharacter>(ReplayerComp ? ReplayerComp->GetOwner() : nullptr);
	}

	if (!Character)
	{
		return;
	}

	Character->SetActorLocationAndRotation(SpawnLocation, SpawnRotation, false, nullptr, ETeleportType::TeleportPhysics);
	if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
	}
}

void AReplayBatchController::SetMonitorViewActive(bool bEnableMonitorView)
{
	if (!bReplayEnabled)
	{
		return;
	}

	bMonitorViewActive = bEnableMonitorView;

	if (!CachedPlayerController)
	{
		CachedPlayerController = UGameplayStatics::GetPlayerController(this, 0);
	}

	if (!CachedPlayerController)
	{
		return;
	}

	EnsureMonitorCamera();
	ApplyMonitorCameraTuning();

	AActor* ViewTarget = bMonitorViewActive ? static_cast<AActor*>(MonitorCamera) : ResolveReplayViewTarget();
	if (ViewTarget)
	{
		CachedPlayerController->SetViewTarget(ViewTarget);
		UE_LOG(LogTemp, Log, TEXT("ReplayBatch: switched view to %s"), bMonitorViewActive ? TEXT("monitor") : TEXT("character"));
	}
}

void AReplayBatchController::UpdateViewportOverlay() const
{
	if (!GEngine || !GetWorld() || !GetWorld()->IsGameWorld())
	{
		return;
	}

	bool bRecordingActive = false;
	float RecordingElapsedSeconds = 0.0f;
	if (RecorderComp)
	{
		bRecordingActive = RecorderComp->IsRecording();
		RecordingElapsedSeconds = RecorderComp->GetRecordingElapsedSeconds();
	}

	FString OverlayText = FFactoryViewportStatus::GetOverlayText(
		bRecordingActive,
		RecordingElapsedSeconds);

	if (FFactoryViewportStatus::GetMode() == EFactoryViewportMode::Replay)
	{
		const bool bHasLoadedReplay = ReplayerComp
			&& (!ActiveReplayCsvPath.IsEmpty() || !ReplayerComp->GetLoadedSequenceId().IsEmpty());
		if (bHasLoadedReplay)
		{
			const float DurationSeconds = FMath::Max(0.0f, ReplayerComp->GetLoadedReplayDurationSeconds());
			const float CurrentSeconds = DurationSeconds > KINDA_SMALL_NUMBER
				? FMath::Clamp(ReplayerComp->GetCurrentReplayTimeSeconds(), 0.0f, DurationSeconds)
				: FMath::Max(0.0f, ReplayerComp->GetCurrentReplayTimeSeconds());
			const float ProgressPercent = DurationSeconds > KINDA_SMALL_NUMBER
				? 100.0f * CurrentSeconds / DurationSeconds
				: 0.0f;
			const FString DisplayPath = !ActiveReplayCsvPath.IsEmpty()
				? ActiveReplayCsvPath
				: ReplayerComp->GetLoadedSequenceId() + TEXT(".csv");
			const FString ReplayState = ReplayerComp->bIsReplaying
				? TEXT("Playing")
				: (bBatchRunning ? TEXT("Switching") : TEXT("Finished"));

			FString QueuePosition = TEXT("Single");
			if (!ReplayQueue.IsEmpty())
			{
				const int32 DisplayIndex = FMath::Clamp(CurrentIndex + 1, 0, ReplayQueue.Num());
				QueuePosition = FString::Printf(TEXT("%d/%d"), DisplayIndex, ReplayQueue.Num());
			}

			OverlayText += FString::Printf(
				TEXT("\nCurrent Replay: [%s] %s | %s"),
				*QueuePosition,
				*ReplayState,
				*DisplayPath);
			OverlayText += FString::Printf(
				TEXT("\nReplay Progress: %s / %s (%.1f%%)"),
				*FormatReplayTime(CurrentSeconds),
				*FormatReplayTime(DurationSeconds),
				ProgressPercent);
		}
		else
		{
			OverlayText += FString::Printf(
				TEXT("\nCurrent Replay: Waiting | Queue: %d"),
				ReplayQueue.Num());
			OverlayText += TEXT("\nReplay Progress: 00:00.00 / -- (0.0%)");
		}
	}

	GEngine->AddOnScreenDebugMessage(
		0xFACADE,
		0.0f,
		FColor::Green,
		OverlayText,
		false);
}
