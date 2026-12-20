#include "NavMeshPathViewer/SNavMeshPathViewerPanel.h"

#include "Components/LineBatchComponent.h"
#include "Components/SceneComponent.h"
#include "Dom/JsonObject.h"
#include "Editor.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSpinBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"

namespace FactoryNavMeshPathViewer
{
	constexpr uint32 PreviewBatchId = 0x4E415650u;
	constexpr float PreviewZOffsetCm = 20.0f;
	constexpr float FocusPaddingCm = 200.0f;
	constexpr float MinLineThickness = 1.0f;
	constexpr float MaxLineThickness = 20.0f;
	constexpr float DimmedPathAlpha = 0.5f;
	constexpr float SelectedPathThicknessScale = 1.75f;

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
			if (WorldContext.WorldType == EWorldType::Editor && IsUsableWorld(WorldContext.World()))
			{
				return WorldContext.World();
			}
		}

		return IsUsableWorld(GEditor->GetEditorWorldContext().World())
			? GEditor->GetEditorWorldContext().World()
			: nullptr;
	}

	static FString NormalizeLevelPackagePath(const FString& InPath)
	{
		if (InPath.IsEmpty())
		{
			return FString();
		}

		return InPath.Contains(TEXT("."))
			? FPackageName::ObjectPathToPackageName(InPath)
			: InPath;
	}

	static bool LoadJsonObject(const FString& Path, TSharedPtr<FJsonObject>& OutObject)
	{
		FString JsonText;
		if (!FFileHelper::LoadFileToString(JsonText, *Path))
		{
			return false;
		}

		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
		return FJsonSerializer::Deserialize(Reader, OutObject) && OutObject.IsValid();
	}

	static bool ParsePoint(const TSharedPtr<FJsonValue>& Value, FVector& OutPoint)
	{
		if (!Value.IsValid() || Value->Type != EJson::Array)
		{
			return false;
		}

		const TArray<TSharedPtr<FJsonValue>>& Coordinates = Value->AsArray();
		if (Coordinates.Num() < 3)
		{
			return false;
		}

		OutPoint = FVector(
			Coordinates[0]->AsNumber(),
			Coordinates[1]->AsNumber(),
			Coordinates[2]->AsNumber());
		return true;
	}

	static float CalculatePathLength(const TArray<FVector>& Points)
	{
		float Total = 0.0f;
		for (int32 Index = 1; Index < Points.Num(); ++Index)
		{
			Total += FVector::Distance(Points[Index - 1], Points[Index]);
		}
		return Total;
	}
}

FString FFactoryNavMeshPathViewEntry::BuildDisplayLabel() const
{
	const FString Kind = bJumpRoute ? TEXT("Jump") : TEXT("Regular");
	const FString CsvPart = CsvFileName.IsEmpty() ? TEXT("no generated CSV") : CsvFileName;
	return FString::Printf(
		TEXT("[%s] %s  |  %.1f m  |  %s"),
		*Kind,
		*RouteId,
		PathLengthCm / 100.0f,
		*CsvPart);
}

SNavMeshPathViewerPanel::~SNavMeshPathViewerPanel()
{
	ClearPreview();
}

