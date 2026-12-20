#include "Input/InputReplayerComponent.h"

#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "Input/InputReplaySerialization.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
FInputActionValue ToInputActionValue(const FInputFrame& Frame)
{
	switch (Frame.ValueType)
	{
	case ERecordedInputValueType::Axis1D:
		return FInputActionValue(static_cast<float>(Frame.Value.X));
	case ERecordedInputValueType::Axis2D:
		return FInputActionValue(FVector2D(Frame.Value.X, Frame.Value.Y));
	case ERecordedInputValueType::Axis3D:
		return FInputActionValue(Frame.Value);
	case ERecordedInputValueType::Boolean:
	default:
		return FInputActionValue(Frame.Value.X > 0.5f);
	}
}

void ParsePipeSeparated(const FString& Field, TArray<FString>& OutValues)
{
	OutValues.Reset();
	if (!Field.IsEmpty())
	{
		Field.ParseIntoArray(OutValues, TEXT("|"), true);
	}
}

void ParsePipeSeparatedInts(const FString& Field, TArray<int32>& OutValues)
{
	OutValues.Reset();

	TArray<FString> Tokens;
	ParsePipeSeparated(Field, Tokens);
	for (const FString& Token : Tokens)
	{
		OutValues.Add(FCString::Atoi(*Token));
	}
}
}

UInputReplayerComponent::UInputReplayerComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

bool UInputReplayerComponent::LoadFromCSV(const FString& FilePath)
{
	FString FileContent;
	if (!FFileHelper::LoadFileToString(FileContent, *FilePath))
	{
		UE_LOG(LogTemp, Error, TEXT("InputReplayer: failed to read %s"), *FilePath);
		return false;
	}

	InputFrames.Empty();
	bHasLastAppliedFrame = false;
	RecentlyAppliedFrames.Reset();
	bHasLoadedInitialPlayerTransform = false;
	LoadedInitialPlayerTransform = FTransform::Identity;
	bHasLoadedInitialControlRotation = false;
	LoadedInitialControlRotation = FRotator::ZeroRotator;
	LoadedReplayDurationSeconds = 0.0f;
	bHasLoadedReplayTerminalMarker = false;
	LoadedSequenceId = FPaths::GetBaseFilename(FilePath);
	DeactivateLoadedContexts();

	const bool bLoaded = LoadActionTimelineCSV(FileContent);
	if (!bLoaded)
	{
		LoadedSequenceId.Reset();
		return false;
	}

	UE_LOG(LogTemp, Log, TEXT("InputReplayer: loaded %d replay events from %s | Duration=%.3fs | HasEndMarker=%s"),
		InputFrames.Num(),
		*FilePath,
		LoadedReplayDurationSeconds,
		bHasLoadedReplayTerminalMarker ? TEXT("true") : TEXT("false"));
	return InputFrames.Num() > 0 || bHasLoadedReplayTerminalMarker;
}

void UInputReplayerComponent::StartReplay()
{
	ApplyNoLagCameraStart();

	if (bHasLoadedInitialPlayerTransform && GetOwner())
	{
		GetOwner()->SetActorTransform(LoadedInitialPlayerTransform, false, nullptr, ETeleportType::TeleportPhysics);
	}

	APlayerController* PlayerController = nullptr;
	if (const APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		PlayerController = Cast<APlayerController>(PawnOwner->GetController());
	}
	else
	{
		PlayerController = Cast<APlayerController>(GetOwner());
	}
	if (!PlayerController && GetWorld())
	{
		PlayerController = GetWorld()->GetFirstPlayerController();
	}
	if (bHasLoadedInitialControlRotation && PlayerController)
	{
		PlayerController->SetControlRotation(LoadedInitialControlRotation);
	}

	CurrentFrameIndex = 0;
	CurrentReplayTimeSeconds = 0.0f;
	DebugLoggedFrameCount = 0;
	bHasLastAppliedFrame = false;
	RecentlyAppliedFrames.Reset();
	if (bApplyLoadedMappingContextsOnReplay)
	{
		ActivateLoadedContexts();
	}
	bIsReplaying = true;

	UE_LOG(LogTemp, Log, TEXT("InputReplayer: start replay | Events=%d | Duration=%.3fs | Owner=%s | PlayerController=%s | PossessedPawn=%s"),
		InputFrames.Num(),
		LoadedReplayDurationSeconds,
		*GetNameSafe(GetOwner()),
		*GetNameSafe(PlayerController),
		PlayerController ? *GetNameSafe(PlayerController->GetPawn()) : TEXT("None"));
}

