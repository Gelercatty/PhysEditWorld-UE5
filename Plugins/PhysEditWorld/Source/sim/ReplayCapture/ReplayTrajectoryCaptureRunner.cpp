#include "ReplayCapture/ReplayTrajectoryCaptureRunner.h"

#include "Algo/AllOf.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "Input/InputReplayerComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Replay/ReplayBatchController.h"
#include "Serialization/Archive.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	bool ReadStringField(const TSharedPtr<FJsonObject>& Object, const TCHAR* Field, FString& OutValue, FString& OutError)
	{
		if (!Object.IsValid() || !Object->TryGetStringField(Field, OutValue) || OutValue.IsEmpty())
		{
			OutError = FString::Printf(TEXT("missing required string field '%s'"), Field);
			return false;
		}
		return true;
	}
}

AReplayTrajectoryCaptureRunner::AReplayTrajectoryCaptureRunner()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics;
}

void AReplayTrajectoryCaptureRunner::BeginPlay()
{
	Super::BeginPlay();

	DisableInteractiveReplayControllers();
	if (!LoadPlan())
	{
		FinishRun(false, TEXT("failed to load capture plan"));
		return;
	}

	IFileManager::Get().MakeDirectory(*Plan.OutputDirectory, true);
	IFileManager::Get().MakeDirectory(*(Plan.OutputDirectory / TEXT("trajectories")), true);
	WriteRunStatus(TEXT("starting"), TEXT("capture plan loaded"));
	UE_LOG(LogTemp, Display, TEXT("ReplayCapture: plan loaded | Worker=%s | Level=%s | Sequences=%d | Output=%s"),
		*Plan.WorkerId,
		*Plan.LevelPath,
		Plan.Sequences.Num(),
		*Plan.OutputDirectory);
}

void AReplayTrajectoryCaptureRunner::Tick(const float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	if (State == ECaptureState::Finished)
	{
		return;
	}

	if (!Replayer || !Character || !PlayerController)
	{
		TargetWaitSeconds += DeltaSeconds;
		if (ResolveReplayTarget())
		{
			// A freshly registered component can tick later this frame. Start only
			// after the tick prerequisite is active so sample 0 records step 1.
			State = ECaptureState::ReadyForSequence;
		}
		else if (TargetWaitSeconds >= Plan.StartupTimeoutSeconds)
		{
			FinishRun(false, FString::Printf(
				TEXT("replay target unavailable after %.1f simulation seconds"),
				TargetWaitSeconds));
		}
		return;
	}

	if (State == ECaptureState::ReadyForSequence)
	{
		StartNextSequence();
		return;
	}

	if (State != ECaptureState::Replaying)
	{
		return;
	}

	ConsumeAppliedInputs();
	WriteTrajectorySample(DeltaSeconds);

	if (!Replayer->bIsReplaying)
	{
		FinishCurrentSequence(TEXT("completed"), TEXT("replay reached terminal marker"));
		State = ECaptureState::ReadyForSequence;
	}
}

void AReplayTrajectoryCaptureRunner::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	CloseTrajectoryWriter(false);
	Super::EndPlay(EndPlayReason);
}

bool AReplayTrajectoryCaptureRunner::LoadPlan()
{
	if (!FParse::Value(FCommandLine::Get(), TEXT("ReplayTrajectoryPlan="), PlanPath))
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: -ReplayTrajectoryPlan is required"));
		return false;
	}

	PlanPath = FPaths::ConvertRelativePathToFull(PlanPath);
	FString JsonText;
	if (!FFileHelper::LoadFileToString(JsonText, *PlanPath))
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: failed to read plan %s"), *PlanPath);
		return false;
	}

	FString Error;
	if (!ParsePlanJson(JsonText, Error))
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: invalid plan %s | %s"), *PlanPath, *Error);
		return false;
	}

	Plan.OutputDirectory = FPaths::ConvertRelativePathToFull(Plan.OutputDirectory);
	for (FReplayTrajectoryCaptureSequence& Sequence : Plan.Sequences)
	{
		Sequence.CsvPath = FPaths::ConvertRelativePathToFull(Sequence.CsvPath);
	}
	return true;
}

