#include "FreeFall/SFactoryFreeFallGeneratorPanel.h"

#include "Components/LineBatchComponent.h"
#include "Components/ArrowComponent.h"
#include "Editor.h"
#include "FactoryFreeFallGeneratorSettings.h"
#include "Input/InputReplaySerialization.h"
#include "Paths/FactoryPathUtils.h"
#include "Viewport/FactoryViewportStatus.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "HAL/FileManager.h"
#include "IDetailsView.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"
#include "PropertyEditorModule.h"
#include "Styling/AppStyle.h"
#include "UObject/UObjectGlobals.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "GameFramework/PlayerStart.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/Text/STextBlock.h"

namespace FactoryFreeFall
{
	constexpr uint32 PreviewBatchId = 0xF4EEFA11u;

	struct FBuildStats
	{
		int32 TotalCandidates = 0;
		int32 EdgeRejected = 0;
		int32 CollisionRejected = 0;
	};

	static bool IsUsableWorld(UWorld* World)
	{
		return IsValid(World) && !World->bIsTearingDown;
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

			if (UWorld* World = WorldContext.World())
			{
				if (IsUsableWorld(World))
				{
					return World;
				}
			}
		}

		return IsUsableWorld(GEditor->GetEditorWorldContext().World())
			? GEditor->GetEditorWorldContext().World()
			: nullptr;
	}

	static FString ResolveSceneID(UWorld* World)
	{
		return World
			? FFactoryViewportStatus::NormalizeSceneID(FPackageName::GetShortName(World->GetOutermost()->GetName()))
			: TEXT("UnknownLevel");
	}

	static ACharacter* ResolveTargetCharacter(UWorld* World, UFactoryFreeFallGeneratorSettings* Settings)
	{
		if (!IsUsableWorld(World) || !Settings)
		{
			return nullptr;
		}

		if (ACharacter* ConfiguredCharacter = Settings->TargetCharacter.Get())
		{
			if (IsValid(ConfiguredCharacter) && ConfiguredCharacter->GetWorld() == World && !ConfiguredCharacter->IsActorBeingDestroyed())
			{
				return ConfiguredCharacter;
			}
		}

		for (TActorIterator<ACharacter> It(World); It; ++It)
		{
			ACharacter* Character = *It;
			if (IsValid(Character) && !Character->IsActorBeingDestroyed())
			{
				Settings->TargetCharacter = Character;
				return Character;
			}
		}

		Settings->TargetCharacter.Reset();
		return nullptr;
	}

	static float ResolveProbeHalfExtentXY(const UFactoryFreeFallGeneratorSettings* Settings, const ACharacter* Character)
	{
		if (!Settings)
		{
			return 45.0f;
		}

		if (Settings->CollisionHalfExtentXY > KINDA_SMALL_NUMBER)
		{
			return Settings->CollisionHalfExtentXY;
		}

		const UCapsuleComponent* CapsuleComponent = Character ? Character->GetCapsuleComponent() : nullptr;
		return CapsuleComponent ? CapsuleComponent->GetScaledCapsuleRadius() : 45.0f;
	}

	static bool IsCandidateBlocked(
		UWorld* World,
		const UFactoryFreeFallGeneratorSettings* Settings,
		const ACharacter* TargetCharacter,
		const FVector& Location)
	{
		if (!World || !Settings)
		{
			return true;
		}

		const float HalfExtentXY = FMath::Max(1.0f, ResolveProbeHalfExtentXY(Settings, TargetCharacter));
		const float HalfHeight = FMath::Max(1.0f, Settings->CollisionHalfHeight);
		const FCollisionShape ProbeShape = FCollisionShape::MakeBox(FVector(HalfExtentXY, HalfExtentXY, HalfHeight));
		FCollisionQueryParams QueryParams(SCENE_QUERY_STAT(FactoryFreeFallGenerator), false);
		if (TargetCharacter)
		{
			QueryParams.AddIgnoredActor(TargetCharacter);
		}

		return World->OverlapBlockingTestByChannel(
			Location,
			FQuat::Identity,
			Settings->CollisionChannel.GetValue(),
			ProbeShape,
			QueryParams);
	}

	static FString SanitizeFileNamePart(const FString& InValue)
	{
		FString Sanitized = InValue.TrimStartAndEnd();
		if (Sanitized.IsEmpty())
		{
			Sanitized = TEXT("FreeFall");
		}
		FPaths::MakeValidFileName(Sanitized, TEXT('_'));
		return Sanitized;
	}

	static FString BuildReplayCsv(const FTransform& InitialTransform, const float DurationSeconds)
	{
		const FVector InitialLocation = InitialTransform.GetLocation();
		const FRotator InitialRotation = InitialTransform.Rotator();
		const FVector InitialScale = InitialTransform.GetScale3D();
		const FRotator InitialControlRotation = InitialRotation;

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

		const FInputFrame TerminalFrame = InputReplaySerialization::BuildReplayEndMarkerFrame(0, FMath::Max(0.001f, DurationSeconds));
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
			TEXT(""),
			TEXT(""),
			TEXT(""),
			TerminalFrame.bApplyContextsOnReplay ? 1 : 0);

		return Out;
	}
}

