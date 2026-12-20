#include "Input/InputRecorderComponent.h"

#include "EnhancedInputComponent.h"
#include "EnhancedActionKeyMapping.h"
#include "InputAction.h"
#include "Input/InputReplaySerialization.h"
#include "InputMappingContext.h"
#include "Engine/Engine.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
ERecordedInputTriggerEvent ToRecordedTriggerEvent(const ETriggerEvent TriggerEvent)
{
	switch (TriggerEvent)
	{
	case ETriggerEvent::Started:
		return ERecordedInputTriggerEvent::Started;
	case ETriggerEvent::Ongoing:
		return ERecordedInputTriggerEvent::Ongoing;
	case ETriggerEvent::Triggered:
		return ERecordedInputTriggerEvent::Triggered;
	case ETriggerEvent::Completed:
		return ERecordedInputTriggerEvent::Completed;
	case ETriggerEvent::Canceled:
		return ERecordedInputTriggerEvent::Canceled;
	default:
		return ERecordedInputTriggerEvent::None;
	}
}

ERecordedInputValueType ToRecordedValueType(const EInputActionValueType ValueType)
{
	switch (ValueType)
	{
	case EInputActionValueType::Axis1D:
		return ERecordedInputValueType::Axis1D;
	case EInputActionValueType::Axis2D:
		return ERecordedInputValueType::Axis2D;
	case EInputActionValueType::Axis3D:
		return ERecordedInputValueType::Axis3D;
	case EInputActionValueType::Boolean:
	default:
		return ERecordedInputValueType::Boolean;
	}
}

FVector ToRecordedVector(const FInputActionValue& Value)
{
	switch (Value.GetValueType())
	{
	case EInputActionValueType::Axis1D:
		return FVector(Value.Get<float>(), 0.0f, 0.0f);
	case EInputActionValueType::Axis2D:
		{
			const FVector2D Axis2D = Value.Get<FVector2D>();
			return FVector(Axis2D.X, Axis2D.Y, 0.0f);
		}
	case EInputActionValueType::Axis3D:
		return Value.Get<FVector>();
	case EInputActionValueType::Boolean:
	default:
		return FVector(Value.Get<bool>() ? 1.0f : 0.0f, 0.0f, 0.0f);
	}
}

FString JoinStringValues(const TArray<FString>& Values)
{
	return FString::Join(Values, TEXT("|"));
}

FString JoinIntValues(const TArray<int32>& Values)
{
	TArray<FString> Tokens;
	Tokens.Reserve(Values.Num());
	for (const int32 Value : Values)
	{
		Tokens.Add(FString::FromInt(Value));
	}

	return FString::Join(Tokens, TEXT("|"));
}
}

UInputRecorderComponent::UInputRecorderComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
}

void UInputRecorderComponent::BeginPlay()
{
	Super::BeginPlay();
	RefreshActionBindings();
}

void UInputRecorderComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	RemoveActionBindings();
	Super::EndPlay(EndPlayReason);
}

UEnhancedInputComponent* UInputRecorderComponent::ResolveEnhancedInputComponent() const
{
	if (const APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		if (APlayerController* PlayerController = Cast<APlayerController>(PawnOwner->GetController()))
		{
			return Cast<UEnhancedInputComponent>(PlayerController->InputComponent);
		}
	}

	if (const APlayerController* PlayerControllerOwner = Cast<APlayerController>(GetOwner()))
	{
		return Cast<UEnhancedInputComponent>(PlayerControllerOwner->InputComponent);
	}

	if (const UWorld* World = GetWorld())
	{
		if (APlayerController* PlayerController = World->GetFirstPlayerController())
		{
			return Cast<UEnhancedInputComponent>(PlayerController->InputComponent);
		}
	}

	return nullptr;
}

void UInputRecorderComponent::RemoveActionBindings()
{
	if (BindingHandles.IsEmpty())
	{
		return;
	}

	if (UEnhancedInputComponent* InputComponent = BoundInput.Get())
	{
		for (const uint32 BindingHandle : BindingHandles)
		{
			InputComponent->RemoveBindingByHandle(BindingHandle);
		}
	}

	BindingHandles.Reset();
	BoundInput.Reset();
}