void UInputReplayerComponent::StopReplay()
{
	bIsReplaying = false;
	DeactivateLoadedContexts();
	RestoreSpringArmLagSettings();
}

void UInputReplayerComponent::TickComponent(float DeltaTime, ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (!bIsReplaying)
	{
		return;
	}

	CurrentReplayTimeSeconds += DeltaTime;

	while (CurrentFrameIndex < InputFrames.Num()
		&& InputFrames[CurrentFrameIndex].TimeSeconds <= CurrentReplayTimeSeconds + KINDA_SMALL_NUMBER)
	{
		ApplyReplayFrame(InputFrames[CurrentFrameIndex++]);
	}

	if (CurrentFrameIndex >= InputFrames.Num())
	{
		if (bHasLoadedReplayTerminalMarker && CurrentReplayTimeSeconds + KINDA_SMALL_NUMBER < LoadedReplayDurationSeconds)
		{
			return;
		}

		StopReplay();
		UE_LOG(LogTemp, Log, TEXT("InputReplayer: replay events exhausted; awaiting MRQ end frame for render shutdown if still active"));
	}
}

bool UInputReplayerComponent::GetCurrentReplayFrame(FInputFrame& OutFrame) const
{
	if (!bHasLastAppliedFrame)
	{
		return false;
	}

	OutFrame = LastAppliedFrame;
	return true;
}

void UInputReplayerComponent::ConsumeAppliedReplayFrames(TArray<FInputFrame>& OutFrames)
{
	OutFrames = MoveTemp(RecentlyAppliedFrames);
	RecentlyAppliedFrames.Reset();
}

FString UInputReplayerComponent::GetLoadedSequenceId() const
{
	return LoadedSequenceId;
}

float UInputReplayerComponent::GetCurrentReplayTimeSeconds() const
{
	return CurrentReplayTimeSeconds;
}

float UInputReplayerComponent::GetLoadedReplayDurationSeconds() const
{
	return LoadedReplayDurationSeconds;
}

bool UInputReplayerComponent::HasLoadedReplayTerminalMarker() const
{
	return bHasLoadedReplayTerminalMarker;
}