void SNavMeshPathViewerPanel::Construct(const FArguments& InArgs)
{
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 8.0f, 8.0f, 4.0f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(NSLOCTEXT(
				"FactoryNavMeshPathViewer",
				"Intro",
				"Preview planned routes from navmesh_audit.json. Drawings are temporary."))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 0.0f, 8.0f, 2.0f)
		[
			SAssignNew(SceneTextBlock, STextBlock)
			.AutoWrapText(true)
			.Text(FText::FromString(TEXT("Scene: not loaded")))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 0.0f, 8.0f, 6.0f)
		[
			SAssignNew(AuditPathTextBlock, STextBlock)
			.AutoWrapText(true)
			.Text(FText::FromString(TEXT("Audit: not loaded")))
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
				.Text(NSLOCTEXT("FactoryNavMeshPathViewer", "Reload", "Reload Current Level"))
				.OnClicked(this, &SNavMeshPathViewerPanel::OnReloadClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryNavMeshPathViewer", "DrawSelected", "Draw Selected"))
				.OnClicked(this, &SNavMeshPathViewerPanel::OnDrawSelectedClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryNavMeshPathViewer", "DrawAll", "Draw All"))
				.OnClicked(this, &SNavMeshPathViewerPanel::OnDrawAllClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryNavMeshPathViewer", "FocusSelected", "Focus Selected"))
				.OnClicked(this, &SNavMeshPathViewerPanel::OnFocusSelectedClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("FactoryNavMeshPathViewer", "Clear", "Clear"))
				.OnClicked(this, &SNavMeshPathViewerPanel::OnClearClicked)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 0.0f, 8.0f, 8.0f)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.VAlign(VAlign_Center)
			.Padding(4.0f, 0.0f, 10.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(NSLOCTEXT("FactoryNavMeshPathViewer", "LineThicknessLabel", "Line Thickness"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			[
				SNew(SSpinBox<float>)
				.MinValue(FactoryNavMeshPathViewer::MinLineThickness)
				.MaxValue(FactoryNavMeshPathViewer::MaxLineThickness)
				.MinSliderValue(FactoryNavMeshPathViewer::MinLineThickness)
				.MaxSliderValue(FactoryNavMeshPathViewer::MaxLineThickness)
				.Delta(0.5f)
				.MinDesiredWidth(76.0f)
				.Value_Lambda([this]() { return LineThickness; })
				.OnValueChanged(this, &SNavMeshPathViewerPanel::OnLineThicknessChanged)
				.ToolTipText(NSLOCTEXT(
					"FactoryNavMeshPathViewer",
					"LineThicknessTT",
					"Adjust the base thickness of all drawn paths. Selected paths are emphasized further."))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.0f)
			.VAlign(VAlign_Center)
			.Padding(12.0f, 0.0f, 4.0f, 0.0f)
			[
				SNew(STextBlock)
				.AutoWrapText(true)
				.Text(NSLOCTEXT(
					"FactoryNavMeshPathViewer",
					"SelectionStyleHint",
					"Selected routes are thicker."))
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.0f)
		.Padding(8.0f, 0.0f, 8.0f, 8.0f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			[
				SAssignNew(PathListView, SListView<TSharedPtr<FFactoryNavMeshPathViewEntry>>)
				.ListItemsSource(&PathEntries)
				.SelectionMode(ESelectionMode::Multi)
				.OnGenerateRow(this, &SNavMeshPathViewerPanel::GeneratePathRow)
				.OnSelectionChanged(this, &SNavMeshPathViewerPanel::OnPathSelectionChanged)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.0f, 0.0f, 8.0f, 8.0f)
		[
			SAssignNew(StatusTextBlock, STextBlock)
			.AutoWrapText(true)
			.Text(FText::FromString(TEXT("Ready.")))
		]
	];

	LoadAuditForCurrentLevel();
}

FReply SNavMeshPathViewerPanel::OnReloadClicked()
{
	LoadAuditForCurrentLevel();
	return FReply::Handled();
}

FReply SNavMeshPathViewerPanel::OnDrawSelectedClicked()
{
	TArray<TSharedPtr<FFactoryNavMeshPathViewEntry>> SelectedPaths;
	if (PathListView.IsValid())
	{
		SelectedPaths = PathListView->GetSelectedItems();
	}

	if (SelectedPaths.IsEmpty())
	{
		SetStatus(TEXT("Select one or more routes before drawing."));
		return FReply::Handled();
	}

	DrawPaths(SelectedPaths);
	return FReply::Handled();
}

FReply SNavMeshPathViewerPanel::OnDrawAllClicked()
{
	if (PathEntries.IsEmpty())
	{
		SetStatus(TEXT("No routes are loaded for the current level."));
		return FReply::Handled();
	}

	DrawPaths(PathEntries);
	return FReply::Handled();
}

FReply SNavMeshPathViewerPanel::OnFocusSelectedClicked()
{
	TArray<TSharedPtr<FFactoryNavMeshPathViewEntry>> SelectedPaths;
	if (PathListView.IsValid())
	{
		SelectedPaths = PathListView->GetSelectedItems();
	}

	if (SelectedPaths.IsEmpty())
	{
		SetStatus(TEXT("Select one or more routes before focusing."));
		return FReply::Handled();
	}

	FBox FocusBounds(ForceInit);
	int32 FocusedCount = 0;
	const FVector DisplayOffset(0.0f, 0.0f, FactoryNavMeshPathViewer::PreviewZOffsetCm);
	for (const TSharedPtr<FFactoryNavMeshPathViewEntry>& Entry : SelectedPaths)
	{
		if (!Entry.IsValid() || !DrawnRouteIds.Contains(Entry->RouteId))
		{
			SetStatus(TEXT("The selected route is not currently drawn. Use Draw Selected or Draw All first."));
			return FReply::Handled();
		}

		for (const FVector& Point : Entry->Points)
		{
			FocusBounds += Point + DisplayOffset;
		}
		++FocusedCount;
	}

	if (!FocusBounds.IsValid || FocusedCount == 0 || !GEditor)
	{
		SetStatus(TEXT("Unable to focus the selected route in the active viewport."));
		return FReply::Handled();
	}

	GEditor->MoveViewportCamerasToBox(
		FocusBounds.ExpandBy(FactoryNavMeshPathViewer::FocusPaddingCm),
		true);
	GEditor->RedrawAllViewports(true);
	SetStatus(FString::Printf(
		TEXT("Focused the active viewport on %d selected drawn route(s)."),
		FocusedCount));
	return FReply::Handled();
}

FReply SNavMeshPathViewerPanel::OnClearClicked()
{
	ClearPreview();
	SetStatus(TEXT("Path preview cleared."));
	return FReply::Handled();
}

void SNavMeshPathViewerPanel::OnPathSelectionChanged(
	TSharedPtr<FFactoryNavMeshPathViewEntry> Item,
	ESelectInfo::Type SelectInfo)
{
	RefreshDrawnPathStyles();
}

void SNavMeshPathViewerPanel::OnLineThicknessChanged(const float NewValue)
{
	const float ClampedThickness = FMath::Clamp(
		NewValue,
		FactoryNavMeshPathViewer::MinLineThickness,
		FactoryNavMeshPathViewer::MaxLineThickness);
	if (FMath::IsNearlyEqual(LineThickness, ClampedThickness))
	{
		return;
	}

	LineThickness = ClampedThickness;
	RefreshDrawnPathStyles();
	SetStatus(FString::Printf(TEXT("Line thickness set to %.1f."), LineThickness));
}

TSharedRef<ITableRow> SNavMeshPathViewerPanel::GeneratePathRow(
	const TSharedPtr<FFactoryNavMeshPathViewEntry> Item,
	const TSharedRef<STableViewBase>& OwnerTable) const
{
	const FLinearColor TextColor = Item.IsValid() && Item->bJumpRoute
		? FLinearColor(1.0f, 0.65f, 0.15f)
		: FLinearColor(0.2f, 0.85f, 1.0f);

	return SNew(STableRow<TSharedPtr<FFactoryNavMeshPathViewEntry>>, OwnerTable)
		.Padding(FMargin(4.0f, 2.0f))
		[
			SNew(STextBlock)
			.Text(FText::FromString(Item.IsValid() ? Item->BuildDisplayLabel() : TEXT("Invalid route")))
			.ColorAndOpacity(TextColor)
		];
}

bool SNavMeshPathViewerPanel::LoadAuditForCurrentLevel()
{
	ClearPreview();
	PathEntries.Reset();
	LoadedSceneName.Reset();
	LoadedLevelPath.Reset();
	LoadedAuditPath.Reset();

	if (PathListView.IsValid())
	{
		PathListView->RequestListRefresh();
	}

	UWorld* World = FactoryNavMeshPathViewer::GetEditorWorld();
	if (!FactoryNavMeshPathViewer::IsUsableWorld(World))
	{
		SetStatus(TEXT("No usable editor world is open."));
		return false;
	}

	const FString CurrentLevelPackage = World->GetOutermost()->GetName();
	const FString CurrentLevelShortName = FPackageName::GetShortName(CurrentLevelPackage);
	const FString AuditRoot = FPaths::ProjectSavedDir() / TEXT("NavMeshSequence");
	TArray<FString> AuditFiles;
	IFileManager::Get().FindFilesRecursive(
		AuditFiles,
		*AuditRoot,
		TEXT("navmesh_audit.json"),
		true,
		false,
		false);
	AuditFiles.Sort();

	FString FallbackPath;
	TSharedPtr<FJsonObject> FallbackObject;
	for (const FString& AuditPath : AuditFiles)
	{
		TSharedPtr<FJsonObject> RootObject;
		if (!FactoryNavMeshPathViewer::LoadJsonObject(AuditPath, RootObject))
		{
			continue;
		}

		FString AuditLevelPath;
		RootObject->TryGetStringField(TEXT("level_path"), AuditLevelPath);
		const FString AuditPackage = FactoryNavMeshPathViewer::NormalizeLevelPackagePath(AuditLevelPath);
		if (AuditPackage.Equals(CurrentLevelPackage, ESearchCase::IgnoreCase))
		{
			return PopulateFromAudit(AuditPath, RootObject);
		}

		if (FallbackPath.IsEmpty()
			&& FPackageName::GetShortName(AuditPackage).Equals(CurrentLevelShortName, ESearchCase::IgnoreCase))
		{
			FallbackPath = AuditPath;
			FallbackObject = RootObject;
		}
	}

	if (!FallbackPath.IsEmpty() && FallbackObject.IsValid())
	{
		return PopulateFromAudit(FallbackPath, FallbackObject);
	}

	if (SceneTextBlock.IsValid())
	{
		SceneTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Scene: %s"), *CurrentLevelShortName)));
	}
	if (AuditPathTextBlock.IsValid())
	{
		AuditPathTextBlock->SetText(FText::FromString(TEXT("Audit: no matching navmesh_audit.json")));
	}
	SetStatus(FString::Printf(
		TEXT("No NavMesh audit matches level %s under %s."),
		*CurrentLevelPackage,
		*AuditRoot));
	return false;
}

bool SNavMeshPathViewerPanel::PopulateFromAudit(
	const FString& AuditPath,
	const TSharedPtr<FJsonObject>& RootObject)
{
	if (!RootObject.IsValid())
	{
		SetStatus(TEXT("The selected NavMesh audit is invalid."));
		return false;
	}

	RootObject->TryGetStringField(TEXT("scene_name"), LoadedSceneName);
	RootObject->TryGetStringField(TEXT("level_path"), LoadedLevelPath);
	LoadedAuditPath = AuditPath;

	TMap<FString, FString> CsvFileNameByRoute;
	if (RootObject->HasTypedField<EJson::Object>(TEXT("sequence_generation")))
	{
		const TSharedPtr<FJsonObject> SequenceGeneration = RootObject->GetObjectField(TEXT("sequence_generation"));
		if (SequenceGeneration.IsValid() && SequenceGeneration->HasTypedField<EJson::Array>(TEXT("sequences")))
		{
			for (const TSharedPtr<FJsonValue>& SequenceValue : SequenceGeneration->GetArrayField(TEXT("sequences")))
			{
				const TSharedPtr<FJsonObject> Sequence = SequenceValue.IsValid() ? SequenceValue->AsObject() : nullptr;
				if (!Sequence.IsValid())
				{
					continue;
				}

				FString RouteId;
				FString CsvPath;
				if (Sequence->TryGetStringField(TEXT("route_id"), RouteId)
					&& Sequence->TryGetStringField(TEXT("csv_path"), CsvPath))
				{
					CsvFileNameByRoute.Add(RouteId, FPaths::GetCleanFilename(CsvPath));
				}
			}
		}
	}

	auto AppendRoutes = [this, &RootObject, &CsvFileNameByRoute](const TCHAR* FieldName, const bool bJumpRoute)
	{
		if (!RootObject->HasTypedField<EJson::Array>(FieldName))
		{
			return;
		}

		for (const TSharedPtr<FJsonValue>& RouteValue : RootObject->GetArrayField(FieldName))
		{
			const TSharedPtr<FJsonObject> Route = RouteValue.IsValid() ? RouteValue->AsObject() : nullptr;
			if (!Route.IsValid() || !Route->HasTypedField<EJson::Array>(TEXT("path_points_cm")))
			{
				continue;
			}

			bool bRouteValid = true;
			Route->TryGetBoolField(TEXT("valid"), bRouteValid);
			if (!bRouteValid)
			{
				continue;
			}

			TSharedPtr<FFactoryNavMeshPathViewEntry> Entry = MakeShared<FFactoryNavMeshPathViewEntry>();
			Entry->bJumpRoute = bJumpRoute;
			Route->TryGetStringField(TEXT("route_id"), Entry->RouteId);
			for (const TSharedPtr<FJsonValue>& PointValue : Route->GetArrayField(TEXT("path_points_cm")))
			{
				FVector Point;
				if (FactoryNavMeshPathViewer::ParsePoint(PointValue, Point))
				{
					Entry->Points.Add(Point);
				}
			}

			if (Entry->Points.Num() < 2 || Entry->RouteId.IsEmpty())
			{
				continue;
			}

			double PathLength = 0.0;
			Entry->PathLengthCm = Route->TryGetNumberField(TEXT("path_length_cm"), PathLength)
				? static_cast<float>(PathLength)
				: FactoryNavMeshPathViewer::CalculatePathLength(Entry->Points);

			double JumpPointIndex = INDEX_NONE;
			if (Route->TryGetNumberField(TEXT("jump_point_index"), JumpPointIndex))
			{
				Entry->JumpPointIndex = static_cast<int32>(JumpPointIndex);
			}
			double LandingPointIndex = INDEX_NONE;
			if (Route->TryGetNumberField(TEXT("landing_point_index"), LandingPointIndex))
			{
				Entry->LandingPointIndex = static_cast<int32>(LandingPointIndex);
			}

			if (const FString* CsvFileName = CsvFileNameByRoute.Find(Entry->RouteId))
			{
				Entry->CsvFileName = *CsvFileName;
			}
			PathEntries.Add(Entry);
		}
	};

	AppendRoutes(TEXT("routes"), false);
	AppendRoutes(TEXT("jump_routes"), true);
	PathEntries.StableSort([](
		const TSharedPtr<FFactoryNavMeshPathViewEntry>& Left,
		const TSharedPtr<FFactoryNavMeshPathViewEntry>& Right)
	{
		if (Left->bJumpRoute != Right->bJumpRoute)
		{
			return !Left->bJumpRoute;
		}
		return Left->RouteId < Right->RouteId;
	});

	if (PathListView.IsValid())
	{
		PathListView->RequestListRefresh();
	}
	if (SceneTextBlock.IsValid())
	{
		SceneTextBlock->SetText(FText::FromString(FString::Printf(
			TEXT("Scene: %s    Level: %s"),
			LoadedSceneName.IsEmpty() ? TEXT("Unknown") : *LoadedSceneName,
			*LoadedLevelPath)));
	}
	if (AuditPathTextBlock.IsValid())
	{
		AuditPathTextBlock->SetText(FText::FromString(FString::Printf(TEXT("Audit: %s"), *LoadedAuditPath)));
	}

	int32 RegularCount = 0;
	int32 JumpCount = 0;
	for (const TSharedPtr<FFactoryNavMeshPathViewEntry>& Entry : PathEntries)
	{
		Entry->bJumpRoute ? ++JumpCount : ++RegularCount;
	}
	SetStatus(FString::Printf(
		TEXT("Loaded %d route(s): %d regular, %d jump. Cyan=regular; yellow/red/green=jump run-up/air/landing."),
		PathEntries.Num(),
		RegularCount,
		JumpCount));
	return PathEntries.Num() > 0;
}

void SNavMeshPathViewerPanel::DrawPaths(
	const TArray<TSharedPtr<FFactoryNavMeshPathViewEntry>>& Paths,
	const bool bUpdateStatus)
{
	DrawnRouteIds.Reset();
	UWorld* World = FactoryNavMeshPathViewer::GetEditorWorld();
	ULineBatchComponent* LineBatch = EnsurePreviewLineBatch(World);
	if (!LineBatch)
	{
		SetStatus(TEXT("Unable to create a transient path preview in the editor world."));
		return;
	}

	LineBatch->ClearBatch(FactoryNavMeshPathViewer::PreviewBatchId);
	const FVector DisplayOffset(0.0f, 0.0f, FactoryNavMeshPathViewer::PreviewZOffsetCm);
	TSet<FString> SelectedRouteIds;
	if (PathListView.IsValid())
	{
		for (const TSharedPtr<FFactoryNavMeshPathViewEntry>& SelectedEntry : PathListView->GetSelectedItems())
		{
			if (SelectedEntry.IsValid())
			{
				SelectedRouteIds.Add(SelectedEntry->RouteId);
			}
		}
	}

	bool bHasSelectedDrawnRoute = false;
	for (const TSharedPtr<FFactoryNavMeshPathViewEntry>& Entry : Paths)
	{
		if (Entry.IsValid() && SelectedRouteIds.Contains(Entry->RouteId))
		{
			bHasSelectedDrawnRoute = true;
			break;
		}
	}

	TArray<TSharedPtr<FFactoryNavMeshPathViewEntry>> DrawOrder = Paths;
	DrawOrder.StableSort([&SelectedRouteIds](
		const TSharedPtr<FFactoryNavMeshPathViewEntry>& Left,
		const TSharedPtr<FFactoryNavMeshPathViewEntry>& Right)
	{
		const bool bLeftSelected = Left.IsValid() && SelectedRouteIds.Contains(Left->RouteId);
		const bool bRightSelected = Right.IsValid() && SelectedRouteIds.Contains(Right->RouteId);
		return !bLeftSelected && bRightSelected;
	});

	int32 DrawnCount = 0;
	for (const TSharedPtr<FFactoryNavMeshPathViewEntry>& Entry : DrawOrder)
	{
		if (!Entry.IsValid() || Entry->Points.Num() < 2)
		{
			continue;
		}

		const bool bIsSelected = SelectedRouteIds.Contains(Entry->RouteId);
		const float PathAlpha = bHasSelectedDrawnRoute && !bIsSelected
			? FactoryNavMeshPathViewer::DimmedPathAlpha
			: 1.0f;
		const float PathThickness = LineThickness * (
			bIsSelected ? FactoryNavMeshPathViewer::SelectedPathThicknessScale : 1.0f);

		for (int32 SegmentIndex = 0; SegmentIndex + 1 < Entry->Points.Num(); ++SegmentIndex)
		{
			FLinearColor SegmentColor(0.2f, 0.85f, 1.0f);
			if (Entry->bJumpRoute)
			{
				if (Entry->JumpPointIndex != INDEX_NONE && SegmentIndex < Entry->JumpPointIndex)
				{
					SegmentColor = FLinearColor(1.0f, 0.75f, 0.1f);
				}
				else if (Entry->LandingPointIndex == INDEX_NONE || SegmentIndex < Entry->LandingPointIndex)
				{
					SegmentColor = FLinearColor(1.0f, 0.1f, 0.05f);
				}
				else
				{
					SegmentColor = FLinearColor(0.15f, 1.0f, 0.2f);
				}
			}
			SegmentColor.A = PathAlpha;

			const FVector Start = Entry->Points[SegmentIndex] + DisplayOffset;
			const FVector End = Entry->Points[SegmentIndex + 1] + DisplayOffset;
			LineBatch->DrawLine(
				Start,
				End,
				SegmentColor,
				0,
				PathThickness,
				-1.0f,
				FactoryNavMeshPathViewer::PreviewBatchId);
			if (FVector::Distance(Start, End) >= 100.0f)
			{
				LineBatch->DrawDirectionalArrow(
					Start,
					End,
					24.0f,
					SegmentColor,
					-1.0f,
					0,
					PathThickness,
					FactoryNavMeshPathViewer::PreviewBatchId);
			}
		}

		FLinearColor StartColor = FLinearColor::Green;
		StartColor.A = PathAlpha;
		FLinearColor EndColor(1.0f, 0.0f, 0.8f, PathAlpha);
		LineBatch->DrawSphere(
			Entry->Points[0] + DisplayOffset,
			35.0f,
			12,
			StartColor,
			-1.0f,
			0,
			PathThickness,
			FactoryNavMeshPathViewer::PreviewBatchId);
		LineBatch->DrawSphere(
			Entry->Points.Last() + DisplayOffset,
			35.0f,
			12,
			EndColor,
			-1.0f,
			0,
			PathThickness,
			FactoryNavMeshPathViewer::PreviewBatchId);
		DrawnRouteIds.Add(Entry->RouteId);
		++DrawnCount;
	}

	if (GEditor)
	{
		GEditor->RedrawAllViewports(true);
	}
	if (bUpdateStatus)
	{
		SetStatus(FString::Printf(
			TEXT("Drawing %d planned route(s). Select list rows to highlight them; other drawn routes use 50%% opacity."),
			DrawnCount));
	}
}

void SNavMeshPathViewerPanel::RefreshDrawnPathStyles()
{
	if (DrawnRouteIds.IsEmpty() || !PreviewLineBatch.IsValid())
	{
		return;
	}

	TArray<TSharedPtr<FFactoryNavMeshPathViewEntry>> DrawnPaths;
	for (const TSharedPtr<FFactoryNavMeshPathViewEntry>& Entry : PathEntries)
	{
		if (Entry.IsValid() && DrawnRouteIds.Contains(Entry->RouteId))
		{
			DrawnPaths.Add(Entry);
		}
	}

	if (!DrawnPaths.IsEmpty())
	{
		DrawPaths(DrawnPaths, false);
	}
}

ULineBatchComponent* SNavMeshPathViewerPanel::EnsurePreviewLineBatch(UWorld* World)
{
	if (!FactoryNavMeshPathViewer::IsUsableWorld(World))
	{
		return nullptr;
	}

	if (PreviewActor.IsValid()
		&& PreviewActor->GetWorld() == World
		&& PreviewLineBatch.IsValid())
	{
		return PreviewLineBatch.Get();
	}

	ClearPreview();
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = MakeUniqueObjectName(
		World->PersistentLevel,
		AActor::StaticClass(),
		TEXT("FactoryNavMeshPathPreview"));
	SpawnParameters.ObjectFlags = RF_Transient;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	AActor* NewPreviewActor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, SpawnParameters);
	if (!NewPreviewActor)
	{
		return nullptr;
	}

	NewPreviewActor->bIsEditorOnlyActor = true;
	NewPreviewActor->SetActorHiddenInGame(true);
	NewPreviewActor->SetActorEnableCollision(false);
#if WITH_EDITOR
	NewPreviewActor->SetActorLabel(TEXT("FactoryNavMeshPathPreview"), false);
#endif

	USceneComponent* RootComponent = NewObject<USceneComponent>(NewPreviewActor, TEXT("PathPreviewRoot"), RF_Transient);
	if (!RootComponent)
	{
		World->DestroyActor(NewPreviewActor);
		return nullptr;
	}
	NewPreviewActor->SetRootComponent(RootComponent);
	NewPreviewActor->AddInstanceComponent(RootComponent);
	RootComponent->RegisterComponent();

	ULineBatchComponent* NewLineBatch = NewObject<ULineBatchComponent>(NewPreviewActor, TEXT("PathPreviewLines"), RF_Transient);
	if (!NewLineBatch)
	{
		World->DestroyActor(NewPreviewActor);
		return nullptr;
	}
	NewLineBatch->SetMobility(EComponentMobility::Movable);
	NewLineBatch->bCalculateAccurateBounds = true;
	NewLineBatch->SetupAttachment(RootComponent);
	NewPreviewActor->AddInstanceComponent(NewLineBatch);
	NewLineBatch->RegisterComponent();

	PreviewActor = NewPreviewActor;
	PreviewLineBatch = NewLineBatch;
	return NewLineBatch;
}

void SNavMeshPathViewerPanel::ClearPreview()
{
	DrawnRouteIds.Reset();
	if (PreviewLineBatch.IsValid())
	{
		PreviewLineBatch->ClearBatch(FactoryNavMeshPathViewer::PreviewBatchId);
	}

	if (PreviewActor.IsValid())
	{
		if (UWorld* World = PreviewActor->GetWorld(); FactoryNavMeshPathViewer::IsUsableWorld(World))
		{
			World->DestroyActor(PreviewActor.Get());
		}
	}

	PreviewLineBatch.Reset();
	PreviewActor.Reset();
	if (GEditor)
	{
		GEditor->RedrawAllViewports(true);
	}
}

void SNavMeshPathViewerPanel::SetStatus(const FString& Message)
{
	if (StatusTextBlock.IsValid())
	{
		StatusTextBlock->SetText(FText::FromString(Message));
	}
}