bool AReplayTrajectoryCaptureRunner::ParsePlanJson(const FString& JsonText, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("root is not a JSON object");
		return false;
	}

	Plan.Version = Root->GetIntegerField(TEXT("version"));
	if (Plan.Version != 1)
	{
		OutError = FString::Printf(TEXT("unsupported plan version %d"), Plan.Version);
		return false;
	}

	if (!ReadStringField(Root, TEXT("run_id"), Plan.RunId, OutError)
		|| !ReadStringField(Root, TEXT("worker_id"), Plan.WorkerId, OutError)
		|| !ReadStringField(Root, TEXT("level_path"), Plan.LevelPath, OutError)
		|| !ReadStringField(Root, TEXT("output_dir"), Plan.OutputDirectory, OutError))
	{
		return false;
	}

	Root->TryGetNumberField(TEXT("fixed_fps"), Plan.FixedFps);
	Root->TryGetNumberField(TEXT("startup_timeout_seconds"), Plan.StartupTimeoutSeconds);
	Root->TryGetBoolField(TEXT("exit_when_done"), Plan.bExitWhenDone);
	Root->TryGetBoolField(TEXT("overwrite"), Plan.bOverwrite);
	Root->TryGetStringField(TEXT("character_class_path"), Plan.CharacterClassPath);
	if (Plan.FixedFps <= 0.0 || Plan.StartupTimeoutSeconds <= 0.0)
	{
		OutError = TEXT("fixed_fps and startup_timeout_seconds must be positive");
		return false;
	}

	const TArray<TSharedPtr<FJsonValue>>* SequenceValues = nullptr;
	if (!Root->TryGetArrayField(TEXT("sequences"), SequenceValues) || !SequenceValues || SequenceValues->IsEmpty())
	{
		OutError = TEXT("sequences must be a non-empty array");
		return false;
	}

	for (const TSharedPtr<FJsonValue>& Value : *SequenceValues)
	{
		const TSharedPtr<FJsonObject> Object = Value.IsValid() ? Value->AsObject() : nullptr;
		FReplayTrajectoryCaptureSequence Sequence;
		if (!ReadStringField(Object, TEXT("sequence_id"), Sequence.SequenceId, OutError)
			|| !ReadStringField(Object, TEXT("csv_path"), Sequence.CsvPath, OutError))
		{
			return false;
		}
		Object->TryGetNumberField(TEXT("expected_duration_seconds"), Sequence.ExpectedDurationSeconds);
		Plan.Sequences.Add(MoveTemp(Sequence));
	}

	return true;
}

bool AReplayTrajectoryCaptureRunner::ResolveReplayTarget()
{
	PlayerController = UGameplayStatics::GetPlayerController(this, 0);
	Character = UGameplayStatics::GetPlayerCharacter(this, 0);
	if (!Character)
	{
		for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
		{
			if (It->FindComponentByClass<UInputReplayerComponent>())
			{
				Character = *It;
				break;
			}
		}
	}

	if (!Character && !bAttemptedCharacterSpawn)
	{
		bAttemptedCharacterSpawn = true;
		Character = SpawnReplayCharacter();
	}

	if (!Character)
	{
		return false;
	}

	Replayer = EnsureReplayerComponent(Character);
	if (!Replayer || !PlayerController)
	{
		return false;
	}

	if (PlayerController->GetPawn() != Character)
	{
		PlayerController->Possess(Character);
	}
	// Recorded takes use the same order as Quick Start. Preserve the timing of
	// existing batch plans and the reference gravity experiment by default.
	if (FParse::Param(FCommandLine::Get(), TEXT("PEWReplayBeforeInput")))
	{
		Replayer->SetTickGroup(TG_PrePhysics);
		PlayerController->AddTickPrerequisiteComponent(Replayer);
	}
	PrimaryActorTick.AddPrerequisite(Replayer, Replayer->PrimaryComponentTick);

	UE_LOG(LogTemp, Display, TEXT("ReplayCapture: target ready | Character=%s | Class=%s | Controller=%s | Replayer=%s"),
		*GetNameSafe(Character),
		*GetNameSafe(Character->GetClass()),
		*GetNameSafe(PlayerController),
		*GetNameSafe(Replayer));
	return true;
}

