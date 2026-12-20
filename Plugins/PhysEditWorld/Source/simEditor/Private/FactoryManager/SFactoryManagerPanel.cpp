#include "FactoryManager/SFactoryManagerPanel.h"

#include "Cameras/ManagedCameraConfigJson.h"
#include "Camera/CameraComponent.h"
#include "CineCameraActor.h"
#include "Controllers/ActionSequenceCaptureController.h"
#include "Editor.h"
#include "FactoryManager/FactoryManagerSettings.h"
#include "FactoryManager/FactoryGenerationBoundsJson.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IDetailsView.h"
#include "Input/InputRecorderComponent.h"
#include "Input/InputReplayerComponent.h"
#include "Async/Async.h"
#include "Widgets/Notifications/INotificationWidget.h"
#include "Modules/ModuleManager.h"
#include "MoviePipeline/MoviePipelinePhysicsConfigSetting.h"
#include "MoviePipelinePrimaryConfig.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "Paths/FactoryPathUtils.h"
#include "Physics/ManagedPhysicsConfigJson.h"
#include "Physics/ManagedPhysicsPresetAsset.h"
#include "Physics/PhysicsSettingsController.h"
#include "Replay/ReplayBatchController.h"
#include "Viewport/FactoryViewportStatus.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/TriggerBox.h"
#include "Components/BoxComponent.h"
#include "PropertyEditorModule.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SExpandableArea.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Layout/SSeparator.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"
#include "EngineUtils.h"
#include "Engine/World.h"
#include "Engine/Selection.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/WorldSettings.h"
#include "Materials/MaterialInterface.h"
#include "Misc/FileHelper.h"
#include "Misc/MessageDialog.h"
#include "ObjectTools.h"
#include "Misc/PackageName.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace FactoryManager
{
	struct FRecordingProgressScanState
	{
		TAtomic<int32> TotalFiles { 0 };
		TAtomic<int32> ProcessedFiles { 0 };
		TAtomic<bool> bFinished { false };
		TAtomic<bool> bSucceeded { true };
		TMap<FString, double> ProgressByLevel;
		FString ErrorMessage;
	};

	class FRecordingProgressNotificationWidget final : public INotificationWidget
	{
	public:
		~FRecordingProgressNotificationWidget() = default;

		explicit FRecordingProgressNotificationWidget(const TSharedRef<FRecordingProgressScanState, ESPMode::ThreadSafe>& InState)
			: State(InState)
		{
			Widget =
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text_Lambda([State = State]()
					{
						const int32 TotalFiles = State->TotalFiles.Load();
						const int32 ProcessedFiles = State->ProcessedFiles.Load();
						if (State->bFinished.Load())
						{
							return State->bSucceeded.Load()
								? FText::FromString(FString::Printf(TEXT("Work progress refreshed (%d sequence files)."), TotalFiles))
								: FText::FromString(TEXT("Failed to refresh work progress."));
						}

						if (TotalFiles <= 0)
						{
							return FText::FromString(TEXT("Scanning recorded input files..."));
						}

						return FText::FromString(FString::Printf(TEXT("Refreshing work progress: %d / %d"), ProcessedFiles, TotalFiles));
					})
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 0.0f, 0.0f, 4.0f)
				[
					SNew(STextBlock)
					.Text_Lambda([State = State]()
					{
						if (State->bFinished.Load())
						{
							return State->bSucceeded.Load()
								? FText::FromString(TEXT("Recorded interaction durations have been aggregated per level."))
								: FText::FromString(State->ErrorMessage);
						}

						const int32 TotalFiles = State->TotalFiles.Load();
						if (TotalFiles <= 0)
						{
							return FText::FromString(TEXT("Enumerating csv files under Saved/RecordedInputs..."));
						}

						const float Progress = static_cast<float>(State->ProcessedFiles.Load()) / static_cast<float>(TotalFiles);
						return FText::FromString(FString::Printf(TEXT("%s"), *FText::AsPercent(Progress).ToString()));
					})
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SProgressBar)
					.Percent_Lambda([State = State]() -> TOptional<float>
					{
						const int32 TotalFiles = State->TotalFiles.Load();
						if (TotalFiles <= 0)
						{
							return TOptional<float>();
						}

						return static_cast<float>(State->ProcessedFiles.Load()) / static_cast<float>(TotalFiles);
					})
				];
		}

		virtual void OnSetCompletionState(SNotificationItem::ECompletionState InCompletionState) override
		{
		}

		virtual TSharedRef<SWidget> AsWidget() override
		{
			return Widget.ToSharedRef();
		}

	private:
		TSharedRef<FRecordingProgressScanState, ESPMode::ThreadSafe> State;
		TSharedPtr<SWidget> Widget;
	};

	template <typename TObjectType>
	static TObjectType* GetUsableObject(TObjectType* Object)
	{
		return IsValid(Object) ? Object : nullptr;
	}

	static bool IsUsableWorld(UWorld* World)
	{
		return IsValid(World) && !World->bIsTearingDown;
	}

	template <typename TActorType>
	static TActorType* GetUsableActor(TActorType* Actor, UWorld* ExpectedWorld = nullptr)
	{
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed())
		{
			return nullptr;
		}

		if (ExpectedWorld && Actor->GetWorld() != ExpectedWorld)
		{
			return nullptr;
		}

		return Actor;
	}

	static UWorld* GetEditorWorld()
	{
		if (!GEditor)
		{
			return nullptr;
		}

		for (const FWorldContext& WorldContext : GEditor->GetWorldContexts())
		{
			if (WorldContext.WorldType != EWorldType::Editor)
			{
				continue;
			}

			if (UWorld* World = GetUsableObject(WorldContext.World()))
			{
				if (IsUsableWorld(World))
				{
					return World;
				}
			}
		}

		if (UWorld* FallbackWorld = GetUsableObject(GEditor->GetEditorWorldContext().World()))
		{
			if (IsUsableWorld(FallbackWorld))
			{
				return FallbackWorld;
			}
		}

		return nullptr;
	}

	static FString GetLevelSceneID(UWorld* World)
	{
		return World ? FFactoryViewportStatus::NormalizeSceneID(FPackageName::GetShortName(World->GetOutermost()->GetName())) : TEXT("UnknownLevel");
	}

	static FString FormatRecordedDuration(const double InSeconds)
	{
		return FFactoryViewportStatus::FormatDuration(InSeconds);
	}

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

	static FString ExtractSceneIDFromRecordedInputPath(const FString& InFilePath)
	{
		FString RelativePath;
		if (FFactoryPathUtils::TryConvertAbsolutePathToRelativeUnderRoot(
			InFilePath,
			FFactoryPathUtils::GetRecordedInputsRootDirectory(),
			RelativePath))
		{
			TArray<FString> PathTokens;
			RelativePath.ParseIntoArray(PathTokens, TEXT("/"), true);
			if (PathTokens.Num() >= 2 && !PathTokens[0].IsEmpty())
			{
				return FFactoryViewportStatus::NormalizeSceneID(PathTokens[0]);
			}
		}

		return ExtractSceneIDFromRecordedInputFilename(InFilePath);
	}

	struct FRecordedInputScanItem
	{
		FString CsvFilePath;
		FString SceneID;
	};

	static TArray<FRecordedInputScanItem> BuildRecordedInputScanItems()
	{
		TArray<FRecordedInputScanItem> ScanItems;

		const FString RecordedInputsRoot = FFactoryPathUtils::GetRecordedInputsRootDirectory();
		TArray<FString> SceneFolders;
		IFileManager::Get().FindFiles(SceneFolders, *(RecordedInputsRoot / TEXT("*")), false, true);
		SceneFolders.RemoveAll([](const FString& FolderName)
		{
			return FolderName.StartsWith(TEXT("."));
		});
		SceneFolders.Sort();

		const bool bHasSceneFolders = SceneFolders.Num() > 0;
		for (const FString& SceneFolder : SceneFolders)
		{
			const FString SceneID = FFactoryViewportStatus::NormalizeSceneID(SceneFolder);
			if (SceneID.IsEmpty())
			{
				continue;
			}

			TArray<FString> SceneCsvFiles;
			IFileManager::Get().FindFilesRecursive(
				SceneCsvFiles,
				*(RecordedInputsRoot / SceneFolder),
				TEXT("*.csv"),
				true,
				false);
			SceneCsvFiles.Sort();

			for (const FString& CsvFilePath : SceneCsvFiles)
			{
				FRecordedInputScanItem& Item = ScanItems.AddDefaulted_GetRef();
				Item.CsvFilePath = CsvFilePath;
				Item.SceneID = SceneID;
			}
		}

		if (bHasSceneFolders)
		{
			return ScanItems;
		}

		// Legacy compatibility: older recordings could live directly under Saved/RecordedInputs.
		TArray<FString> LegacyCsvFiles;
		IFileManager::Get().FindFiles(LegacyCsvFiles, *(RecordedInputsRoot / TEXT("*.csv")), true, false);
		LegacyCsvFiles.Sort();
		for (const FString& LegacyCsvName : LegacyCsvFiles)
		{
			const FString LegacyCsvPath = RecordedInputsRoot / LegacyCsvName;
			const FString SceneID = ExtractSceneIDFromRecordedInputPath(LegacyCsvPath);
			if (SceneID.IsEmpty())
			{
				continue;
			}

			FRecordedInputScanItem& Item = ScanItems.AddDefaulted_GetRef();
			Item.CsvFilePath = LegacyCsvPath;
			Item.SceneID = SceneID;
		}

		return ScanItems;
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

	static TMap<FString, double> BuildRecordingProgressMapFromDisk(const TSharedPtr<FRecordingProgressScanState, ESPMode::ThreadSafe>& InScanState = nullptr)
	{
		TMap<FString, double> ProgressByLevel;
		const TArray<FRecordedInputScanItem> ScanItems = BuildRecordedInputScanItems();

		if (InScanState.IsValid())
		{
			InScanState->TotalFiles.Store(ScanItems.Num());
		}

		for (int32 FileIndex = 0; FileIndex < ScanItems.Num(); ++FileIndex)
		{
			const FRecordedInputScanItem& ScanItem = ScanItems[FileIndex];
			const FString& CsvFile = ScanItem.CsvFilePath;
			const FString& SceneID = ScanItem.SceneID;
			if (SceneID.IsEmpty())
			{
				if (InScanState.IsValid())
				{
					InScanState->ProcessedFiles.Store(FileIndex + 1);
				}
				continue;
			}

			double DurationSeconds = 0.0;
			if (!TryResolveRecordedInputDurationSeconds(CsvFile, DurationSeconds))
			{
				if (InScanState.IsValid())
				{
					InScanState->ProcessedFiles.Store(FileIndex + 1);
				}
				continue;
			}

			ProgressByLevel.FindOrAdd(SceneID) += DurationSeconds;
			if (InScanState.IsValid())
			{
				InScanState->ProcessedFiles.Store(FileIndex + 1);
			}
		}

		return ProgressByLevel;
	}

	static void ApplyRecordingProgressToSettings(UFactoryManagerSettings* Settings, const TMap<FString, double>& InProgressByLevel)
	{
		if (!Settings)
		{
			return;
		}

		Settings->Modify();
		Settings->RecordingProgressByLevel.Reset();

		TArray<FString> LevelNames;
		InProgressByLevel.GenerateKeyArray(LevelNames);
		LevelNames.Sort();

		for (const FString& LevelName : LevelNames)
		{
			FFactoryLevelRecordingProgress& Entry = Settings->RecordingProgressByLevel.AddDefaulted_GetRef();
			Entry.LevelName = LevelName;
			Entry.RecordedSeconds = InProgressByLevel.FindRef(LevelName);
			Entry.RecordedDurationText = FormatRecordedDuration(Entry.RecordedSeconds);
		}

		const double CurrentLevelSeconds = InProgressByLevel.FindRef(Settings->SceneID);
		Settings->CurrentLevelRecordedSeconds = CurrentLevelSeconds;
		Settings->CurrentLevelRecordedDurationText = FormatRecordedDuration(CurrentLevelSeconds);
	}

	static void SyncViewportRecordingProgress(UFactoryManagerSettings* Settings)
	{
		if (!Settings)
		{
			return;
		}

		TMap<FString, double> ProgressByLevel;
		for (const FFactoryLevelRecordingProgress& Entry : Settings->RecordingProgressByLevel)
		{
			ProgressByLevel.Add(Entry.LevelName, Entry.RecordedSeconds);
		}

		FFactoryViewportStatus::SetRecordingProgressMap(ProgressByLevel);
		FFactoryViewportStatus::SetCurrentRecordingScene(Settings->SceneID);
	}

	template <typename TActorType>
	static TActorType* FindFirstActor(UWorld* World)
	{
		if (!IsUsableWorld(World))
		{
			return nullptr;
		}

		for (TActorIterator<TActorType> It(World); It; ++It)
		{
			if (TActorType* Actor = GetUsableActor<TActorType>(*It, World))
			{
				return Actor;
			}
		}

		return nullptr;
	}

	template <typename TComponentType>
	static TComponentType* EnsureComponent(AActor* Owner)
	{
		if (!Owner)
		{
			return nullptr;
		}

		if (TComponentType* Existing = Owner->FindComponentByClass<TComponentType>())
		{
			return Existing;
		}

		Owner->Modify();
		TComponentType* NewComponent = NewObject<TComponentType>(Owner, TComponentType::StaticClass(), NAME_None, RF_Transactional);
		Owner->AddInstanceComponent(NewComponent);
		NewComponent->OnComponentCreated();
		NewComponent->RegisterComponent();
		return NewComponent;
	}

	static ACharacter* ResolveCharacter(UWorld* World, UFactoryManagerSettings* Settings)
	{
		if (!IsUsableWorld(World) || !Settings)
		{
			return nullptr;
		}

		if (ACharacter* ExistingCharacter = GetUsableActor(Settings->TargetCharacter.Get(), World))
		{
			return ExistingCharacter;
		}

		Settings->TargetCharacter.Reset();

		if (ACharacter* FirstCharacter = FindFirstActor<ACharacter>(World))
		{
			Settings->TargetCharacter = FirstCharacter;
			return FirstCharacter;
		}

		TSubclassOf<ACharacter> SpawnClass = Settings->CharacterClassToSpawn.LoadSynchronous();
		if (!SpawnClass)
		{
			if (AWorldSettings* WorldSettings = World->GetWorldSettings())
			{
				if (TSubclassOf<AGameModeBase> DefaultGameMode = WorldSettings->DefaultGameMode)
				{
					if (const AGameModeBase* GameModeCDO = Cast<AGameModeBase>(DefaultGameMode->GetDefaultObject()))
					{
						if (UClass* DefaultPawnClass = GameModeCDO->DefaultPawnClass)
						{
							if (DefaultPawnClass->IsChildOf(ACharacter::StaticClass()))
							{
								SpawnClass = DefaultPawnClass;
							}
						}
					}
				}
			}
		}

		if (!SpawnClass)
		{
			return nullptr;
		}

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.Name = MakeUniqueObjectName(World->PersistentLevel, SpawnClass, TEXT("FactoryManagedCharacter"));
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		ACharacter* SpawnedCharacter = World->SpawnActor<ACharacter>(SpawnClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
		if (!SpawnedCharacter)
		{
			SpawnParameters.Name = NAME_None;
			SpawnedCharacter = World->SpawnActor<ACharacter>(SpawnClass, FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
		}
		if (SpawnedCharacter)
		{
			SpawnedCharacter->SetActorLabel(TEXT("FactoryManagedCharacter"));
			Settings->TargetCharacter = SpawnedCharacter;
		}

		return SpawnedCharacter;
	}

	template <typename TActorType>
	static TActorType* FindOrSpawnActor(UWorld* World, TSoftObjectPtr<TActorType>& ActorPointer, const TCHAR* Label)
	{
		if (!IsUsableWorld(World))
		{
			return nullptr;
		}

		if (TActorType* ExistingActor = GetUsableActor(ActorPointer.Get(), World))
		{
			return ExistingActor;
		}

		ActorPointer.Reset();

		if (TActorType* FoundActor = FindFirstActor<TActorType>(World))
		{
			ActorPointer = FoundActor;
			return FoundActor;
		}

		TActorType* SpawnedActor = World->SpawnActor<TActorType>();
		if (SpawnedActor)
		{
			SpawnedActor->SetActorLabel(Label);
			ActorPointer = SpawnedActor;
		}

		return SpawnedActor;
	}

	static void CollectCameraComponents(UWorld* World, TArray<UCameraComponent*>& OutCameraComponents)
	{
		OutCameraComponents.Reset();
		if (!IsUsableWorld(World))
		{
			return;
		}

		for (TActorIterator<AActor> It(World); It; ++It)
		{
			AActor* Actor = GetUsableActor<AActor>(*It, World);
			if (!Actor)
			{
				continue;
			}

			TInlineComponentArray<UCameraComponent*> CameraComponents(Actor);
			for (UCameraComponent* CameraComponent : CameraComponents)
			{
				if (!IsValid(CameraComponent)
					|| !CameraComponent->IsRegistered()
					|| CameraComponent->IsEditorOnly())
				{
					continue;
				}

				OutCameraComponents.Add(CameraComponent);
			}
		}

		OutCameraComponents.StableSort([](const UCameraComponent& Left, const UCameraComponent& Right)
		{
			const AActor* LeftOwner = Left.GetOwner();
			const AActor* RightOwner = Right.GetOwner();
			const FString LeftKey = FString::Printf(TEXT("%s.%s"), *GetNameSafe(LeftOwner), *Left.GetName());
			const FString RightKey = FString::Printf(TEXT("%s.%s"), *GetNameSafe(RightOwner), *Right.GetName());
			return LeftKey < RightKey;
		});
	}

	static void ApplyDepthMaterial(APostProcessVolume* PostProcessVolume, UMaterialInterface* DepthMaterial, bool bEnableDepthPreview)
	{
		if (!PostProcessVolume || !DepthMaterial)
		{
			return;
		}

		PostProcessVolume->Modify();
		PostProcessVolume->bUnbound = true;

		TArray<FWeightedBlendable>& Blendables = PostProcessVolume->Settings.WeightedBlendables.Array;
		const int32 ExistingIndex = Blendables.IndexOfByPredicate(
			[DepthMaterial](const FWeightedBlendable& Blendable)
			{
				return Blendable.Object == DepthMaterial;
			});

		if (bEnableDepthPreview && ExistingIndex == INDEX_NONE)
		{
			FWeightedBlendable Blendable;
			Blendable.Object = DepthMaterial;
			Blendable.Weight = 1.0f;
			Blendables.Add(Blendable);
		}
		else if (!bEnableDepthPreview && ExistingIndex != INDEX_NONE)
		{
			Blendables.RemoveAt(ExistingIndex);
		}
	}

	static void ApplyRenderOutputMode(UFactoryManagerSettings* Settings, APostProcessVolume* PostProcessVolume)
	{
		if (!Settings || !PostProcessVolume)
		{
			return;
		}

		const bool bDepthMode = Settings->RenderOutputMode == EFactoryRenderOutputMode::Depth;
		PostProcessVolume->Modify();
		PostProcessVolume->bEnabled = bDepthMode;
		ApplyDepthMaterial(PostProcessVolume, Settings->DepthPostProcessMaterial.LoadSynchronous(), bDepthMode);
	}

	static FManagedPhysicsSettings ResolvePhysicsPreset(
		const TSoftObjectPtr<UManagedPhysicsPresetAsset>& PresetAsset,
		float DefaultGravityMultiplier)
	{
		if (const UManagedPhysicsPresetAsset* LoadedPreset = PresetAsset.LoadSynchronous())
		{
			return LoadedPreset->Settings;
		}

		FManagedPhysicsSettings FallbackSettings;
		FallbackSettings.GravityMultiplier = DefaultGravityMultiplier;
		return FallbackSettings;
	}

	static FString NormalizeImportRootPath(const FString& InPath)
	{
		FString Result = InPath.TrimStartAndEnd();
		Result.ReplaceInline(TEXT("\\"), TEXT("/"));

		if (Result.IsEmpty())
		{
			Result = TEXT("/Game/Physics/GeneratedPresets");
		}

		if (!Result.StartsWith(TEXT("/Game"), ESearchCase::CaseSensitive))
		{
			Result = TEXT("/Game/") + Result.TrimStartAndEnd().TrimChar(TEXT('/'));
		}

		Result.RemoveFromEnd(TEXT("/"));
		return Result;
	}

	static FString BuildPhysicsPresetPackagePath(const FString& ImportRootPath, const FString& ResolvedJsonPath, const FString& ConfigName)
	{
		const FString ConfigRoot = FManagedPhysicsConfigJson::GetConfigRootDirectory();

		FString RelativeJsonPath;
		if (!FFactoryPathUtils::TryConvertAbsolutePathToRelativeUnderRoot(ResolvedJsonPath, ConfigRoot, RelativeJsonPath))
		{
			return FString();
		}

		FPaths::NormalizeFilename(RelativeJsonPath);
		const FString RelativeDirectory = FPaths::GetPath(RelativeJsonPath);
		const FString AssetNameSource = ConfigName.TrimStartAndEnd().IsEmpty()
			? FPaths::GetBaseFilename(RelativeJsonPath)
			: ConfigName;
		const FString AssetName = ObjectTools::SanitizeObjectName(AssetNameSource);
		if (AssetName.IsEmpty())
		{
			return FString();
		}

		FString PackagePath = NormalizeImportRootPath(ImportRootPath);
		if (!RelativeDirectory.IsEmpty())
		{
			TArray<FString> Segments;
			RelativeDirectory.ParseIntoArray(Segments, TEXT("/"), true);
			for (const FString& Segment : Segments)
			{
				const FString SanitizedSegment = ObjectTools::SanitizeObjectName(Segment);
				if (!SanitizedSegment.IsEmpty())
				{
					PackagePath /= SanitizedSegment;
				}
			}
		}

		return PackagePath / AssetName;
	}

	static bool CreateOrUpdatePhysicsPresetAsset(
		const FString& PackagePath,
		const FManagedPhysicsSettings& InSettings,
		FString& OutPackageFileName,
		FString& OutError)
	{
		if (PackagePath.IsEmpty() || !FPackageName::IsValidLongPackageName(PackagePath))
		{
			OutError = FString::Printf(TEXT("Invalid asset package path: %s"), *PackagePath);
			return false;
		}

		UPackage* Package = CreatePackage(*PackagePath);
		if (!Package)
		{
			OutError = FString::Printf(TEXT("Failed to create package: %s"), *PackagePath);
			return false;
		}

		const FString AssetName = FPackageName::GetLongPackageAssetName(PackagePath);
		const FString ObjectPath = PackagePath + TEXT(".") + AssetName;
		UManagedPhysicsPresetAsset* Asset = LoadObject<UManagedPhysicsPresetAsset>(nullptr, *ObjectPath);
		if (!Asset)
		{
			Asset = FindObject<UManagedPhysicsPresetAsset>(Package, *AssetName);
		}
		const bool bIsNewAsset = (Asset == nullptr);
		if (!Asset)
		{
			Asset = NewObject<UManagedPhysicsPresetAsset>(Package, UManagedPhysicsPresetAsset::StaticClass(), *AssetName, RF_Public | RF_Standalone | RF_Transactional);
		}

		if (!Asset)
		{
			OutError = FString::Printf(TEXT("Failed to create asset object: %s"), *PackagePath);
			return false;
		}

		Asset->Modify();
		Asset->Settings = InSettings;
		Asset->MarkPackageDirty();
		Package->MarkPackageDirty();

		if (bIsNewAsset)
		{
			FAssetRegistryModule::AssetCreated(Asset);
		}

		OutPackageFileName = FPackageName::LongPackageNameToFilename(PackagePath, FPackageName::GetAssetPackageExtension());
		if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutPackageFileName), true))
		{
			OutError = FString::Printf(TEXT("Failed to create asset directory: %s"), *OutPackageFileName);
			return false;
		}

		FSavePackageArgs SaveArgs;
		SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
		SaveArgs.SaveFlags = SAVE_NoError;

		if (!UPackage::SavePackage(Package, Asset, *OutPackageFileName, SaveArgs))
		{
			OutError = FString::Printf(TEXT("Failed to save asset package: %s"), *OutPackageFileName);
			return false;
		}

		return true;
	}

	static void ApplySceneSettings(UFactoryManagerSettings* Settings, bool bRecordingMode)
	{
		UWorld* World = GetEditorWorld();
		if (!IsUsableWorld(World) || !Settings)
		{
			return;
		}

		const FScopedTransaction Transaction(NSLOCTEXT("FactoryManager", "ApplySceneSettings", "Factory Manager Apply Scene Settings"));

		ACharacter* Character = ResolveCharacter(World, Settings);
		if (!Character)
		{
			FMessageDialog::Open(EAppMsgType::Ok, NSLOCTEXT("FactoryManager", "NoCharacter", "FactoryManager could not find or spawn a character."));
			return;
		}

		AActionSequenceCaptureController* ActionSequenceCaptureController = FindOrSpawnActor(World, Settings->ActionSequenceCaptureControllerActor, TEXT("FactoryManager_ActionSequenceCaptureController"));
		APhysicsSettingsController* PhysicsSettingsController = FindOrSpawnActor(World, Settings->PhysicsSettingsControllerActor, TEXT("FactoryManager_PhysicsSettingsController"));
		AReplayBatchController* ReplayBatchController = FindOrSpawnActor(World, Settings->ReplayBatchControllerActor, TEXT("FactoryManager_ReplayBatchController"));
		APostProcessVolume* PostProcessVolume = FindOrSpawnActor(World, Settings->PostProcessVolume, TEXT("FactoryManager_PostProcessVolume"));
		const FManagedPhysicsSettings LowPhysicsSettings = ResolvePhysicsPreset(Settings->LowPhysicsPreset, 0.1f);
		const FManagedPhysicsSettings MediumPhysicsSettings = ResolvePhysicsPreset(Settings->MediumPhysicsPreset, 1.0f);
		const FManagedPhysicsSettings HighPhysicsSettings = ResolvePhysicsPreset(Settings->HighPhysicsPreset, 10.0f);
		const FManagedPhysicsSettings InitialPhysicsSettings = ResolvePhysicsPreset(Settings->InitialPhysicsPreset, 1.0f);
		Settings->SceneID = GetLevelSceneID(World);

		UInputRecorderComponent* InputRecorderComponent = EnsureComponent<UInputRecorderComponent>(Character);
		EnsureComponent<UInputReplayerComponent>(Character);

		if (InputRecorderComponent)
		{
			InputRecorderComponent->Modify();
			InputRecorderComponent->RegisteredMappingContexts = Settings->RecordedInputContexts;
			InputRecorderComponent->RebuildRegisteredInputActions();
		}

		Character->Modify();
		Character->AutoPossessPlayer = bRecordingMode ? EAutoReceiveInput::Player0 : EAutoReceiveInput::Disabled;

		if (ActionSequenceCaptureController)
		{
			ActionSequenceCaptureController->Modify();
			ActionSequenceCaptureController->SceneID = Settings->SceneID;
			ActionSequenceCaptureController->LowPhysicsSettings = LowPhysicsSettings;
			ActionSequenceCaptureController->MediumPhysicsSettings = MediumPhysicsSettings;
			ActionSequenceCaptureController->HighPhysicsSettings = HighPhysicsSettings;
			ActionSequenceCaptureController->CurrentPhysicalConfigJsonPath = Settings->PhysicalConfigJsonPath;
		}

		if (ReplayBatchController)
		{
			ReplayBatchController->Modify();
			ReplayBatchController->ReplayQueue = Settings->ReplayQueue;
			ReplayBatchController->bAutoAdvance = Settings->bAutoAdvanceReplay;
			ReplayBatchController->bReplayEnabled = !bRecordingMode;
			ReplayBatchController->bRecordRawSequenceData = Settings->bRecordRawSequenceData;
			ReplayBatchController->MonitorMoveSpeed = Settings->MonitorMoveSpeed;
			ReplayBatchController->MonitorLookSpeed = Settings->MonitorLookSpeed;
			ReplayBatchController->bMonitorInvertPitch = Settings->bMonitorInvertPitch;
		}

		SyncViewportRecordingProgress(Settings);
		FFactoryViewportStatus::SetMode(bRecordingMode ? EFactoryViewportMode::Recording : EFactoryViewportMode::Replay);

		if (PhysicsSettingsController)
		{
			PhysicsSettingsController->Modify();
			if (UManagedPhysicsPresetAsset* InitialPreset = Settings->InitialPhysicsPreset.LoadSynchronous())
			{
				PhysicsSettingsController->ApplyPhysicsPreset(InitialPreset);
			}
			else
			{
				PhysicsSettingsController->ApplyPhysicsSettings(InitialPhysicsSettings);
			}
		}

		ApplyRenderOutputMode(Settings, PostProcessVolume);

		if (UMoviePipelinePrimaryConfig* MoviePipelineConfig = Settings->MoviePipelineConfig.LoadSynchronous())
		{
			MoviePipelineConfig->Modify();
		}
	}

	static bool ApplyInputRecordingContexts(UFactoryManagerSettings* Settings)
	{
		UWorld* World = GetEditorWorld();
		if (!IsUsableWorld(World) || !Settings)
		{
			return false;
		}

		ACharacter* Character = ResolveCharacter(World, Settings);
		if (!Character)
		{
			FMessageDialog::Open(EAppMsgType::Ok, NSLOCTEXT("FactoryManager", "NoCharacterForInputContexts", "FactoryManager could not find or spawn a character for input context registration."));
			return false;
		}

		const FScopedTransaction Transaction(NSLOCTEXT("FactoryManager", "ApplyInputContexts", "Factory Manager Apply Input Contexts"));
		UInputRecorderComponent* InputRecorderComponent = EnsureComponent<UInputRecorderComponent>(Character);
		if (!InputRecorderComponent)
		{
			return false;
		}

		Character->Modify();
		InputRecorderComponent->Modify();
		InputRecorderComponent->RegisteredMappingContexts = Settings->RecordedInputContexts;
		InputRecorderComponent->RebuildRegisteredInputActions();
		return true;
	}
}