bool UInputReplayerComponent::LoadActionTimelineCSV(const FString& FileContent)
{
	TArray<FString> Lines;
	FileContent.ParseIntoArrayLines(Lines);
	if (Lines.Num() <= 1)
	{
		return false;
	}

	int32 DataHeaderLineIndex = 0;
	if (Lines[0].StartsWith(TEXT("player_initial_transform,"), ESearchCase::IgnoreCase))
	{
		TArray<FString> HeaderCols;
		Lines[0].ParseIntoArray(HeaderCols, TEXT(","), false);
		if (HeaderCols.Num() >= 10)
		{
			const FVector Location(
				FCString::Atof(*HeaderCols[1]),
				FCString::Atof(*HeaderCols[2]),
				FCString::Atof(*HeaderCols[3]));
			const FRotator Rotation(
				FCString::Atof(*HeaderCols[4]),
				FCString::Atof(*HeaderCols[5]),
				FCString::Atof(*HeaderCols[6]));
			const FVector Scale(
				FCString::Atof(*HeaderCols[7]),
				FCString::Atof(*HeaderCols[8]),
				FCString::Atof(*HeaderCols[9]));
			LoadedInitialPlayerTransform = FTransform(Rotation, Location, Scale);
			bHasLoadedInitialPlayerTransform = true;
		}
		if (HeaderCols.Num() >= 13)
		{
			LoadedInitialControlRotation = FRotator(
				FCString::Atof(*HeaderCols[10]),
				FCString::Atof(*HeaderCols[11]),
				FCString::Atof(*HeaderCols[12]));
			bHasLoadedInitialControlRotation = true;
		}
		DataHeaderLineIndex = 1;
	}

	const int32 DataStartLineIndex = DataHeaderLineIndex + 1;
	float LastEventTimeSeconds = 0.0f;
	bool bFoundAnyReplayEvent = false;

	for (int32 LineIndex = DataStartLineIndex; LineIndex < Lines.Num(); ++LineIndex)
	{
		TArray<FString> Cols;
		Lines[LineIndex].ParseIntoArray(Cols, TEXT(","), false);
		if (Cols.Num() < 13)
		{
			continue;
		}

		FInputFrame Frame;
		Frame.FrameIndex = FCString::Atoi(*Cols[0]);
		Frame.TimeSeconds = FCString::Atof(*Cols[1]);
		Frame.ActionName = Cols[2];
		Frame.ActionAssetPath = Cols[3];
		Frame.TriggerEvent = static_cast<ERecordedInputTriggerEvent>(FCString::Atoi(*Cols[4]));
		Frame.ValueType = static_cast<ERecordedInputValueType>(FCString::Atoi(*Cols[5]));
		Frame.Value = FVector(
			FCString::Atof(*Cols[6]),
			FCString::Atof(*Cols[7]),
			FCString::Atof(*Cols[8]));
		ParsePipeSeparated(Cols[9], Frame.KeyNames);
		ParsePipeSeparated(Cols[10], Frame.ContextAssetPaths);
		ParsePipeSeparatedInts(Cols[11], Frame.ContextPriorities);
		Frame.bApplyContextsOnReplay = Cols[12] == TEXT("1");

		if (InputReplaySerialization::IsReplayEndActionName(Frame.ActionName))
		{
			LoadedReplayDurationSeconds = FMath::Max(LoadedReplayDurationSeconds, Frame.TimeSeconds);
			bHasLoadedReplayTerminalMarker = true;
			continue;
		}

		LastEventTimeSeconds = FMath::Max(LastEventTimeSeconds, Frame.TimeSeconds);
		bFoundAnyReplayEvent = true;
		InputFrames.Add(Frame);
	}

	if (!bHasLoadedReplayTerminalMarker && bFoundAnyReplayEvent)
	{
		LoadedReplayDurationSeconds = LastEventTimeSeconds;
	}

	return bFoundAnyReplayEvent || bHasLoadedReplayTerminalMarker;
}

UEnhancedInputLocalPlayerSubsystem* UInputReplayerComponent::ResolveInputSubsystem() const
{
	APlayerController* PlayerController = nullptr;
	if (const APawn* PawnOwner = Cast<APawn>(GetOwner()))
	{
		PlayerController = Cast<APlayerController>(PawnOwner->GetController());
	}
	else
	{
		PlayerController = Cast<APlayerController>(GetOwner());
	}

	if (!PlayerController && GetWorld())
	{
		PlayerController = GetWorld()->GetFirstPlayerController();
	}

	ULocalPlayer* LocalPlayer = PlayerController ? PlayerController->GetLocalPlayer() : nullptr;
	return LocalPlayer ? LocalPlayer->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
}

void UInputReplayerComponent::ActivateLoadedContexts()
{
	if (!ActiveReplayContexts.IsEmpty())
	{
		return;
	}

	UEnhancedInputLocalPlayerSubsystem* Subsystem = ResolveInputSubsystem();
	if (!Subsystem)
	{
		UE_LOG(LogTemp, Warning, TEXT("InputReplayer: no EnhancedInputLocalPlayerSubsystem, cannot activate replay contexts"));
		return;
	}

	TSet<FString> AddedContextPaths;
	for (const FInputFrame& Frame : InputFrames)
	{
		if (!Frame.bApplyContextsOnReplay)
		{
			continue;
		}

		for (int32 ContextIndex = 0; ContextIndex < Frame.ContextAssetPaths.Num(); ++ContextIndex)
		{
			const FString& ContextPath = Frame.ContextAssetPaths[ContextIndex];
			if (ContextPath.IsEmpty() || AddedContextPaths.Contains(ContextPath))
			{
				continue;
			}

			if (UInputMappingContext* Context = LoadObject<UInputMappingContext>(nullptr, *ContextPath))
			{
				// Only remove contexts we own when stopping replay.
				AddedContextPaths.Add(ContextPath);
				if (Subsystem->HasMappingContext(Context))
				{
					continue;
				}
				const int32 Priority = Frame.ContextPriorities.IsValidIndex(ContextIndex) ? Frame.ContextPriorities[ContextIndex] : 0;
				Subsystem->AddMappingContext(Context, Priority);
				ActiveReplayContexts.Add(Context);
				UE_LOG(LogTemp, Log, TEXT("InputReplayer: activated mapping context %s with priority %d"), *ContextPath, Priority);
			}
			else
			{
				UE_LOG(LogTemp, Warning, TEXT("InputReplayer: failed to load mapping context %s"), *ContextPath);
			}
		}
	}

	UE_LOG(LogTemp, Log, TEXT("InputReplayer: activated %d replay mapping contexts"), ActiveReplayContexts.Num());
}