ACharacter* AReplayTrajectoryCaptureRunner::SpawnReplayCharacter()
{
	if (!GetWorld() || Plan.CharacterClassPath.IsEmpty())
	{
		return nullptr;
	}

	UClass* CharacterClass = LoadClass<ACharacter>(nullptr, *Plan.CharacterClassPath);
	if (!CharacterClass)
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: failed to load character class %s"), *Plan.CharacterClassPath);
		return nullptr;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = MakeUniqueObjectName(
		GetWorld()->PersistentLevel,
		CharacterClass,
		TEXT("FactoryManagedCharacter"));
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	ACharacter* SpawnedCharacter = GetWorld()->SpawnActor<ACharacter>(
		CharacterClass,
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParameters);
	if (SpawnedCharacter)
	{
		UE_LOG(LogTemp, Display, TEXT("ReplayCapture: spawned missing character %s from %s"),
			*SpawnedCharacter->GetName(),
			*Plan.CharacterClassPath);
	}
	return SpawnedCharacter;
}

UInputReplayerComponent* AReplayTrajectoryCaptureRunner::EnsureReplayerComponent(ACharacter* CharacterOwner) const
{
	if (!CharacterOwner)
	{
		return nullptr;
	}

	if (UInputReplayerComponent* Existing = CharacterOwner->FindComponentByClass<UInputReplayerComponent>())
	{
		return Existing;
	}

	UInputReplayerComponent* Component = NewObject<UInputReplayerComponent>(CharacterOwner);
	if (!Component)
	{
		return nullptr;
	}

	CharacterOwner->AddInstanceComponent(Component);
	Component->OnComponentCreated();
	Component->RegisterComponent();
	UE_LOG(LogTemp, Display, TEXT("ReplayCapture: added InputReplayerComponent to %s"), *CharacterOwner->GetName());
	return Component;
}

void AReplayTrajectoryCaptureRunner::DisableInteractiveReplayControllers()
{
	for (TActorIterator<AReplayBatchController> It(GetWorld()); It; ++It)
	{
		It->bReplayEnabled = false;
		It->bAutoAdvance = false;
		UE_LOG(LogTemp, Display, TEXT("ReplayCapture: disabled interactive ReplayBatchController %s"), *It->GetName());
	}
}

void AReplayTrajectoryCaptureRunner::StartNextSequence()
{
	while (++CurrentSequenceIndex < Plan.Sequences.Num())
	{
		if (StartSequence(Plan.Sequences[CurrentSequenceIndex]))
		{
			return;
		}
	}

	const bool bSuccess = Algo::AllOf(Results, [](const FReplayTrajectoryCaptureResult& Result)
	{
		return Result.Status == TEXT("completed") || Result.Status == TEXT("skipped_existing");
	});
	FinishRun(bSuccess, bSuccess ? TEXT("all sequences completed") : TEXT("one or more sequences failed"));
}