void SFactoryManagerPanel::Construct(const FArguments& InArgs)
{
	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = true;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;

	Settings.Reset(NewObject<UFactoryManagerSettings>(GetTransientPackage(), TEXT("FactoryManagerSettings"), RF_Transactional));
	DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	DetailsView->SetObject(Settings.Get());

	RefreshFromWorld();
	RefreshRecordingProgressFromDisk();

	ChildSlot
	[
		SNew(SScrollBox)
		+ SScrollBox::Slot()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(8.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(NSLOCTEXT("FactoryManager", "Description", "FactoryManager organizes scene setup, replay control, camera configuration, and physics export in one place."))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(8.0f, 0.0f, 8.0f, 8.0f)
			[
				BuildActionPanel()
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(8.0f, 0.0f, 8.0f, 8.0f)
			[
				BuildGenerationBoundsPanel()
			]
			+ SVerticalBox::Slot()
			.FillHeight(1.0f)
			.Padding(8.0f)
			[
				DetailsView.ToSharedRef()
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(8.0f, 0.0f, 8.0f, 8.0f)
			[
				BuildCameraConfigPanel()
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(8.0f, 0.0f, 8.0f, 8.0f)
			[
				BuildPhysicalExportPanel()
			]
		]
	];
}

TSharedRef<SWidget> SFactoryManagerPanel::BuildGenerationBoundsPanel()
{
	return SNew(SExpandableArea)
		.AreaTitle(NSLOCTEXT("FactoryManager", "GenerationBoundsTitle", "Data Generation Bounds"))
		.InitiallyCollapsed(false)
		.Padding(FMargin(0.0f))
		.BodyContent()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(NSLOCTEXT(
					"FactoryManager",
					"GenerationBoundsDesc",
					"Add one or more bounds boxes, then move, rotate, and scale them around valid data-generation areas. Save writes the current level's regions to JSON for path planning."))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text_Lambda([]()
				{
					UWorld* World = FactoryManager::GetEditorWorld();
					if (!FactoryManager::IsUsableWorld(World))
					{
						return NSLOCTEXT("FactoryManager", "GenerationBoundsNoWorld", "No editor level is loaded.");
					}

					TArray<ATriggerBox*> BoundsActors;
					FFactoryGenerationBoundsJson::CollectBoundsActors(World, BoundsActors);
					const FString PackagePath = World->GetOutermost()->GetName();
					return FText::FromString(FString::Printf(
						TEXT("Regions: %d | JSON: Saved/%s"),
						BoundsActors.Num(),
						*FFactoryGenerationBoundsJson::BuildRelativePathForLevel(PackagePath)));
				})
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SWrapBox)
				.UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
				+ SWrapBox::Slot()
				[
					SNew(SButton)
					.Text(NSLOCTEXT("FactoryManager", "AddGenerationBounds", "Add Bounds Box"))
					.OnClicked(this, &SFactoryManagerPanel::OnAddGenerationBoundsClicked)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton)
					.Text(NSLOCTEXT("FactoryManager", "SelectGenerationBounds", "Select All Bounds"))
					.OnClicked(this, &SFactoryManagerPanel::OnSelectGenerationBoundsClicked)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton)
					.Text(NSLOCTEXT("FactoryManager", "SaveGenerationBounds", "Save Bounds JSON"))
					.OnClicked(this, &SFactoryManagerPanel::OnSaveGenerationBoundsClicked)
				]
			]
		];
}