void UInputReplayerComponent::DeactivateLoadedContexts()
{
	if (ActiveReplayContexts.IsEmpty())
	{
		return;
	}

	if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ResolveInputSubsystem())
	{
		for (UInputMappingContext* Context : ActiveReplayContexts)
		{
			if (Context)
			{
				Subsystem->RemoveMappingContext(Context);
			}
		}
	}

	ActiveReplayContexts.Reset();
}

void UInputReplayerComponent::ApplyNoLagCameraStart()
{
	RestoreSpringArmLagSettings();

	if (!bDisableSpringArmLagOnReplayStart || !GetOwner())
	{
		return;
	}

	TInlineComponentArray<USpringArmComponent*> SpringArmComponents(GetOwner());
	for (USpringArmComponent* SpringArm : SpringArmComponents)
	{
		if (!SpringArm)
		{
			continue;
		}

		TweakedSpringArms.Add(SpringArm);
		CachedSpringArmCameraLag.Add(SpringArm->bEnableCameraLag);
		CachedSpringArmRotationLag.Add(SpringArm->bEnableCameraRotationLag);

		SpringArm->bEnableCameraLag = false;
		SpringArm->bEnableCameraRotationLag = false;
	}
}

void UInputReplayerComponent::RestoreSpringArmLagSettings()
{
	for (int32 Index = 0; Index < TweakedSpringArms.Num(); ++Index)
	{
		USpringArmComponent* SpringArm = TweakedSpringArms[Index].Get();
		if (!SpringArm)
		{
			continue;
		}

		if (CachedSpringArmCameraLag.IsValidIndex(Index))
		{
			SpringArm->bEnableCameraLag = CachedSpringArmCameraLag[Index];
		}

		if (CachedSpringArmRotationLag.IsValidIndex(Index))
		{
			SpringArm->bEnableCameraRotationLag = CachedSpringArmRotationLag[Index];
		}
	}

	TweakedSpringArms.Reset();
	CachedSpringArmCameraLag.Reset();
	CachedSpringArmRotationLag.Reset();
}

void UInputReplayerComponent::ApplyReplayFrame(const FInputFrame& Frame)
{
	LastAppliedFrame = Frame;
	bHasLastAppliedFrame = true;
	RecentlyAppliedFrames.Add(Frame);

	if (!Frame.ActionAssetPath.IsEmpty())
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem = ResolveInputSubsystem())
		{
			if (const UInputAction* Action = LoadObject<UInputAction>(nullptr, *Frame.ActionAssetPath))
			{
				if (DebugLoggedFrameCount < 5 || Frame.FrameIndex % 120 == 0 || Frame.FrameIndex + 1 == InputFrames.Num())
				{
					UE_LOG(LogTemp, Log, TEXT("InputReplayer: dispatch frame=%d time=%.3f action=%s trigger=%d value=(%.3f, %.3f, %.3f)"),
						Frame.FrameIndex,
						Frame.TimeSeconds,
						*Frame.ActionName,
						static_cast<int32>(Frame.TriggerEvent),
						Frame.Value.X,
						Frame.Value.Y,
						Frame.Value.Z);
					++DebugLoggedFrameCount;
				}
				Subsystem->InjectInputForAction(Action, ToInputActionValue(Frame), {}, {});
				return;
			}

			UE_LOG(LogTemp, Warning, TEXT("InputReplayer: failed to load action asset %s"), *Frame.ActionAssetPath);
			return;
		}

		UE_LOG(LogTemp, Warning, TEXT("InputReplayer: no subsystem available to inject action %s"), *Frame.ActionName);
		return;
	}

	UE_LOG(LogTemp, Warning, TEXT("InputReplayer: frame %d missing action asset path"), Frame.FrameIndex);
}