SFactoryFreeFallGeneratorPanel::~SFactoryFreeFallGeneratorPanel()
{
	if (SettingsPropertyChangedHandle.IsValid())
	{
		FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(SettingsPropertyChangedHandle);
	}

	ClearPreview();
}

void SFactoryFreeFallGeneratorPanel::Construct(const FArguments& InArgs)
{
	Settings = TStrongObjectPtr<UFactoryFreeFallGeneratorSettings>(NewObject<UFactoryFreeFallGeneratorSettings>());
	SettingsPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(this, &SFactoryFreeFallGeneratorPanel::OnSettingsPropertyChanged);

	FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	FDetailsViewArgs DetailsViewArgs;
	DetailsViewArgs.bAllowSearch = true;
	DetailsViewArgs.bHideSelectionTip = true;
	DetailsViewArgs.bShowOptions = true;
	DetailsView = PropertyEditorModule.CreateDetailView(DetailsViewArgs);
	DetailsView->SetObject(Settings.Get());

	RefreshFromWorld();

	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 8.0f, 8.0f, 4.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(NSLOCTEXT("FactoryFreeFall", "Intro", "Preview the grid before generating CSVs in Saved/RecordedInputs/<level>/. The grid uses the target character or a Player Start when no character is placed."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 0.0f, 8.0f, 8.0f)
		[
			SNew(SWrapBox)
			.UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryFreeFall", "Refresh", "Refresh From Level"))
				.OnClicked(this, &SFactoryFreeFallGeneratorPanel::OnRefreshClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryFreeFall", "Preview", "Refresh Preview"))
				.OnClicked(this, &SFactoryFreeFallGeneratorPanel::OnPreviewClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryFreeFall", "ClearPreview", "Clear Preview"))
				.OnClicked(this, &SFactoryFreeFallGeneratorPanel::OnClearPreviewClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryFreeFall", "Generate", "Generate CSVs"))
				.OnClicked(this, &SFactoryFreeFallGeneratorPanel::OnGenerateClicked)
			]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(10, 0, 10, 8)
		[
			SNew(STextBlock).AutoWrapText(true).Text_Lambda([this](){
				return FText::FromString(Settings->LastStatusMessage);
			})
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(8.0f, 0.0f, 8.0f, 8.0f)
		[
			SNew(SScrollBox)
			+ SScrollBox::Slot()
			[
				DetailsView.ToSharedRef()
			]
		]
	];

	UpdatePreviewFromSettings(false);
}

FReply SFactoryFreeFallGeneratorPanel::OnRefreshClicked()
{
	RefreshFromWorld();
	return FReply::Handled();
}

FReply SFactoryFreeFallGeneratorPanel::OnPreviewClicked()
{
	TArray<FTransform> Transforms;
	if (!BuildSamples(Transforms))
	{
		Notify(Settings.IsValid() ? Settings->LastStatusMessage : TEXT("FreeFall settings unavailable."), false);
		return FReply::Handled();
	}

	LastPreviewTransforms = Transforms;
	DrawPreview(LastPreviewTransforms);
	Notify(FString::Printf(TEXT("Preview refreshed with %d free-fall sample(s)."), LastPreviewTransforms.Num()), true);
	return FReply::Handled();
}

FReply SFactoryFreeFallGeneratorPanel::OnClearPreviewClicked()
{
	ClearPreview();
	if (Settings.IsValid())
	{
		Settings->Modify();
		Settings->bShowPreview = false;
		if (DetailsView.IsValid())
		{
			DetailsView->ForceRefresh();
		}
	}

	Notify(TEXT("Free-fall preview cleared."), true);
	return FReply::Handled();
}

FReply SFactoryFreeFallGeneratorPanel::OnGenerateClicked()
{
	TArray<FTransform> Transforms;
	if (!BuildSamples(Transforms))
	{
		Notify(Settings.IsValid() ? Settings->LastStatusMessage : TEXT("FreeFall settings unavailable."), false);
		return FReply::Handled();
	}

	UWorld* World = FactoryFreeFall::GetEditorWorld();
	if (!FactoryFreeFall::IsUsableWorld(World) || !Settings.IsValid())
	{
		Notify(TEXT("No usable editor world for free-fall CSV generation."), false);
		return FReply::Handled();
	}

	const FString SceneID = FactoryFreeFall::ResolveSceneID(World);
	const FString Directory = FFactoryPathUtils::GetRecordedInputsRootDirectory() / SceneID;
	IFileManager::Get().MakeDirectory(*Directory, true);

	const FString Prefix = FactoryFreeFall::SanitizeFileNamePart(Settings->OutputNamePrefix);
	const FString Timestamp = FDateTime::Now().ToString(TEXT("%Y%m%d_%H%M%S"));
	int32 SavedCount = 0;

	for (int32 Index = 0; Index < Transforms.Num(); ++Index)
	{
		const FString FileName = FString::Printf(
			TEXT("%s_%s_%s_%04d.csv"),
			*SceneID,
			*Prefix,
			*Timestamp,
			Index + 1);
		FString SavePath = Directory / FileName;
		for (int32 Take = 2; FPaths::FileExists(SavePath); ++Take)
		{
			SavePath = Directory / (FPaths::GetBaseFilename(FileName) + FString::Printf(TEXT("_take%d.csv"), Take));
		}
		const FString Csv = FactoryFreeFall::BuildReplayCsv(Transforms[Index], Settings->DurationSeconds);
		if (FFileHelper::SaveStringToFile(Csv, *SavePath, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_NoReplaceExisting))
		{
			++SavedCount;
		}
		else
		{
			UE_LOG(LogTemp, Warning, TEXT("FreeFallGenerator: failed to write csv %s"), *SavePath);
		}
	}

	Settings->Modify();
	Settings->LastGeneratedCsvCount = SavedCount;
	Settings->LastOutputDirectory = Directory;
	Settings->LastStatusMessage = FString::Printf(TEXT("Generated %d / %d free-fall CSV file(s)."), SavedCount, Transforms.Num());
	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}

	LastPreviewTransforms = Transforms;
	if (Settings->bShowPreview)
	{
		DrawPreview(LastPreviewTransforms);
	}

	Notify(Settings->LastStatusMessage, SavedCount == Transforms.Num() && SavedCount > 0);
	return FReply::Handled();
}

void SFactoryFreeFallGeneratorPanel::RefreshFromWorld()
{
	if (!Settings.IsValid())
	{
		return;
	}

	UWorld* World = FactoryFreeFall::GetEditorWorld();
	Settings->Modify();
	Settings->SceneID = FactoryFreeFall::ResolveSceneID(World);

	if (ACharacter* Character = FactoryFreeFall::ResolveTargetCharacter(World, Settings.Get()))
	{
		if (Settings->bUseTargetAsGridCenter)
		{
			const FVector Location = Character->GetActorLocation();
			Settings->GridCenterXY = FVector2D(Location.X, Location.Y);
		}
	}

	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}

	UpdatePreviewFromSettings(false);
}

bool SFactoryFreeFallGeneratorPanel::BuildSamples(TArray<FTransform>& OutTransforms, const bool bUpdateDetails)
{
	OutTransforms.Reset();
	if (!Settings.IsValid())
	{
		return false;
	}

	UWorld* World = FactoryFreeFall::GetEditorWorld();
	if (!FactoryFreeFall::IsUsableWorld(World))
	{
		Settings->LastStatusMessage = TEXT("No usable editor world for free-fall sampling.");
		return false;
	}

	ACharacter* TargetCharacter = FactoryFreeFall::ResolveTargetCharacter(World, Settings.Get());
	// Template maps spawn the player at BeginPlay. Use the spawn point without modifying the map.
	const AActor* Center = TargetCharacter;
	if (!Center && Settings->bUseTargetAsGridCenter)
	{
		TActorIterator<APlayerStart> Spawn(World);
		if (Spawn) Center = *Spawn;
		if (!Center)
		{
			Settings->LastStatusMessage = TEXT("Add a Player Start or turn off Use Target as Grid Center to set Grid Center XY.");
			if (bUpdateDetails && DetailsView.IsValid()) DetailsView->ForceRefresh();
			return false;
		}
	}
	const FVector TargetScale = TargetCharacter ? TargetCharacter->GetActorScale3D() : FVector::OneVector;
	const FVector2D GridCenter = Settings->bUseTargetAsGridCenter
		? FVector2D(Center->GetActorLocation().X, Center->GetActorLocation().Y)
		: Settings->GridCenterXY;
	if (Settings->bUseTargetAsGridCenter) Settings->GridCenterXY = GridCenter;
	const float GridSpacing = FMath::Max(1.0f, Settings->GridSpacing);
	const int32 CountX = FMath::Max(1, FMath::FloorToInt(FMath::Max(1.0f, Settings->GridSizeX) / GridSpacing) + 1);
	const int32 CountY = FMath::Max(1, FMath::FloorToInt(FMath::Max(1.0f, Settings->GridSizeY) / GridSpacing) + 1);
	const float ActualSizeX = static_cast<float>(CountX - 1) * GridSpacing;
	const float ActualSizeY = static_cast<float>(CountY - 1) * GridSpacing;
	const FVector2D StartXY = GridCenter - FVector2D(ActualSizeX * 0.5f, ActualSizeY * 0.5f);
	const int32 EdgeCullCells = FMath::Max(0, Settings->EdgeCullCells);
	const float RandomZOffsetMin = FMath::Min(Settings->RandomZOffsetRange.X, Settings->RandomZOffsetRange.Y);
	const float RandomZOffsetMax = FMath::Max(Settings->RandomZOffsetRange.X, Settings->RandomZOffsetRange.Y);

	FactoryFreeFall::FBuildStats Stats;
	FRandomStream RandomStream(Settings->RandomSeed);

	for (int32 YIndex = 0; YIndex < CountY; ++YIndex)
	{
		for (int32 XIndex = 0; XIndex < CountX; ++XIndex)
		{
			++Stats.TotalCandidates;
			if (XIndex < EdgeCullCells || YIndex < EdgeCullCells || XIndex >= CountX - EdgeCullCells || YIndex >= CountY - EdgeCullCells)
			{
				++Stats.EdgeRejected;
				continue;
			}

			const float ZOffset = Settings->bRandomizeZOffset
				? RandomStream.FRandRange(RandomZOffsetMin, RandomZOffsetMax)
				: 0.0f;
			const FVector Location(
				StartXY.X + static_cast<float>(XIndex) * GridSpacing,
				StartXY.Y + static_cast<float>(YIndex) * GridSpacing,
				Settings->SpawnHeightZ + ZOffset);

			if (FactoryFreeFall::IsCandidateBlocked(World, Settings.Get(), TargetCharacter, Location))
			{
				++Stats.CollisionRejected;
				continue;
			}

			const float YawDegrees = RandomStream.FRandRange(-180.0f, 180.0f);
			const FRotator Rotation(Settings->InitialPitchDegrees, YawDegrees, 0.0f);
			OutTransforms.Add(FTransform(Rotation, Location, TargetScale));
		}
	}

	if (Settings->bShuffleSamples)
	{
		for (int32 Index = OutTransforms.Num() - 1; Index > 0; --Index)
		{
			const int32 SwapIndex = RandomStream.RandRange(0, Index);
			OutTransforms.Swap(Index, SwapIndex);
		}
	}

	if (Settings->MaxSamples > 0 && OutTransforms.Num() > Settings->MaxSamples)
	{
		OutTransforms.SetNum(Settings->MaxSamples, EAllowShrinking::No);
	}

	if (bUpdateDetails)
	{
		Settings->Modify();
		Settings->SceneID = FactoryFreeFall::ResolveSceneID(World);
		Settings->GridCenterXY = GridCenter;
		Settings->LastTotalCandidateCount = Stats.TotalCandidates;
		Settings->LastEdgeRejectedCount = Stats.EdgeRejected;
		Settings->LastCollisionRejectedCount = Stats.CollisionRejected;
		Settings->LastGeneratedCsvCount = 0;
		Settings->LastStatusMessage = FString::Printf(
			TEXT("Built %d accepted sample(s). Total=%d EdgeRejected=%d CollisionRejected=%d"),
			OutTransforms.Num(),
			Stats.TotalCandidates,
			Stats.EdgeRejected,
			Stats.CollisionRejected);

		if (DetailsView.IsValid())
		{
			DetailsView->ForceRefresh();
		}
	}

	return OutTransforms.Num() > 0;
}

void SFactoryFreeFallGeneratorPanel::UpdatePreviewFromSettings(const bool bUpdateDetails)
{
	if (!Settings.IsValid() || !Settings->bShowPreview)
	{
		ClearPreview();
		return;
	}

	TArray<FTransform> Transforms;
	if (!BuildSamples(Transforms, bUpdateDetails))
	{
		ClearPreview();
		return;
	}

	LastPreviewTransforms = Transforms;
	DrawPreview(LastPreviewTransforms);
}

void SFactoryFreeFallGeneratorPanel::DrawPreview(const TArray<FTransform>& InTransforms)
{
	UWorld* World = FactoryFreeFall::GetEditorWorld();
	if (!FactoryFreeFall::IsUsableWorld(World) || !Settings.IsValid() || !Settings->bShowPreview)
	{
		return;
	}

	ULineBatchComponent* LineBatch = EnsurePreviewLineBatch(World);
	if (!LineBatch)
	{
		return;
	}

	if (PreviewActor.IsValid())
	{
		bSyncingPreviewActorTransform = true;
		PreviewActor->SetActorLocation(ResolvePreviewCenterLocation());
		bSyncingPreviewActorTransform = false;
	}

	LineBatch->Flush();

	const float HalfExtentXY = FMath::Max(1.0f, Settings->CollisionHalfExtentXY);
	const float HalfHeight = FMath::Max(1.0f, Settings->CollisionHalfHeight);
	const FVector BoxExtent(HalfExtentXY, HalfExtentXY, HalfHeight);
	for (const FTransform& Transform : InTransforms)
	{
		LineBatch->DrawBox(
			Transform.GetLocation(),
			BoxExtent,
			Transform.GetRotation(),
			FLinearColor::Green,
			-1.0f,
			0,
			2.0f,
			FactoryFreeFall::PreviewBatchId);
		LineBatch->DrawDirectionalArrow(
			Transform.GetLocation(),
			Transform.GetLocation() + Transform.GetRotation().GetForwardVector() * FMath::Max(60.0f, HalfExtentXY * 2.0f),
			20.0f,
			FLinearColor(0.0f, 1.0f, 1.0f),
			-1.0f,
			0,
			2.0f,
			FactoryFreeFall::PreviewBatchId);
	}
}

void SFactoryFreeFallGeneratorPanel::ClearPreview()
{
	if (PreviewLineBatch.IsValid())
	{
		PreviewLineBatch->Flush();
	}

	if (PreviewActor.IsValid())
	{
		UWorld* World = PreviewActor->GetWorld();
		if (FactoryFreeFall::IsUsableWorld(World))
		{
			World->DestroyActor(PreviewActor.Get());
		}
	}

	PreviewLineBatch.Reset();
	PreviewHandleComponent.Reset();
	PreviewActor.Reset();
	LastPreviewTransforms.Reset();
}

ULineBatchComponent* SFactoryFreeFallGeneratorPanel::EnsurePreviewLineBatch(UWorld* World)
{
	if (!FactoryFreeFall::IsUsableWorld(World))
	{
		return nullptr;
	}

	if (PreviewActor.IsValid() && PreviewActor->GetWorld() == World && PreviewLineBatch.IsValid())
	{
		return PreviewLineBatch.Get();
	}

	ClearPreview();

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = MakeUniqueObjectName(World->PersistentLevel, AActor::StaticClass(), TEXT("FactoryFreeFallPreview"));
	SpawnParameters.ObjectFlags = RF_Transient;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* NewPreviewActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParameters);
	if (!NewPreviewActor)
	{
		return nullptr;
	}

	NewPreviewActor->bIsEditorOnlyActor = true;
	NewPreviewActor->SetIsTemporarilyHiddenInEditor(false);
	NewPreviewActor->SetActorHiddenInGame(true);
	NewPreviewActor->SetActorEnableCollision(false);
#if WITH_EDITOR
	NewPreviewActor->SetActorLabel(TEXT("FactoryFreeFallPreview"), false);
#endif

	UArrowComponent* NewHandle = NewObject<UArrowComponent>(NewPreviewActor, TEXT("FreeFallPreviewCenterHandle"), RF_Transient);
	if (!NewHandle)
	{
		World->DestroyActor(NewPreviewActor);
		return nullptr;
	}

	NewHandle->SetMobility(EComponentMobility::Movable);
	NewHandle->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	NewHandle->ArrowColor = FColor::Yellow;
	NewHandle->ArrowSize = 2.0f;
	NewPreviewActor->SetRootComponent(NewHandle);
	NewPreviewActor->AddInstanceComponent(NewHandle);
	NewHandle->RegisterComponent();

	ULineBatchComponent* NewLineBatch = NewObject<ULineBatchComponent>(NewPreviewActor, TEXT("FreeFallPreviewLines"), RF_Transient);
	if (!NewLineBatch)
	{
		World->DestroyActor(NewPreviewActor);
		return nullptr;
	}

	NewLineBatch->SetMobility(EComponentMobility::Movable);
	NewLineBatch->bCalculateAccurateBounds = true;
	NewLineBatch->SetupAttachment(NewHandle);
	NewPreviewActor->AddInstanceComponent(NewLineBatch);
	NewLineBatch->RegisterComponent();

	bSyncingPreviewActorTransform = true;
	NewPreviewActor->SetActorLocation(ResolvePreviewCenterLocation());
	bSyncingPreviewActorTransform = false;

	PreviewActor = NewPreviewActor;
	PreviewHandleComponent = NewHandle;
	PreviewLineBatch = NewLineBatch;
	return NewLineBatch;
}

FVector SFactoryFreeFallGeneratorPanel::ResolvePreviewCenterLocation() const
{
	if (!Settings.IsValid())
	{
		return FVector::ZeroVector;
	}

	UWorld* World = FactoryFreeFall::GetEditorWorld();
	const ACharacter* TargetCharacter = Settings->bUseTargetAsGridCenter
		? FactoryFreeFall::ResolveTargetCharacter(World, Settings.Get())
		: nullptr;
	const FVector2D CenterXY = TargetCharacter
		? FVector2D(TargetCharacter->GetActorLocation().X, TargetCharacter->GetActorLocation().Y)
		: Settings->GridCenterXY;

	return FVector(CenterXY.X, CenterXY.Y, Settings->SpawnHeightZ);
}

void SFactoryFreeFallGeneratorPanel::SyncSettingsFromPreviewActor()
{
	if (!Settings.IsValid() || !PreviewActor.IsValid() || bSyncingPreviewActorTransform)
	{
		return;
	}

	const FVector PreviewLocation = PreviewActor->GetActorLocation();
	Settings->Modify();
	Settings->bUseTargetAsGridCenter = false;
	Settings->GridCenterXY = FVector2D(PreviewLocation.X, PreviewLocation.Y);
	Settings->SpawnHeightZ = PreviewLocation.Z;

	if (DetailsView.IsValid())
	{
		DetailsView->ForceRefresh();
	}

	UpdatePreviewFromSettings(false);
}

void SFactoryFreeFallGeneratorPanel::OnSettingsPropertyChanged(UObject* Object, FPropertyChangedEvent& Event)
{
	if (bSyncingPreviewActorTransform)
	{
		return;
	}

	if (PreviewActor.IsValid() && (Object == PreviewActor.Get() || Object == PreviewActor->GetRootComponent() || Object == PreviewHandleComponent.Get()))
	{
		SyncSettingsFromPreviewActor();
		return;
	}

	if (!Settings.IsValid() || Object != Settings.Get())
	{
		return;
	}

	UpdatePreviewFromSettings(false);
}

void SFactoryFreeFallGeneratorPanel::Notify(const FString& Message, const bool bSuccess) const
{
	FNotificationInfo Info(FText::FromString(Message));
	Info.ExpireDuration = 5.0f;
	Info.bUseSuccessFailIcons = true;
	Info.Image = FAppStyle::GetBrush(bSuccess ? TEXT("Icons.Success") : TEXT("Icons.Error"));
	FSlateNotificationManager::Get().AddNotification(Info);
}