TSharedRef<SWidget> SFactoryManagerPanel::BuildActionPanel()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(NSLOCTEXT("FactoryManager", "WorkflowHint", "Recommended details order: Character -> Input Recording -> Replay -> Render -> Physics -> Camera Config -> Physics Export -> Monitor Camera."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 8.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("EditorViewport.OverlayBrush"))
			.Padding(FMargin(8.0f, 6.0f))
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text_Lambda([]()
				{
					return FText::FromString(FFactoryViewportStatus::GetOverlayText());
				})
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			BuildSectionHeader(
				NSLOCTEXT("FactoryManager", "SetupTitle", "Scene Setup"),
				NSLOCTEXT("FactoryManager", "SetupDesc", "Refresh current bindings or initialize the level with the managed character and core actors."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SWrapBox)
			.UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "Refresh", "Refresh From Level"))
				.OnClicked(this, &SFactoryManagerPanel::OnRefreshClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "Initialize", "Initialize Level"))
				.OnClicked(this, &SFactoryManagerPanel::OnInitializeClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "Apply", "Apply Full Config"))
				.OnClicked(this, &SFactoryManagerPanel::OnApplyClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "RefreshRecordingProgress", "Refresh Work Progress"))
				.OnClicked(this, &SFactoryManagerPanel::OnRefreshRecordingProgressClicked)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 10.0f, 0.0f, 6.0f)
		[
			BuildSectionHeader(
				NSLOCTEXT("FactoryManager", "InputTitle", "Input Recording"),
				NSLOCTEXT("FactoryManager", "InputDesc", "Edit Recorded Input Contexts in the details panel, then apply only the recorder registration when needed."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SButton)
			.Text(NSLOCTEXT("FactoryManager", "ApplyInputContexts", "Apply Input Contexts"))
			.OnClicked(this, &SFactoryManagerPanel::OnApplyInputContextsClicked)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 10.0f, 0.0f, 6.0f)
		[
			BuildSectionHeader(
				NSLOCTEXT("FactoryManager", "ModeTitle", "Replay Control"),
				NSLOCTEXT("FactoryManager", "ModeDesc", "Switch the playable character between live recording mode and replay mode, then update the viewport preview as needed."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(STextBlock)
			.Text_Lambda([]()
			{
				return FText::FromString(FString::Printf(TEXT("Current Mode: %s"), *FFactoryViewportStatus::GetModeLabel()));
			})
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SWrapBox)
			.UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "RecordingMode", "Set Recording Mode"))
				.OnClicked(this, &SFactoryManagerPanel::OnRecordingModeClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "ReplayMode", "Set Replay Mode"))
				.OnClicked(this, &SFactoryManagerPanel::OnReplayModeClicked)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 10.0f, 0.0f, 6.0f)
		[
			BuildSectionHeader(
				NSLOCTEXT("FactoryManager", "ProgressTitle", "Task Progress"),
				NSLOCTEXT("FactoryManager", "ProgressDesc", "Aggregate recorded interaction duration from Saved/RecordedInputs and summarize it per level."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 4.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text_Lambda([this]()
			{
				if (!Settings.IsValid())
				{
					return NSLOCTEXT("FactoryManager", "ProgressUnavailable", "Recording progress unavailable.");
				}

				return FText::FromString(FString::Printf(
					TEXT("Current Level: %s | Recorded: %s"),
					*Settings->SceneID,
					*Settings->CurrentLevelRecordedDurationText));
			})
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("EditorViewport.OverlayBrush"))
			.Padding(FMargin(8.0f, 6.0f))
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text_Lambda([this]()
				{
					if (!Settings.IsValid())
					{
						return NSLOCTEXT("FactoryManager", "ProgressInvalidSettings", "Settings unavailable.");
					}

					if (Settings->RecordingProgressByLevel.IsEmpty())
					{
						return NSLOCTEXT("FactoryManager", "ProgressEmpty", "No recorded interaction sequences found yet.");
					}

					TArray<FString> Lines;
					for (const FFactoryLevelRecordingProgress& Entry : Settings->RecordingProgressByLevel)
					{
						Lines.Add(FString::Printf(TEXT("%s  %s"), *Entry.LevelName, *Entry.RecordedDurationText));
					}
					return FText::FromString(FString::Join(Lines, TEXT("\n")));
				})
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 10.0f, 0.0f, 6.0f)
		[
			BuildSectionHeader(
				NSLOCTEXT("FactoryManager", "RenderTitle", "Viewport Preview"),
				NSLOCTEXT("FactoryManager", "RenderDesc", "Switch viewport preview output between RGB and Depth."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SWrapBox)
			.UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "RgbRender", "Set RGB Render"))
				.OnClicked(this, &SFactoryManagerPanel::OnRgbRenderClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryManager", "DepthRender", "Set Depth Render"))
				.OnClicked(this, &SFactoryManagerPanel::OnDepthRenderClicked)
			]
		];
}