void UInputRecorderComponent::RefreshActionBindings()
{
	RemoveActionBindings();
	RecordedActionRegistrations.Reset();

	UEnhancedInputComponent* InputComponent = ResolveEnhancedInputComponent();
	if (!InputComponent)
	{
		UE_LOG(LogTemp, Warning, TEXT("InputRecorder: EnhancedInputComponent not available"));
		return;
	}

	for (const FInputRecordingContextRegistration& ContextRegistration : RegisteredMappingContexts)
	{
		if (!ContextRegistration.bRecordContext || !ContextRegistration.MappingContext)
		{
			continue;
		}

		const FString ContextPath = ContextRegistration.MappingContext->GetPathName();
		for (const FEnhancedActionKeyMapping& Mapping : ContextRegistration.MappingContext->GetMappings())
		{
			const UInputAction* Action = Mapping.Action;
			if (!Action)
			{
				continue;
			}

			FRecordedActionRegistration& Registration = RecordedActionRegistrations.FindOrAdd(Action);
			Registration.Action = Action;
			Registration.ActionName = Action->GetName();
			Registration.ActionAssetPath = Action->GetPathName();
			Registration.bApplyContextsOnReplay = Registration.bApplyContextsOnReplay || ContextRegistration.bApplyContextDuringReplay;
			Registration.KeyNames.AddUnique(Mapping.Key.ToString());

			const int32 ExistingContextIndex = Registration.ContextAssetPaths.IndexOfByKey(ContextPath);
			if (ExistingContextIndex == INDEX_NONE)
			{
				Registration.ContextAssetPaths.Add(ContextPath);
				Registration.ContextPriorities.Add(ContextRegistration.ReplayPriority);
			}
		}
	}

	if (RecordedActionRegistrations.IsEmpty())
	{
		UE_LOG(LogTemp, Warning, TEXT("InputRecorder: no InputActions discovered from registered mapping contexts"));
		return;
	}

	BoundInput = InputComponent;
	auto BindTrigger = [this, InputComponent](const UInputAction* Action, const ETriggerEvent TriggerEvent)
	{
		FEnhancedInputActionEventBinding& Binding = InputComponent->BindActionInstanceLambda(
			Action,
			TriggerEvent,
			[WeakSelf = TWeakObjectPtr<UInputRecorderComponent>(this)](const FInputActionInstance& ActionInstance)
			{
				if (UInputRecorderComponent* Recorder = WeakSelf.Get())
				{
					Recorder->HandleRecordedActionEvent(ActionInstance);
				}
			});
		BindingHandles.Add(Binding.GetHandle());
	};

	for (const TPair<const UInputAction*, FRecordedActionRegistration>& Pair : RecordedActionRegistrations)
	{
		BindTrigger(Pair.Key, ETriggerEvent::Started);
		BindTrigger(Pair.Key, ETriggerEvent::Ongoing);
		BindTrigger(Pair.Key, ETriggerEvent::Triggered);
		BindTrigger(Pair.Key, ETriggerEvent::Completed);
		BindTrigger(Pair.Key, ETriggerEvent::Canceled);
	}

	UE_LOG(LogTemp, Log, TEXT("InputRecorder: bound %d InputActions"), RecordedActionRegistrations.Num());
}

void UInputRecorderComponent::StartRecording()
{
	RefreshActionBindings();
	LastSavedRecordingPath.Empty();
	LastSavedRecordingDurationSeconds = 0.0f;
	if (RecordedActionRegistrations.IsEmpty())
	{
		bIsRecording = false;
		const FString WarningText = TEXT("InputRecorder: no Input Actions registered. Check FactoryManager Recorded Input Contexts.");
		UE_LOG(LogTemp, Warning, TEXT("%s"), *WarningText);
		if (GEngine)
		{
			GEngine->AddOnScreenDebugMessage(
				-1,
				6.0f,
				FColor::Yellow,
				WarningText);
		}
		return;
	}

	InputFrames.Empty();
	RecordedInitialPlayerTransform = GetOwner() ? GetOwner()->GetActorTransform() : FTransform::Identity;
	bHasRecordedInitialControlRotation = false;
	RecordedInitialControlRotation = FRotator::ZeroRotator;
	if (const APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		if (const APlayerController* PlayerController = Cast<APlayerController>(PawnOwner->GetController()))
		{
			RecordedInitialControlRotation = PlayerController->GetControlRotation();
			bHasRecordedInitialControlRotation = true;
		}
	}
	else if (const APlayerController* PlayerControllerOwner = Cast<APlayerController>(GetOwner()))
	{
		RecordedInitialControlRotation = PlayerControllerOwner->GetControlRotation();
		bHasRecordedInitialControlRotation = true;
	}
	else if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* PlayerController = World->GetFirstPlayerController())
		{
			RecordedInitialControlRotation = PlayerController->GetControlRotation();
			bHasRecordedInitialControlRotation = true;
		}
	}
	CurrentFrameIndex = 0;
	RecordingStartTimeSeconds = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
	bIsRecording = true;
	UE_LOG(LogTemp, Log, TEXT("InputRecorder: start recording"));
}

