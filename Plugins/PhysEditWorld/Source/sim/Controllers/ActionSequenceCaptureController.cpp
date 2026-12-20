#include "Controllers/ActionSequenceCaptureController.h"
#include "Input/InputRecorderComponent.h"
#include "Physics/PhysicsSettingsController.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Kismet/GameplayStatics.h"
#include "Paths/FactoryPathUtils.h"
#include "EngineUtils.h"
#include "Viewport/FactoryViewportStatus.h"

namespace
{
	static constexpr TCHAR RuntimeTuneRevision[] = TEXT("SIM_RTREV_20260407_02");

	static FString ExtractSceneIDFromRecordedInputFilename(const FString& InFilePath)
	{
		FString BaseName = FPaths::GetBaseFilename(InFilePath);
		TArray<FString> Tokens;
		BaseName.ParseIntoArray(Tokens, TEXT("_"), true);
		if (Tokens.Num() >= 3)
		{
			const FString& MaybeDateToken = Tokens[Tokens.Num() - 2];
			const FString& MaybeTimeToken = Tokens[Tokens.Num() - 1];
			if (MaybeDateToken.Len() == 8 && MaybeDateToken.IsNumeric()
				&& MaybeTimeToken.Len() == 6 && MaybeTimeToken.IsNumeric())
			{
				Tokens.SetNum(Tokens.Num() - 2, EAllowShrinking::No);
				BaseName = FString::Join(Tokens, TEXT("_"));
			}
		}

		return FFactoryViewportStatus::NormalizeSceneID(BaseName);
	}

	static bool TryResolveRecordedInputDurationSeconds(const FString& InFilePath, double& OutDurationSeconds)
	{
		OutDurationSeconds = 0.0;

		FString FileContent;
		if (!FFileHelper::LoadFileToString(FileContent, *InFilePath))
		{
			return false;
		}

		TArray<FString> Lines;
		FileContent.ParseIntoArrayLines(Lines);
		if (Lines.Num() <= 1)
		{
			return false;
		}

		const int32 DataStartLineIndex = Lines[0].StartsWith(TEXT("player_initial_transform,"), ESearchCase::IgnoreCase) ? 2 : 1;
		bool bFoundDuration = false;
		for (int32 LineIndex = DataStartLineIndex; LineIndex < Lines.Num(); ++LineIndex)
		{
			TArray<FString> Columns;
			Lines[LineIndex].ParseIntoArray(Columns, TEXT(","), false);
			if (Columns.Num() < 2)
			{
				continue;
			}

			const double ParsedSeconds = FCString::Atod(*Columns[1]);
			if (!FMath::IsFinite(ParsedSeconds))
			{
				continue;
			}

			OutDurationSeconds = FMath::Max(OutDurationSeconds, ParsedSeconds);
			bFoundDuration = true;
		}

		return bFoundDuration;
	}

	static double ResolveRecordedDurationSecondsForScene(const FString& InSceneID)
	{
		const FString NormalizedSceneID = FFactoryViewportStatus::NormalizeSceneID(InSceneID);
		if (NormalizedSceneID.IsEmpty())
		{
			return 0.0;
		}

		const FString RecordedInputsRoot = FFactoryPathUtils::GetRecordedInputsRootDirectory();
		TArray<FString> CsvFiles;
		const FString SceneDirectory = RecordedInputsRoot / NormalizedSceneID;
		if (IFileManager::Get().DirectoryExists(*SceneDirectory))
		{
			IFileManager::Get().FindFilesRecursive(CsvFiles, *SceneDirectory, TEXT("*.csv"), true, false);
		}
		else
		{
			TArray<FString> RootCsvNames;
			IFileManager::Get().FindFiles(RootCsvNames, *(RecordedInputsRoot / TEXT("*.csv")), true, false);
			for (const FString& RootCsvName : RootCsvNames)
			{
				const FString RootCsvPath = RecordedInputsRoot / RootCsvName;
				if (ExtractSceneIDFromRecordedInputFilename(RootCsvPath).Equals(NormalizedSceneID, ESearchCase::IgnoreCase))
				{
					CsvFiles.Add(RootCsvPath);
				}
			}
		}

		CsvFiles.Sort();

		double TotalDurationSeconds = 0.0;
		for (const FString& CsvFilePath : CsvFiles)
		{
			double DurationSeconds = 0.0;
			if (TryResolveRecordedInputDurationSeconds(CsvFilePath, DurationSeconds))
			{
				TotalDurationSeconds += DurationSeconds;
			}
		}

		return TotalDurationSeconds;
	}
}