TSharedRef<SWidget> SFactoryManagerPanel::BuildPhysicalExportPanel()
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 10.0f, 0.0f, 6.0f)
		[
			BuildSectionHeader(
				NSLOCTEXT("FactoryManager", "PhysicsExportTitle", "Physics Export"),
				NSLOCTEXT("FactoryManager", "PhysicsExportDesc", "Fill the Physics Export fields above to export JSON, or scan Saved/PhysicalConfigs and turn every JSON into a Physics Preset DataAsset for in-editor preview. Imported preset assets use each JSON's initConfig."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text_Lambda([this]()
			{
				if (!Settings.IsValid())
				{
					return NSLOCTEXT("FactoryManager", "PhysicsExportStateInvalid", "Settings unavailable.");
				}

				return FText::FromString(FString::Printf(
					TEXT("Current export name: %s | Current JSON path: %s | Preset asset root: %s"),
					*Settings->PhysicalAsset.Names,
					*Settings->PhysicalConfigJsonPath,
					*FactoryManager::NormalizeImportRootPath(Settings->PhysicsPresetImportRootPath)));
			})
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 0.0f, 0.0f, 6.0f)
		[
			SNew(SButton)
			.Text(NSLOCTEXT("FactoryManager", "ExportPhysicalConfig", "Export Physical JSON"))
			.OnClicked(this, &SFactoryManagerPanel::OnExportPhysicalConfigClicked)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SButton)
			.Text(NSLOCTEXT("FactoryManager", "ImportPhysicalConfigs", "Import All Physical JSONs To Assets"))
			.OnClicked(this, &SFactoryManagerPanel::OnImportPhysicalConfigsClicked)
		];
}