void UInputRecorderComponent::RebuildRegisteredInputActions()
{
	RefreshActionBindings();
}

bool UInputRecorderComponent::IsRecording() const
{
	return bIsRecording;
}

float UInputRecorderComponent::GetRecordingElapsedSeconds() const
{
	if (!bIsRecording || !GetWorld())
	{
		return 0.0f;
	}

	return FMath::Max(0.0f, static_cast<float>(GetWorld()->GetTimeSeconds() - RecordingStartTimeSeconds));
}

float UInputRecorderComponent::GetLastSavedRecordingDurationSeconds() const
{
	return LastSavedRecordingDurationSeconds;
}

void UInputRecorderComponent::StopAndSave(const FString& SceneID)
{
	if (!bIsRecording)
	{
		return;
	}
	const float FinalElapsedSeconds = GetWorld()
		? FMath::Max(0.0f, static_cast<float>(GetWorld()->GetTimeSeconds() - RecordingStartTimeSeconds))
		: (InputFrames.IsEmpty() ? 0.0f : InputFrames.Last().TimeSeconds);

	bIsRecording = false;

	const FString CSV = BuildCSV(FinalElapsedSeconds, true);
	const FString NormalizedSceneID = SceneID.TrimStartAndEnd().IsEmpty() ? TEXT("UnknownLevel") : SceneID.TrimStartAndEnd();
	if (NormalizedSceneID == TEXT(".") || NormalizedSceneID == TEXT("..")
		|| FPaths::MakeValidFileName(NormalizedSceneID) != NormalizedSceneID)
	{
		UE_LOG(LogTemp, Error, TEXT("InputRecorder: scene ID must be a single file name"));
		return;
	}
	const FString DateStamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	const FString FileName = FString::Printf(TEXT("%s_%s.csv"), *NormalizedSceneID, *DateStamp);
	const FString SaveDirectory =
		FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()) / TEXT("Saved") / TEXT("RecordedInputs") / NormalizedSceneID;
	// Preserve earlier takes even when recording stops twice in the same second.
	FString SavePath = SaveDirectory / FileName;
	for (int32 Take = 2; FPaths::FileExists(SavePath); ++Take)
	{
		SavePath = SaveDirectory / FString::Printf(TEXT("%s_take%d_%s.csv"), *NormalizedSceneID, Take, *DateStamp);
	}

	FPlatformFileManager::Get().GetPlatformFile().CreateDirectoryTree(*FPaths::GetPath(SavePath));

	if (FFileHelper::SaveStringToFile(CSV, *SavePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_NoReplaceExisting))
	{
		LastSavedRecordingPath = SavePath;
		LastSavedRecordingDurationSeconds = FinalElapsedSeconds;
		UE_LOG(LogTemp, Log, TEXT("InputRecorder: saved %s (%d events, end_time=%.3fs)"), *SavePath, InputFrames.Num(), FinalElapsedSeconds);
	}
	else
	{
		LastSavedRecordingPath.Empty();
		LastSavedRecordingDurationSeconds = 0.0f;
		UE_LOG(LogTemp, Error, TEXT("InputRecorder: failed to save %s"), *SavePath);
	}
}