AActionSequenceCaptureController::AActionSequenceCaptureController()
{
	PrimaryActorTick.bCanEverTick = true;
	LowPhysicsSettings.GravityMultiplier = 0.1f;
	MediumPhysicsSettings.GravityMultiplier = 1.0f;
	HighPhysicsSettings.GravityMultiplier = 10.0f;
	CurrentPhysicsSettings = MediumPhysicsSettings;
}

void AActionSequenceCaptureController::BeginPlay()
{
	Super::BeginPlay();

	// Force-enable runtime fallback in existing placed instances.
	bForceGlobalAnimRateFromPhysicsPreset = true;
	// Time dilation was only for diagnosis; keep gameplay speed normal.
	bForceGlobalTimeDilationFromPhysicsPreset = false;
	// Only slow animation while actually airborne.
	bAffectOnlyWhenFalling = true;

	SceneID = ResolveSceneID();
	FFactoryViewportStatus::SetCurrentRecordingScene(SceneID);
	FFactoryViewportStatus::SetRecordedDurationForScene(SceneID, ResolveRecordedDurationSecondsForScene(SceneID));

	for (TActorIterator<APhysicsSettingsController> It(GetWorld()); It; ++It)
	{
		PhysicsSettingsController = *It;
		break;
	}
	if (!PhysicsSettingsController)
	{
		PhysicsSettingsController = GetWorld()->SpawnActor<APhysicsSettingsController>();
		UE_LOG(LogTemp, Log, TEXT("ActionSequenceCaptureController: auto spawned PhysicsSettingsController"));
	}

	if (ACharacter* Character = UGameplayStatics::GetPlayerCharacter(this, 0))
	{
		RecorderComp = Character->FindComponentByClass<UInputRecorderComponent>();
	}

	if (APlayerController* PlayerController = UGameplayStatics::GetPlayerController(this, 0))
	{
		EnableInput(PlayerController);
		if (!InputComponent)
		{
			UE_LOG(LogTemp, Warning, TEXT("Capture controller has no input component"));
			return;
		}
		InputComponent->BindKey(EKeys::R, IE_Pressed, this, &AActionSequenceCaptureController::OnStartRecording);
		InputComponent->BindKey(EKeys::T, IE_Pressed, this, &AActionSequenceCaptureController::OnStopAndSave);
		InputComponent->BindKey(EKeys::One, IE_Pressed, this, &AActionSequenceCaptureController::OnApplyLowPhysicsPreset);
		InputComponent->BindKey(EKeys::Two, IE_Pressed, this, &AActionSequenceCaptureController::OnApplyMediumPhysicsPreset);
		InputComponent->BindKey(EKeys::Three, IE_Pressed, this, &AActionSequenceCaptureController::OnApplyHighPhysicsPreset);
	}

	UE_LOG(LogTemp, Log, TEXT("ActionSequenceCaptureController: initialized | SceneID=%s | Recorder=%s | PhysicsSettingsController=%s"),
		*SceneID,
		RecorderComp ? TEXT("OK") : TEXT("Missing"),
		PhysicsSettingsController ? TEXT("OK") : TEXT("Missing"));
	UE_LOG(LogTemp, Log, TEXT("ActionSequenceCaptureController: physics presets | Low=%.3fG | Medium=%.3fG | High=%.3fG | CurrentConfigJson=%s"),
		LowPhysicsSettings.GravityMultiplier,
		MediumPhysicsSettings.GravityMultiplier,
		HighPhysicsSettings.GravityMultiplier,
		*CurrentPhysicalConfigJsonPath);
	UE_LOG(LogTemp, Verbose, TEXT("[%s] ActionSequenceCaptureController BeginPlay"), RuntimeTuneRevision);

	ApplyRuntimeAnimTuning(true);
}