bool AReplayTrajectoryCaptureRunner::StartSequence(const FReplayTrajectoryCaptureSequence& Sequence)
{
	CurrentTrajectoryPath = BuildTrajectoryPath(Sequence, CurrentSequenceIndex);
	CurrentPartialTrajectoryPath = CurrentTrajectoryPath + TEXT(".partial");

	if (!Plan.bOverwrite && FPaths::FileExists(CurrentTrajectoryPath))
	{
		FReplayTrajectoryCaptureResult Result;
		Result.SequenceId = Sequence.SequenceId;
		Result.CsvPath = Sequence.CsvPath;
		Result.TrajectoryPath = CurrentTrajectoryPath;
		Result.Status = TEXT("skipped_existing");
		Result.Message = TEXT("committed trajectory already exists");
		Results.Add(MoveTemp(Result));
		WriteRunStatus(TEXT("running"), TEXT("skipped existing committed trajectory"));
		return false;
	}

	if (!FPaths::FileExists(Sequence.CsvPath))
	{
		FReplayTrajectoryCaptureResult Result;
		Result.SequenceId = Sequence.SequenceId;
		Result.CsvPath = Sequence.CsvPath;
		Result.TrajectoryPath = CurrentTrajectoryPath;
		Result.Status = TEXT("failed");
		Result.Message = TEXT("source CSV does not exist");
		Results.Add(MoveTemp(Result));
		WriteRunStatus(TEXT("running"), TEXT("source CSV missing"));
		return false;
	}

	Replayer->StopReplay();
	if (UCharacterMovementComponent* Movement = Character->GetCharacterMovement())
	{
		Movement->StopMovementImmediately();
	}

	if (!Replayer->LoadFromCSV(Sequence.CsvPath))
	{
		FReplayTrajectoryCaptureResult Result;
		Result.SequenceId = Sequence.SequenceId;
		Result.CsvPath = Sequence.CsvPath;
		Result.TrajectoryPath = CurrentTrajectoryPath;
		Result.Status = TEXT("failed");
		Result.Message = TEXT("InputReplayer failed to parse source CSV");
		Results.Add(MoveTemp(Result));
		WriteRunStatus(TEXT("running"), TEXT("source CSV load failed"));
		return false;
	}

	IFileManager::Get().MakeDirectory(*FPaths::GetPath(CurrentTrajectoryPath), true);
	TrajectoryWriter.Reset(IFileManager::Get().CreateFileWriter(*CurrentPartialTrajectoryPath));
	if (!TrajectoryWriter)
	{
		FReplayTrajectoryCaptureResult Result;
		Result.SequenceId = Sequence.SequenceId;
		Result.CsvPath = Sequence.CsvPath;
		Result.TrajectoryPath = CurrentTrajectoryPath;
		Result.Status = TEXT("failed");
		Result.Message = TEXT("failed to create trajectory output");
		Results.Add(MoveTemp(Result));
		WriteRunStatus(TEXT("running"), TEXT("trajectory output creation failed"));
		return false;
	}

	AppendUtf8(BuildTrajectoryHeader());
	CurrentSampleCount = 0;
	ObservedDeltaSum = 0.0;
	ObservedDeltaMin = TNumericLimits<double>::Max();
	ObservedDeltaMax = 0.0;
	CurrentMoveValue = FVector::ZeroVector;
	CurrentLookValue = FVector::ZeroVector;
	CurrentJumpValue = 0.0f;
	bHasLastAppliedInputFrame = false;
	AppliedEventCountThisSample = 0;
	AppliedActionsThisSample.Reset();

	Replayer->StartReplay();
	State = ECaptureState::Replaying;
	WriteRunStatus(TEXT("running"), TEXT("sequence replay started"));
	UE_LOG(LogTemp, Display, TEXT("ReplayCapture: [%d/%d] started %s | Duration=%.3fs"),
		CurrentSequenceIndex + 1,
		Plan.Sequences.Num(),
		*Sequence.SequenceId,
		Replayer->GetLoadedReplayDurationSeconds());
	return true;
}