TSharedRef<SWidget> SFactoryManagerPanel::BuildSectionHeader(const FText& Title, const FText& Description) const
{
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(STextBlock)
			.Font(FCoreStyle::GetDefaultFontStyle("Bold", 10))
			.Text(Title)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(0.0f, 2.0f, 0.0f, 4.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(Description)
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		[
			SNew(SSeparator)
		];
}

FReply SFactoryManagerPanel::OnRefreshClicked()
{
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnRefreshRecordingProgressClicked()
{
	RefreshRecordingProgressFromDisk();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnInitializeClicked()
{
	FactoryManager::ApplySceneSettings(Settings.Get(), true);
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnAddGenerationBoundsClicked()
{
	UWorld* World = FactoryManager::GetEditorWorld();
	if (!FactoryManager::IsUsableWorld(World) || !GEditor)
	{
		return FReply::Handled();
	}

	FVector SpawnLocation = FVector::ZeroVector;
	if (USelection* SelectedActors = GEditor->GetSelectedActors())
	{
		for (FSelectionIterator It(*SelectedActors); It; ++It)
		{
			if (const AActor* SelectedActor = Cast<AActor>(*It))
			{
				SpawnLocation = SelectedActor->GetActorLocation();
				break;
			}
		}
	}

	TArray<ATriggerBox*> ExistingBounds;
	FFactoryGenerationBoundsJson::CollectBoundsActors(World, ExistingBounds);
	int32 LabelIndex = ExistingBounds.Num() + 1;
	FString ActorLabel;
	do
	{
		ActorLabel = FString::Printf(TEXT("FactoryDataGenerationBounds_%02d"), LabelIndex++);
	}
	while (ExistingBounds.ContainsByPredicate([&ActorLabel](const ATriggerBox* Actor)
	{
		return IsValid(Actor) && Actor->GetActorLabel().Equals(ActorLabel, ESearchCase::IgnoreCase);
	}));

	const FScopedTransaction Transaction(NSLOCTEXT(
		"FactoryManager",
		"AddGenerationBoundsTransaction",
		"Factory Manager Add Data Generation Bounds"));

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.OverrideLevel = World->GetCurrentLevel();
	SpawnParameters.ObjectFlags |= RF_Transactional;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ATriggerBox* BoundsActor = World->SpawnActor<ATriggerBox>(
		ATriggerBox::StaticClass(),
		FTransform(SpawnLocation),
		SpawnParameters);
	if (!BoundsActor)
	{
		FNotificationInfo Info(NSLOCTEXT("FactoryManager", "AddGenerationBoundsFailed", "Failed to add a data-generation bounds box."));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	BoundsActor->Modify();
	BoundsActor->SetActorLabel(ActorLabel);
	BoundsActor->Tags.AddUnique(FFactoryGenerationBoundsJson::BoundsActorTag);
	BoundsActor->SetActorHiddenInGame(true);
	if (UBoxComponent* BoxComponent = BoundsActor->FindComponentByClass<UBoxComponent>())
	{
		BoxComponent->Modify();
		BoxComponent->SetBoxExtent(FVector(5000.0, 5000.0, 2000.0), true);
		BoxComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	BoundsActor->MarkPackageDirty();

	GEditor->SelectNone(false, true, false);
	GEditor->SelectActor(BoundsActor, true, true, true);
	GEditor->NoteSelectionChange();

	FNotificationInfo Info(FText::FromString(FString::Printf(
		TEXT("Added %s. Move and scale it, then save bounds JSON."),
		*ActorLabel)));
	Info.ExpireDuration = 4.0f;
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(TEXT("Icons.Success"));
	FSlateNotificationManager::Get().AddNotification(Info);
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnSelectGenerationBoundsClicked()
{
	UWorld* World = FactoryManager::GetEditorWorld();
	if (!FactoryManager::IsUsableWorld(World) || !GEditor)
	{
		return FReply::Handled();
	}

	TArray<ATriggerBox*> BoundsActors;
	FFactoryGenerationBoundsJson::CollectBoundsActors(World, BoundsActors);
	if (BoundsActors.IsEmpty())
	{
		FNotificationInfo Info(NSLOCTEXT("FactoryManager", "SelectGenerationBoundsEmpty", "No data-generation bounds exist in this level."));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	GEditor->SelectNone(false, true, false);
	for (ATriggerBox* BoundsActor : BoundsActors)
	{
		GEditor->SelectActor(BoundsActor, true, false, true);
	}
	GEditor->NoteSelectionChange();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnSaveGenerationBoundsClicked()
{
	FFactoryGenerationBoundsSaveResult Result;
	const bool bSaved = FFactoryGenerationBoundsJson::TrySaveWorldBounds(
		FactoryManager::GetEditorWorld(),
		Result);

	FNotificationInfo Info(FText::FromString(Result.Message));
	Info.ExpireDuration = bSaved ? 5.0f : 6.0f;
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(bSaved ? TEXT("Icons.Success") : TEXT("Icons.Error"));
	FSlateNotificationManager::Get().AddNotification(Info);
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnApplyClicked()
{
	ACharacter* Character = FactoryManager::GetUsableActor(Settings->TargetCharacter.Get());
	const bool bRecordingMode = Character
		&& Character->AutoPossessPlayer != EAutoReceiveInput::Disabled;
	FactoryManager::ApplySceneSettings(Settings.Get(), bRecordingMode);
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnApplyInputContextsClicked()
{
	FactoryManager::ApplyInputRecordingContexts(Settings.Get());
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnRecordingModeClicked()
{
	FactoryManager::ApplySceneSettings(Settings.Get(), true);
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnReplayModeClicked()
{
	FactoryManager::ApplySceneSettings(Settings.Get(), false);
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnRgbRenderClicked()
{
	Settings->RenderOutputMode = EFactoryRenderOutputMode::RGB;
	ACharacter* Character = FactoryManager::GetUsableActor(Settings->TargetCharacter.Get());
	const bool bRecordingMode = Character
		&& Character->AutoPossessPlayer != EAutoReceiveInput::Disabled;
	FactoryManager::ApplySceneSettings(Settings.Get(), bRecordingMode);
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnDepthRenderClicked()
{
	Settings->RenderOutputMode = EFactoryRenderOutputMode::Depth;
	ACharacter* Character = FactoryManager::GetUsableActor(Settings->TargetCharacter.Get());
	const bool bRecordingMode = Character
		&& Character->AutoPossessPlayer != EAutoReceiveInput::Disabled;
	FactoryManager::ApplySceneSettings(Settings.Get(), bRecordingMode);
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnExportPhysicalConfigClicked()
{
	if (!Settings.IsValid())
	{
		return FReply::Handled();
	}

	if (Settings->PhysicalAsset.Names.TrimStartAndEnd().IsEmpty())
	{
		Settings->PhysicalAsset.Names = Settings->SceneID.IsEmpty() ? TEXT("default_config") : Settings->SceneID;
	}

	FString DesiredPath = Settings->PhysicalAsset.Names;

	FString ResolvedPath;
	FString RelativePath;
	FString ErrorMessage;
	if (!FManagedPhysicsConfigJson::TrySaveToFile(Settings->PhysicalAsset, DesiredPath, ResolvedPath, RelativePath, ErrorMessage))
	{
		FNotificationInfo Info(FText::FromString(ErrorMessage));
		Info.ExpireDuration = 5.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	Settings->PhysicalConfigJsonPath = RelativePath;

	if (Settings->bAutoAssignPhysicalConfigToMoviePipeline)
	{
		if (UMoviePipelinePrimaryConfig* MoviePipelineConfig = Settings->MoviePipelineConfig.LoadSynchronous())
		{
			MoviePipelineConfig->Modify();
			if (UMoviePipelinePhysicsConfigSetting* PhysicsSetting = Cast<UMoviePipelinePhysicsConfigSetting>(
				MoviePipelineConfig->FindOrAddSettingByClass(UMoviePipelinePhysicsConfigSetting::StaticClass())))
			{
				PhysicsSetting->Modify();
				PhysicsSetting->bEnablePhysicsConfig = true;
				PhysicsSetting->PhysicsConfigJsonPath = RelativePath;
				PhysicsSetting->ValidateState();
			}
		}
	}

	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}

	FNotificationInfo Info(FText::FromString(FString::Printf(TEXT("Physics config exported: %s"), *ResolvedPath)));
	Info.ExpireDuration = 4.0f;
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(TEXT("Icons.Success"));
	FSlateNotificationManager::Get().AddNotification(Info);
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnImportPhysicalConfigsClicked()
{
	if (!Settings.IsValid())
	{
		return FReply::Handled();
	}

	const FString ConfigRootDirectory = FManagedPhysicsConfigJson::GetConfigRootDirectory();
	TArray<FString> JsonFiles;
	IFileManager::Get().FindFilesRecursive(JsonFiles, *ConfigRootDirectory, TEXT("*.json"), true, false);

	if (JsonFiles.IsEmpty())
	{
		FNotificationInfo Info(FText::FromString(FString::Printf(TEXT("No physics json files found under %s"), *ConfigRootDirectory)));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	const FString ImportRootPath = FactoryManager::NormalizeImportRootPath(Settings->PhysicsPresetImportRootPath);
	int32 ImportedCount = 0;
	int32 FailedCount = 0;
	TArray<FString> FailureMessages;

	for (const FString& JsonFile : JsonFiles)
	{
		FManagedPhysicsSequenceConfig LoadedConfig;
		FString ResolvedPath;
		FString LoadError;
		if (!FManagedPhysicsConfigJson::TryLoadFromFile(JsonFile, LoadedConfig, ResolvedPath, LoadError))
		{
			++FailedCount;
			FailureMessages.Add(LoadError);
			UE_LOG(LogTemp, Error, TEXT("FactoryManager PhysicsImport: %s"), *LoadError);
			continue;
		}

		const FString PackagePath = FactoryManager::BuildPhysicsPresetPackagePath(ImportRootPath, ResolvedPath, LoadedConfig.Names);
		if (PackagePath.IsEmpty())
		{
			++FailedCount;
			const FString ErrorMessage = FString::Printf(TEXT("Failed to build asset path for physics json: %s"), *ResolvedPath);
			FailureMessages.Add(ErrorMessage);
			UE_LOG(LogTemp, Error, TEXT("FactoryManager PhysicsImport: %s"), *ErrorMessage);
			continue;
		}

		FString SavedPackageFileName;
		FString SaveError;
		if (!FactoryManager::CreateOrUpdatePhysicsPresetAsset(PackagePath, LoadedConfig.InitConfig, SavedPackageFileName, SaveError))
		{
			++FailedCount;
			FailureMessages.Add(SaveError);
			UE_LOG(LogTemp, Error, TEXT("FactoryManager PhysicsImport: %s"), *SaveError);
			continue;
		}

		++ImportedCount;
		UE_LOG(LogTemp, Log, TEXT("FactoryManager PhysicsImport: imported %s -> %s (gravity %.3fG, frame overrides %d)"),
			*ResolvedPath,
			*PackagePath,
			LoadedConfig.InitConfig.GravityMultiplier,
			LoadedConfig.ConfigOnFrame.Num());
	}

	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}

	const bool bHasFailures = FailedCount > 0;
	FString FailureSuffix;
	if (bHasFailures)
	{
		FailureSuffix = FString::Printf(TEXT(" | Failed %d"), FailedCount);
	}

	const FString Summary = FString::Printf(
		TEXT("Physics preset import finished. Imported %d json file(s) to %s%s"),
		ImportedCount,
		*ImportRootPath,
		*FailureSuffix);

	FNotificationInfo Info(FText::FromString(Summary));
	Info.ExpireDuration = 6.0f;
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(bHasFailures ? TEXT("Icons.Error") : TEXT("Icons.Success"));
	FSlateNotificationManager::Get().AddNotification(Info);

	for (const FString& FailureMessage : FailureMessages)
	{
		UE_LOG(LogTemp, Warning, TEXT("FactoryManager PhysicsImport failure: %s"), *FailureMessage);
	}

	return FReply::Handled();
}

TSharedRef<SWidget> SFactoryManagerPanel::BuildCameraConfigPanel()
{
	return SNew(SExpandableArea)
		.AreaTitle(NSLOCTEXT("FactoryManager", "CameraConfigTitle", "Camera Config"))
		.InitiallyCollapsed(false)
		.Padding(FMargin(0.0f))
		.BodyContent()
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 8.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(NSLOCTEXT("FactoryManager", "CameraConfigDesc", "Export all UCameraComponent instances in the current level into one json under Saved/CameraConfig/<LevelName>/CameraConfig_<Time>.json. Attach paths are exported for reference only; applying json restores camera parameters on matched cameras."))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 6.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("FactoryManager", "CameraConfigJsonLabel", "Camera Config Json"))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 0.0f, 0.0f, 8.0f)
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SEditableTextBox)
					.Text_Lambda([this]()
					{
						return Settings.IsValid()
							? FText::FromString(Settings->CameraConfigJsonPath)
							: FText::GetEmpty();
					})
					.HintText(NSLOCTEXT("FactoryManager", "CameraConfigJsonHint", "None"))
					.OnTextCommitted_Lambda([this](const FText& NewText, ETextCommit::Type)
					{
						if (!Settings.IsValid())
						{
							return;
						}

						Settings->Modify();
						Settings->CameraConfigJsonPath = NewText.ToString();
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(NSLOCTEXT("FactoryManager", "BrowseCameraConfigJson", "Browse..."))
					.OnClicked(this, &SFactoryManagerPanel::OnBrowseCameraConfigJsonClicked)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SWrapBox)
				.UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
				+ SWrapBox::Slot()
				[
					SNew(SButton)
					.Text(NSLOCTEXT("FactoryManager", "ExportCameraConfig", "Export Camera Config"))
					.OnClicked(this, &SFactoryManagerPanel::OnExportCameraConfigClicked)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton)
					.Text(NSLOCTEXT("FactoryManager", "ApplyCameraConfigToAll", "Apply Json To All Cameras"))
					.OnClicked(this, &SFactoryManagerPanel::OnApplyCameraConfigClicked)
				]
			]
		];
}

FReply SFactoryManagerPanel::OnBrowseCameraConfigJsonClicked()
{
	if (!Settings.IsValid())
	{
		return FReply::Handled();
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		return FReply::Handled();
	}

	const FString RootDirectory = FManagedCameraConfigJson::GetConfigRootDirectory();
	const void* ParentWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);

	TArray<FString> SelectedFiles;
	const bool bSelected = DesktopPlatform->OpenFileDialog(
		ParentWindowHandle,
		NSLOCTEXT("FactoryManager", "ChooseCameraConfigJson", "Choose Camera Config JSON").ToString(),
		RootDirectory,
		TEXT(""),
		TEXT("JSON Files (*.json)|*.json"),
		EFileDialogFlags::None,
		SelectedFiles);

	if (bSelected && SelectedFiles.Num() > 0)
	{
		Settings->Modify();
		Settings->CameraConfigJsonPath = SelectedFiles[0];
		if (DetailsView.IsValid())
		{
			DetailsView->ForceRefresh();
		}
	}

	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnExportCameraConfigClicked()
{
	UWorld* World = FactoryManager::GetEditorWorld();
	if (!FactoryManager::IsUsableWorld(World) || !Settings.IsValid())
	{
		return FReply::Handled();
	}

	TArray<UCameraComponent*> CameraComponents;
	FactoryManager::CollectCameraComponents(World, CameraComponents);
	if (CameraComponents.Num() == 0)
	{
		FNotificationInfo Info(NSLOCTEXT("FactoryManager", "CameraConfigNoCamerasToExport", "No UCameraComponent instances were found in the current level."));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	const FString ConfigPathValue = Settings->CameraConfigJsonPath.TrimStartAndEnd().IsEmpty()
		|| Settings->CameraConfigJsonPath.Equals(TEXT("None"), ESearchCase::IgnoreCase)
		? FManagedCameraConfigJson::BuildDefaultConfigRelativePath(Settings->SceneID)
		: Settings->CameraConfigJsonPath;

	FManagedSceneCameraConfig SceneCameraConfig;
	FString ErrorMessage;
	if (!FManagedCameraConfigJson::TryBuildSceneConfig(CameraComponents, Settings->SceneID, SceneCameraConfig, ErrorMessage))
	{
		FNotificationInfo Info(FText::FromString(ErrorMessage));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	FString ResolvedPath;
	FString RelativePath;
	if (!FManagedCameraConfigJson::TrySaveToFile(SceneCameraConfig, ConfigPathValue, ResolvedPath, RelativePath, ErrorMessage))
	{
		FNotificationInfo Info(FText::FromString(ErrorMessage));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	Settings->Modify();
	Settings->CameraConfigJsonPath = RelativePath;
	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}

	FNotificationInfo Info(FText::FromString(FString::Printf(TEXT("Camera config exported: %s"), *ResolvedPath)));
	Info.ExpireDuration = 4.0f;
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(TEXT("Icons.Success"));
	FSlateNotificationManager::Get().AddNotification(Info);
	return FReply::Handled();
}

FReply SFactoryManagerPanel::OnApplyCameraConfigClicked()
{
	UWorld* World = FactoryManager::GetEditorWorld();
	if (!FactoryManager::IsUsableWorld(World) || !Settings.IsValid())
	{
		return FReply::Handled();
	}

	const FString ConfigPathValue = Settings->CameraConfigJsonPath.TrimStartAndEnd();
	if (ConfigPathValue.IsEmpty() || ConfigPathValue.Equals(TEXT("None"), ESearchCase::IgnoreCase))
	{
		FNotificationInfo Info(NSLOCTEXT("FactoryManager", "CameraConfigPathMissing", "Camera Config Json path is required before applying."));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	FManagedSceneCameraConfig SceneCameraConfig;
	FString ResolvedPath;
	FString ErrorMessage;
	if (!FManagedCameraConfigJson::TryLoadFromFile(ConfigPathValue, SceneCameraConfig, ResolvedPath, ErrorMessage))
	{
		FNotificationInfo Info(FText::FromString(ErrorMessage));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	TArray<UCameraComponent*> CameraComponents;
	FactoryManager::CollectCameraComponents(World, CameraComponents);
	if (CameraComponents.Num() == 0)
	{
		FNotificationInfo Info(NSLOCTEXT("FactoryManager", "CameraConfigNoCameras", "No cameras were found in the current level."));
		Info.ExpireDuration = 4.0f;
		Info.bUseSuccessFailIcons = true;
		Info.Image = FAppStyle::GetBrush(TEXT("Icons.Error"));
		FSlateNotificationManager::Get().AddNotification(Info);
		return FReply::Handled();
	}

	const FScopedTransaction Transaction(NSLOCTEXT("FactoryManager", "ApplyCameraConfig", "Factory Manager Apply Camera Config"));
	TMap<FString, UCameraComponent*> CameraByPath;
	TMap<FString, UCameraComponent*> CameraByOwnerAndName;
	for (UCameraComponent* CameraComponent : CameraComponents)
	{
		if (!IsValid(CameraComponent))
		{
			continue;
		}

		CameraByPath.Add(CameraComponent->GetPathName(), CameraComponent);
		const FString OwnerAndNameKey = FString::Printf(
			TEXT("%s|%s"),
			CameraComponent->GetOwner() ? *CameraComponent->GetOwner()->GetActorNameOrLabel() : TEXT(""),
			*CameraComponent->GetName());
		CameraByOwnerAndName.Add(OwnerAndNameKey, CameraComponent);
	}

	int32 AppliedCount = 0;
	TArray<FString> MissingCameraWarnings;
	for (const FManagedSceneCameraRecord& CameraRecord : SceneCameraConfig.Cameras)
	{
		UCameraComponent* CameraComponent = nullptr;
		if (!CameraRecord.ComponentPath.IsEmpty())
		{
			CameraComponent = CameraByPath.FindRef(CameraRecord.ComponentPath);
		}

		if (!CameraComponent)
		{
			const FString OwnerAndNameKey = FString::Printf(TEXT("%s|%s"), *CameraRecord.OwnerName, *CameraRecord.CameraName);
			CameraComponent = CameraByOwnerAndName.FindRef(OwnerAndNameKey);
		}

		if (!CameraComponent)
		{
			MissingCameraWarnings.Add(FString::Printf(
				TEXT("%s.%s (%s)"),
				*CameraRecord.OwnerName,
				*CameraRecord.CameraName,
				*CameraRecord.ComponentPath));
			continue;
		}

		if (FManagedCameraConfigJson::TryApplyToCamera(CameraComponent, CameraRecord.Config, ErrorMessage))
		{
			++AppliedCount;
		}
	}

	const FString Summary = MissingCameraWarnings.Num() > 0
		? FString::Printf(TEXT("Camera config applied to %d cameras from %s. Missing %d camera(s); see Output Log warning."), AppliedCount, *ResolvedPath, MissingCameraWarnings.Num())
		: FString::Printf(TEXT("Camera config applied to %d cameras from %s"), AppliedCount, *ResolvedPath);

	for (const FString& MissingCameraWarning : MissingCameraWarnings)
	{
		UE_LOG(LogTemp, Warning, TEXT("FactoryManager CameraConfig: skipped missing camera %s"), *MissingCameraWarning);
	}

	FNotificationInfo Info(FText::FromString(Summary));
	Info.ExpireDuration = 4.0f;
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(MissingCameraWarnings.Num() > 0 ? TEXT("Icons.Error") : TEXT("Icons.Success"));
	FSlateNotificationManager::Get().AddNotification(Info);
	return FReply::Handled();
}

void SFactoryManagerPanel::RefreshFromWorld()
{
	UWorld* World = FactoryManager::GetEditorWorld();
	if (!FactoryManager::IsUsableWorld(World) || !Settings.IsValid())
	{
		return;
	}

	Settings->TargetCharacter = FactoryManager::FindFirstActor<ACharacter>(World);
	Settings->SceneID = FactoryManager::GetLevelSceneID(World);
	Settings->ActionSequenceCaptureControllerActor = FactoryManager::FindFirstActor<AActionSequenceCaptureController>(World);
	Settings->PhysicsSettingsControllerActor = FactoryManager::FindFirstActor<APhysicsSettingsController>(World);
	Settings->ReplayBatchControllerActor = FactoryManager::FindFirstActor<AReplayBatchController>(World);
	Settings->CineCameraActor = FactoryManager::FindFirstActor<ACineCameraActor>(World);
	Settings->PostProcessVolume = FactoryManager::FindFirstActor<APostProcessVolume>(World);

	if (AActionSequenceCaptureController* ActionSequenceCaptureController = FactoryManager::GetUsableActor(Settings->ActionSequenceCaptureControllerActor.Get(), World))
	{
		ActionSequenceCaptureController->SceneID = Settings->SceneID;
		if (Settings->PhysicalConfigJsonPath.TrimStartAndEnd().IsEmpty()
			&& !ActionSequenceCaptureController->CurrentPhysicalConfigJsonPath.TrimStartAndEnd().IsEmpty())
		{
			Settings->PhysicalConfigJsonPath = ActionSequenceCaptureController->CurrentPhysicalConfigJsonPath;
		}
	}

	if (ACharacter* Character = FactoryManager::GetUsableActor(Settings->TargetCharacter.Get(), World))
	{
		if (UInputRecorderComponent* InputRecorderComponent = Character->FindComponentByClass<UInputRecorderComponent>())
		{
			Settings->RecordedInputContexts = InputRecorderComponent->RegisteredMappingContexts;
		}
	}

	if (AReplayBatchController* ReplayBatchController = FactoryManager::GetUsableActor(Settings->ReplayBatchControllerActor.Get(), World))
	{
		Settings->ReplayQueue = ReplayBatchController->ReplayQueue;
		Settings->bAutoAdvanceReplay = ReplayBatchController->bAutoAdvance;
		Settings->bRecordRawSequenceData = ReplayBatchController->bRecordRawSequenceData;
		Settings->MonitorMoveSpeed = ReplayBatchController->MonitorMoveSpeed;
		Settings->MonitorLookSpeed = ReplayBatchController->MonitorLookSpeed;
		Settings->bMonitorInvertPitch = ReplayBatchController->bMonitorInvertPitch;
		FFactoryViewportStatus::SetMode(ReplayBatchController->bReplayEnabled ? EFactoryViewportMode::Replay : EFactoryViewportMode::Recording);
	}
	else if (ACharacter* Character = FactoryManager::GetUsableActor(Settings->TargetCharacter.Get(), World))
	{
		const bool bRecordingMode = Character->AutoPossessPlayer != EAutoReceiveInput::Disabled;
		FFactoryViewportStatus::SetMode(bRecordingMode ? EFactoryViewportMode::Recording : EFactoryViewportMode::Replay);
	}

	if (APostProcessVolume* PostProcessVolume = FactoryManager::GetUsableActor(Settings->PostProcessVolume.Get(), World))
	{
		Settings->RenderOutputMode = PostProcessVolume->bEnabled
			? EFactoryRenderOutputMode::Depth
			: EFactoryRenderOutputMode::RGB;
	}

	if (Settings->PhysicalAsset.Names.TrimStartAndEnd().IsEmpty())
	{
		Settings->PhysicalAsset.Names = Settings->SceneID.IsEmpty() ? TEXT("default_config") : Settings->SceneID;
	}

	if (Settings->PhysicalConfigJsonPath.TrimStartAndEnd().IsEmpty())
	{
		Settings->PhysicalConfigJsonPath = Settings->PhysicalAsset.Names + TEXT(".json");
	}

	if (Settings->CurrentLevelRecordedDurationText.IsEmpty())
	{
		Settings->CurrentLevelRecordedDurationText = FactoryManager::FormatRecordedDuration(Settings->CurrentLevelRecordedSeconds);
	}

	FactoryManager::SyncViewportRecordingProgress(Settings.Get());

	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}
}

void SFactoryManagerPanel::RefreshRecordingProgressFromDisk()
{
	if (!Settings.IsValid())
	{
		return;
	}

	if (bRecordingProgressRefreshInFlight)
	{
		if (RecordingProgressNotification.IsValid())
		{
			RecordingProgressNotification->Pulse(FLinearColor(0.20f, 0.55f, 1.00f));
		}
		return;
	}

	bRecordingProgressRefreshInFlight = true;

	const TSharedRef<FactoryManager::FRecordingProgressScanState, ESPMode::ThreadSafe> ScanState =
		MakeShared<FactoryManager::FRecordingProgressScanState, ESPMode::ThreadSafe>();
	const TSharedPtr<INotificationWidget> NotificationWidget =
		MakeShared<FactoryManager::FRecordingProgressNotificationWidget>(ScanState);

	FNotificationInfo NotificationInfo(NotificationWidget);
	NotificationInfo.WidthOverride = 420.0f;
	NotificationInfo.FadeOutDuration = 0.25f;
	NotificationInfo.ExpireDuration = 0.0f;
	NotificationInfo.bFireAndForget = false;
	NotificationInfo.bUseSuccessFailIcons = true;
	NotificationInfo.bUseThrobber = false;
	RecordingProgressNotification = FSlateNotificationManager::Get().AddNotification(NotificationInfo);
	if (RecordingProgressNotification.IsValid())
	{
		RecordingProgressNotification->SetCompletionState(SNotificationItem::CS_Pending);
	}

	const TWeakPtr<SFactoryManagerPanel> WeakPanel = SharedThis(this);
	const TWeakPtr<SNotificationItem> WeakNotification = RecordingProgressNotification;
	Async(EAsyncExecution::ThreadPool, [WeakPanel, WeakNotification, ScanState]()
	{
		ScanState->ErrorMessage.Reset();
		ScanState->bSucceeded.Store(true);

		const FString RecordedInputsRoot = FFactoryPathUtils::GetRecordedInputsRootDirectory();
		if (!IFileManager::Get().DirectoryExists(*RecordedInputsRoot))
		{
			ScanState->ErrorMessage = FString::Printf(TEXT("Recorded input directory not found: %s"), *RecordedInputsRoot);
			ScanState->bSucceeded.Store(false);
		}
		else
		{
			ScanState->ProgressByLevel = FactoryManager::BuildRecordingProgressMapFromDisk(ScanState);
		}

		ScanState->bFinished.Store(true);

		AsyncTask(ENamedThreads::GameThread, [WeakPanel, WeakNotification, ScanState]()
		{
			if (const TSharedPtr<SNotificationItem> Notification = WeakNotification.Pin())
			{
				Notification->SetCompletionState(
					ScanState->bSucceeded.Load() ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
				Notification->SetExpireDuration(4.0f);
				Notification->SetFadeOutDuration(0.35f);
				Notification->ExpireAndFadeout();
			}

			if (const TSharedPtr<SFactoryManagerPanel> Panel = WeakPanel.Pin())
			{
				if (ScanState->bSucceeded.Load())
				{
					FactoryManager::ApplyRecordingProgressToSettings(Panel->Settings.Get(), ScanState->ProgressByLevel);
					FactoryManager::SyncViewportRecordingProgress(Panel->Settings.Get());

					if (Panel->DetailsView.IsValid())
					{
						Panel->DetailsView->ForceRefresh();
					}
				}

				Panel->bRecordingProgressRefreshInFlight = false;
				Panel->RecordingProgressNotification.Reset();
			}
		});
	});
}