void AActionSequenceCaptureController::ApplyPhysicsSettings(const FManagedPhysicsSettings& InSettings)
{
	CurrentPhysicsSettings = InSettings;
	if (PhysicsSettingsController)
	{
		PhysicsSettingsController->ApplyPhysicsSettings(InSettings);
		UE_LOG(LogTemp, Log, TEXT("[%s] ActionSequenceCaptureController: applied physics preset (gravity %.3fG)"), RuntimeTuneRevision, CurrentPhysicsSettings.GravityMultiplier);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("ActionSequenceCaptureController: no PhysicsSettingsController in scene"));
	}

	ApplyRuntimeAnimTuning(true);
}

void AActionSequenceCaptureController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	ApplyRuntimeAnimTuning(false);
}

void AActionSequenceCaptureController::ApplyRuntimeAnimTuning(bool bVerboseLog)
{
	if (!GetWorld())
	{
		return;
	}

	if (!bForceGlobalAnimRateFromPhysicsPreset && !bForceGlobalTimeDilationFromPhysicsPreset)
	{
		return;
	}

	float EffectiveGravityMultiplier = CurrentPhysicsSettings.GravityMultiplier;
	if (PhysicsSettingsController)
	{
		EffectiveGravityMultiplier = PhysicsSettingsController->CurrentSettings.GravityMultiplier;
	}
	else if (const AWorldSettings* WS = GetWorld()->GetWorldSettings())
	{
		if (WS->bWorldGravitySet)
		{
			EffectiveGravityMultiplier = FMath::Abs(WS->WorldGravityZ / 980.0f);
		}
	}

	float TargetRate;
	if (EffectiveGravityMultiplier >= 5.0f)
	{
		TargetRate = HighGravityGlobalAnimRateScale;
	}
	else
	{
		// y = x^3 cubic curve: rate stays near LowGravity value at low G, rises steeply toward 1G.
		// At 0.1G → 0.181, at 0.25G → 0.193, at 0.5G → 0.283, at 1.0G → 1.0
		const float G = FMath::Clamp(EffectiveGravityMultiplier, 0.0f, 1.0f);
		const float CubicT = G * G * G;
		TargetRate = FMath::Lerp(LowGravityGlobalAnimRateScale, NormalGravityGlobalAnimRateScale, CubicT);
	}

	int32 AppliedCount = 0;
	int32 CharacterCount = 0;
	int32 MeshCount = 0;
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Character = *It;
		if (!IsValid(Character))
		{
			continue;
		}
		++CharacterCount;

		const UCharacterMovementComponent* MoveComp = Character->GetCharacterMovement();
		USkeletalMeshComponent* MeshComp = Character->GetMesh();
		if (!MeshComp)
		{
			continue;
		}
		++MeshCount;

		const bool bApplySlowRate = !bAffectOnlyWhenFalling || (MoveComp && MoveComp->IsFalling());
		const float DesiredRate = bApplySlowRate ? TargetRate : 1.0f;
		const float ClampedRate = FMath::Max(DesiredRate, 0.01f);
		if (!FMath::IsNearlyEqual(MeshComp->GlobalAnimRateScale, ClampedRate, KINDA_SMALL_NUMBER))
		{
			MeshComp->GlobalAnimRateScale = ClampedRate;
			++AppliedCount;
		}
	}

	if (bForceGlobalTimeDilationFromPhysicsPreset)
	{
		float TargetDilation;
		if (EffectiveGravityMultiplier >= 5.0f)
		{
			TargetDilation = HighGravityTimeDilation;
		}
		else
		{
			const float G = FMath::Clamp(EffectiveGravityMultiplier, 0.0f, 1.0f);
			const float CubicT = G * G * G;
			TargetDilation = FMath::Lerp(LowGravityTimeDilation, NormalGravityTimeDilation, CubicT);
		}
		UGameplayStatics::SetGlobalTimeDilation(GetWorld(), FMath::Max(TargetDilation, 0.01f));
	}

	if (AppliedCount > 0 || bVerboseLog)
	{
		const AWorldSettings* WS = GetWorld()->GetWorldSettings();
		UE_LOG(LogTemp, Log, TEXT("[%s] ActionSequenceCaptureController: runtime tune | enabled(rate=%s,time=%s) chars=%d meshes=%d changed=%d | rate=%.3f | gravity=%.3fG (effective)"),
			RuntimeTuneRevision,
			bForceGlobalAnimRateFromPhysicsPreset ? TEXT("true") : TEXT("false"),
			bForceGlobalTimeDilationFromPhysicsPreset ? TEXT("true") : TEXT("false"),
			CharacterCount,
			MeshCount,
			AppliedCount,
			TargetRate,
			EffectiveGravityMultiplier);
		UE_LOG(LogTemp, Log, TEXT("[%s] ActionSequenceCaptureController: world gravity snapshot | bWorldGravitySet=%s | WorldGravityZ=%.3f | PhysicsControllerCurrent=%.3fG"),
			RuntimeTuneRevision,
			(WS && WS->bWorldGravitySet) ? TEXT("true") : TEXT("false"),
			WS ? WS->WorldGravityZ : 0.0f,
			PhysicsSettingsController ? PhysicsSettingsController->CurrentSettings.GravityMultiplier : -1.0f);
	}
}