void AReplayTrajectoryCaptureRunner::ConsumeAppliedInputs()
{
	TArray<FInputFrame> AppliedFrames;
	Replayer->ConsumeAppliedReplayFrames(AppliedFrames);
	AppliedEventCountThisSample = AppliedFrames.Num();

	TArray<FString> AppliedActions;
	for (const FInputFrame& Frame : AppliedFrames)
	{
		LastAppliedInputFrame = Frame;
		bHasLastAppliedInputFrame = true;
		AppliedActions.Add(FString::Printf(
			TEXT("%s:%d"),
			*Frame.ActionName,
			static_cast<int32>(Frame.TriggerEvent)));

		const bool bReleased = Frame.TriggerEvent == ERecordedInputTriggerEvent::Completed
			|| Frame.TriggerEvent == ERecordedInputTriggerEvent::Canceled;
		const FVector Value = bReleased ? FVector::ZeroVector : Frame.Value;
		if (Frame.ActionName.Contains(TEXT("Move"), ESearchCase::IgnoreCase))
		{
			CurrentMoveValue = Value;
		}
		else if (Frame.ActionName.Contains(TEXT("Look"), ESearchCase::IgnoreCase))
		{
			CurrentLookValue = Value;
		}
		else if (Frame.ActionName.Contains(TEXT("Jump"), ESearchCase::IgnoreCase))
		{
			CurrentJumpValue = Value.X;
		}
	}

	AppliedActionsThisSample = FString::Join(AppliedActions, TEXT("|"));
}

void AReplayTrajectoryCaptureRunner::WriteTrajectorySample(const float DeltaSeconds)
{
	if (!TrajectoryWriter)
	{
		return;
	}

	AppendUtf8(BuildTrajectoryRow(DeltaSeconds));
	++CurrentSampleCount;
	ObservedDeltaSum += DeltaSeconds;
	ObservedDeltaMin = FMath::Min(ObservedDeltaMin, static_cast<double>(DeltaSeconds));
	ObservedDeltaMax = FMath::Max(ObservedDeltaMax, static_cast<double>(DeltaSeconds));
}

void AReplayTrajectoryCaptureRunner::FinishCurrentSequence(const FString& Status, const FString& Message)
{
	const bool bCommit = Status == TEXT("completed");
	const bool bWriteOk = CloseTrajectoryWriter(bCommit);

	const FReplayTrajectoryCaptureSequence& Sequence = Plan.Sequences[CurrentSequenceIndex];
	FReplayTrajectoryCaptureResult Result;
	Result.SequenceId = Sequence.SequenceId;
	Result.CsvPath = Sequence.CsvPath;
	Result.TrajectoryPath = CurrentTrajectoryPath;
	Result.Status = bWriteOk ? Status : TEXT("failed");
	Result.Message = bWriteOk ? Message : TEXT("could not save trajectory");
	Result.SampleCount = CurrentSampleCount;
	Result.ReplayDurationSeconds = Replayer ? Replayer->GetCurrentReplayTimeSeconds() : 0.0;

	const double MeanDelta = CurrentSampleCount > 0 ? ObservedDeltaSum / CurrentSampleCount : 0.0;
	UE_LOG(LogTemp, Display, TEXT("ReplayCapture: [%d/%d] %s | Samples=%lld | Replay=%.3fs | Delta[min/mean/max]=%.6f/%.6f/%.6f"),
		CurrentSequenceIndex + 1,
		Plan.Sequences.Num(),
		*Result.Status,
		CurrentSampleCount,
		Replayer ? Replayer->GetCurrentReplayTimeSeconds() : 0.0,
		ObservedDeltaMin == TNumericLimits<double>::Max() ? 0.0 : ObservedDeltaMin,
		MeanDelta,
		ObservedDeltaMax);
	Results.Add(MoveTemp(Result));
	WriteRunStatus(TEXT("running"), Results.Last().Message);
}

void AReplayTrajectoryCaptureRunner::FinishRun(const bool bSuccess, const FString& Message)
{
	if (State == ECaptureState::Finished)
	{
		return;
	}

	CloseTrajectoryWriter(false);
	State = ECaptureState::Finished;
	WriteRunStatus(bSuccess ? TEXT("completed") : TEXT("failed"), Message);
	if (bSuccess)
	{
		UE_LOG(LogTemp, Display, TEXT("ReplayCapture: worker %s | %s"), *Plan.WorkerId, *Message);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: worker %s | %s"), *Plan.WorkerId, *Message);
	}

	if (Plan.bExitWhenDone)
	{
		FPlatformMisc::RequestExit(false);
	}
}