void UInputRecorderComponent::HandleRecordedActionEvent(const FInputActionInstance& ActionInstance)
{
	if (!bIsRecording)
	{
		return;
	}

	const UInputAction* Action = ActionInstance.GetSourceAction().Get();
	const FRecordedActionRegistration* Registration = RecordedActionRegistrations.Find(Action);
	if (!Registration)
	{
		return;
	}

	const FInputActionValue ActionValue = ActionInstance.GetValue();

	FInputFrame Frame;
	Frame.FrameIndex = CurrentFrameIndex++;
	Frame.TimeSeconds = GetWorld() ? static_cast<float>(GetWorld()->GetTimeSeconds() - RecordingStartTimeSeconds) : 0.0f;
	Frame.ActionName = Registration->ActionName;
	Frame.ActionAssetPath = Registration->ActionAssetPath;
	Frame.TriggerEvent = ToRecordedTriggerEvent(ActionInstance.GetTriggerEvent());
	Frame.ValueType = ToRecordedValueType(ActionValue.GetValueType());
	Frame.Value = ToRecordedVector(ActionValue);
	Frame.KeyNames = Registration->KeyNames;
	Frame.ContextAssetPaths = Registration->ContextAssetPaths;
	Frame.ContextPriorities = Registration->ContextPriorities;
	Frame.bApplyContextsOnReplay = Registration->bApplyContextsOnReplay;
	InputFrames.Add(Frame);
}

FString UInputRecorderComponent::BuildCSV(const float InTerminalTimeSeconds, const bool bAppendTerminalMarker) const
{
	const FVector InitialLocation = RecordedInitialPlayerTransform.GetLocation();
	const FRotator InitialRotation = RecordedInitialPlayerTransform.Rotator();
	const FVector InitialScale = RecordedInitialPlayerTransform.GetScale3D();
	const FRotator InitialControlRotation = bHasRecordedInitialControlRotation
		? RecordedInitialControlRotation
		: InitialRotation;

	FString Out = FString::Printf(
		TEXT("player_initial_transform,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f,%.6f\n"),
		InitialLocation.X,
		InitialLocation.Y,
		InitialLocation.Z,
		InitialRotation.Pitch,
		InitialRotation.Yaw,
		InitialRotation.Roll,
		InitialScale.X,
		InitialScale.Y,
		InitialScale.Z,
		InitialControlRotation.Pitch,
		InitialControlRotation.Yaw,
		InitialControlRotation.Roll);
	Out += TEXT("frame_index,time_seconds,action_name,action_asset_path,trigger_event,value_type,value_x,value_y,value_z,key_names,context_paths,context_priorities,apply_contexts_on_replay\n");
	for (const FInputFrame& Frame : InputFrames)
	{
		Out += FString::Printf(
			TEXT("%d,%.6f,%s,%s,%d,%d,%.6f,%.6f,%.6f,%s,%s,%s,%d\n"),
			Frame.FrameIndex,
			Frame.TimeSeconds,
			*Frame.ActionName,
			*Frame.ActionAssetPath,
			static_cast<int32>(Frame.TriggerEvent),
			static_cast<int32>(Frame.ValueType),
			Frame.Value.X,
			Frame.Value.Y,
			Frame.Value.Z,
			*JoinStringValues(Frame.KeyNames),
			*JoinStringValues(Frame.ContextAssetPaths),
			*JoinIntValues(Frame.ContextPriorities),
			Frame.bApplyContextsOnReplay ? 1 : 0);
	}

	if (bAppendTerminalMarker)
	{
		const FInputFrame TerminalFrame = InputReplaySerialization::BuildReplayEndMarkerFrame(CurrentFrameIndex, InTerminalTimeSeconds);
		Out += FString::Printf(
			TEXT("%d,%.6f,%s,%s,%d,%d,%.6f,%.6f,%.6f,%s,%s,%s,%d\n"),
			TerminalFrame.FrameIndex,
			TerminalFrame.TimeSeconds,
			*TerminalFrame.ActionName,
			*TerminalFrame.ActionAssetPath,
			static_cast<int32>(TerminalFrame.TriggerEvent),
			static_cast<int32>(TerminalFrame.ValueType),
			TerminalFrame.Value.X,
			TerminalFrame.Value.Y,
			TerminalFrame.Value.Z,
			*JoinStringValues(TerminalFrame.KeyNames),
			*JoinStringValues(TerminalFrame.ContextAssetPaths),
			*JoinIntValues(TerminalFrame.ContextPriorities),
			TerminalFrame.bApplyContextsOnReplay ? 1 : 0);
	}

	return Out;
}