void AActionSequenceCaptureController::OnStartRecording()
{
	// The pawn may have spawned after this actor, or changed since the last take.
	ACharacter* Player = UGameplayStatics::GetPlayerCharacter(this, 0);
	RecorderComp = Player ? Player->FindComponentByClass<UInputRecorderComponent>() : nullptr;
	if (RecorderComp && !RecorderComp->IsRecording())
	{
		RecorderComp->StartRecording();
		if (!RecorderComp->IsRecording()) return;
		UE_LOG(LogTemp, Log, TEXT("ActionSequenceCaptureController: [R] start recording with current physics preset (gravity %.3fG)"), CurrentPhysicsSettings.GravityMultiplier);
	}
	else if (!RecorderComp)
	{
		UE_LOG(LogTemp, Warning, TEXT("ActionSequenceCaptureController: InputRecorderComponent not found on the player character"));
	}
}

void AActionSequenceCaptureController::OnStopAndSave()
{
	if (IsValid(RecorderComp) && RecorderComp->IsRecording())
	{
		SceneID = ResolveSceneID();
		FFactoryViewportStatus::SetCurrentRecordingScene(SceneID);
		RecorderComp->StopAndSave(SceneID);
		if (RecorderComp->LastSavedRecordingPath.IsEmpty()) return;
		FFactoryViewportStatus::AddRecordedDuration(SceneID, RecorderComp->GetLastSavedRecordingDurationSeconds());
		UE_LOG(LogTemp, Log, TEXT("ActionSequenceCaptureController: [T] stop recording and save"));
	}
}

void AActionSequenceCaptureController::OnApplyLowPhysicsPreset()    { ApplyPhysicsSettings(LowPhysicsSettings); }
void AActionSequenceCaptureController::OnApplyMediumPhysicsPreset() { ApplyPhysicsSettings(MediumPhysicsSettings); }
void AActionSequenceCaptureController::OnApplyHighPhysicsPreset()   { ApplyPhysicsSettings(HighPhysicsSettings); }

FString AActionSequenceCaptureController::ResolveSceneID() const
{
	if (const UWorld* World = GetWorld())
	{
		return FFactoryViewportStatus::NormalizeSceneID(FPackageName::GetShortName(World->GetOutermost()->GetName()));
	}

	return TEXT("UnknownLevel");
}