void AReplayTrajectoryCaptureRunner::WriteRunStatus(const FString& InState, const FString& Message) const
{
	if (Plan.OutputDirectory.IsEmpty())
	{
		return;
	}

	const FString StatusPath = Plan.OutputDirectory / TEXT("result.json");
	const FString PartialPath = StatusPath + TEXT(".partial");
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), 1);
	Root->SetStringField(TEXT("run_id"), Plan.RunId);
	Root->SetStringField(TEXT("worker_id"), Plan.WorkerId);
	Root->SetStringField(TEXT("level_path"), Plan.LevelPath);
	Root->SetStringField(TEXT("state"), InState);
	Root->SetStringField(TEXT("message"), Message);
	Root->SetNumberField(TEXT("sequence_count"), Plan.Sequences.Num());
	Root->SetNumberField(TEXT("completed_count"), Results.Num());
	Root->SetNumberField(TEXT("current_sequence_index"), CurrentSequenceIndex);

	TArray<TSharedPtr<FJsonValue>> JsonResults;
	for (const FReplayTrajectoryCaptureResult& Result : Results)
	{
		TSharedRef<FJsonObject> Object = MakeShared<FJsonObject>();
		Object->SetStringField(TEXT("sequence_id"), Result.SequenceId);
		Object->SetStringField(TEXT("csv_path"), Result.CsvPath);
		Object->SetStringField(TEXT("trajectory_path"), Result.TrajectoryPath);
		Object->SetStringField(TEXT("status"), Result.Status);
		Object->SetStringField(TEXT("message"), Result.Message);
		Object->SetNumberField(TEXT("sample_count"), static_cast<double>(Result.SampleCount));
		Object->SetNumberField(TEXT("replay_duration_seconds"), Result.ReplayDurationSeconds);
		JsonResults.Add(MakeShared<FJsonValueObject>(Object));
	}
	Root->SetArrayField(TEXT("results"), JsonResults);

	FString JsonText;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&JsonText);
	FJsonSerializer::Serialize(Root, Writer);
	if (FFileHelper::SaveStringToFile(JsonText, *PartialPath))
	{
		IFileManager::Get().Move(*StatusPath, *PartialPath, true, true);
	}
}

bool AReplayTrajectoryCaptureRunner::CloseTrajectoryWriter(const bool bCommitOutput)
{
	if (!TrajectoryWriter)
	{
		return !bCommitOutput;
	}
	const bool bClosed = TrajectoryWriter->Close() && !TrajectoryWriter->IsError();
	TrajectoryWriter.Reset();
	if (!bClosed || CurrentPartialTrajectoryPath.IsEmpty())
	{
		return false;
	}

	if (bCommitOutput)
	{
		if (!IFileManager::Get().Move(
			*CurrentTrajectoryPath,
			*CurrentPartialTrajectoryPath,
			true,
			true))
		{
			UE_LOG(LogTemp, Error, TEXT("ReplayCapture: failed to commit %s"), *CurrentTrajectoryPath);
			return false;
		}
	}
	return true;
}

FString AReplayTrajectoryCaptureRunner::BuildTrajectoryHeader() const
{
	return TEXT("worker_id,sequence_index,sequence_id,sample_frame,replay_time_seconds,delta_seconds,source_frame_index,applied_event_count,applied_actions,move_x,move_y,look_x,look_y,jump,character_px,character_py,character_pz,character_vx,character_vy,character_vz,character_speed,character_pitch,character_yaw,character_roll,control_pitch,control_yaw,control_roll,camera_px,camera_py,camera_pz,camera_pitch,camera_yaw,camera_roll,is_grounded,movement_mode,world_time_seconds\n");
}

FString AReplayTrajectoryCaptureRunner::BuildTrajectoryRow(const float DeltaSeconds) const
{
	const FVector Position = Character ? Character->GetActorLocation() : FVector::ZeroVector;
	const FVector Velocity = Character ? Character->GetVelocity() : FVector::ZeroVector;
	const FRotator CharacterRotation = Character ? Character->GetActorRotation() : FRotator::ZeroRotator;
	const FRotator ControlRotation = PlayerController ? PlayerController->GetControlRotation() : FRotator::ZeroRotator;
	FVector CameraPosition = FVector::ZeroVector;
	FRotator CameraRotation = FRotator::ZeroRotator;
	if (PlayerController && PlayerController->PlayerCameraManager)
	{
		CameraPosition = PlayerController->PlayerCameraManager->GetCameraLocation();
		CameraRotation = PlayerController->PlayerCameraManager->GetCameraRotation();
	}

	bool bGrounded = false;
	int32 MovementMode = -1;
	if (Character && Character->GetCharacterMovement())
	{
		bGrounded = Character->GetCharacterMovement()->IsMovingOnGround();
		MovementMode = static_cast<int32>(Character->GetCharacterMovement()->MovementMode);
	}

	const int32 SourceFrameIndex = bHasLastAppliedInputFrame ? LastAppliedInputFrame.FrameIndex : -1;
	return FString::Printf(
		TEXT("%s,%d,%s,%lld,%.6f,%.6f,%d,%d,%s,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%d,%d,%.6f\n"),
		*CsvEscape(Plan.WorkerId),
		CurrentSequenceIndex,
		*CsvEscape(Plan.Sequences[CurrentSequenceIndex].SequenceId),
		CurrentSampleCount,
		Replayer ? Replayer->GetCurrentReplayTimeSeconds() : 0.0f,
		DeltaSeconds,
		SourceFrameIndex,
		AppliedEventCountThisSample,
		*CsvEscape(AppliedActionsThisSample),
		CurrentMoveValue.X,
		CurrentMoveValue.Y,
		CurrentLookValue.X,
		CurrentLookValue.Y,
		CurrentJumpValue,
		Position.X, Position.Y, Position.Z,
		Velocity.X, Velocity.Y, Velocity.Z,
		Velocity.Size(),
		CharacterRotation.Pitch, CharacterRotation.Yaw, CharacterRotation.Roll,
		ControlRotation.Pitch, ControlRotation.Yaw, ControlRotation.Roll,
		CameraPosition.X, CameraPosition.Y, CameraPosition.Z,
		CameraRotation.Pitch, CameraRotation.Yaw, CameraRotation.Roll,
		bGrounded ? 1 : 0,
		MovementMode,
		GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f);
}

FString AReplayTrajectoryCaptureRunner::BuildTrajectoryPath(
	const FReplayTrajectoryCaptureSequence& Sequence,
	const int32 SequenceIndex) const
{
	return Plan.OutputDirectory / TEXT("trajectories") / FString::Printf(
		TEXT("%04d_%s.trajectory.csv"),
		SequenceIndex,
		*SanitizeFileNamePart(Sequence.SequenceId));
}

FString AReplayTrajectoryCaptureRunner::SanitizeFileNamePart(const FString& Value) const
{
	FString Result = Value;
	FPaths::MakeValidFileName(Result, TEXT('_'));
	return Result.IsEmpty() ? TEXT("unnamed") : Result;
}

FString AReplayTrajectoryCaptureRunner::CsvEscape(const FString& Value) const
{
	if (!Value.Contains(TEXT(",")) && !Value.Contains(TEXT("\"")) && !Value.Contains(TEXT("\n")))
	{
		return Value;
	}

	FString Escaped = Value.Replace(TEXT("\""), TEXT("\"\""));
	return TEXT("\"") + Escaped + TEXT("\"");
}

void AReplayTrajectoryCaptureRunner::AppendUtf8(const FString& Text)
{
	if (!TrajectoryWriter)
	{
		return;
	}

	FTCHARToUTF8 Utf8(*Text);
	TrajectoryWriter->Serialize(const_cast<ANSICHAR*>(Utf8.Get()), Utf8.Length());
}
