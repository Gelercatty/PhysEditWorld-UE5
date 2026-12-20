#include "PipelineTerminal/SPipelineTerminalPanel.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "HAL/PlatformFileManager.h"
#include "HAL/PlatformProcess.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Styling/AppStyle.h"
#include "Containers/StringView.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/STableRow.h"
#include "Layout/Visibility.h"
#include "PipelineTerminal/DataFactoryPipelineSnapshot.h"

#define LOCTEXT_NAMESPACE "PipelineTerminalPanel"

void SPipelineTerminalPanel::Construct(const FArguments& InArgs)
{
	DatasetDirAbs = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Dataset"));
	JsonPathHint = DatasetDirAbs / TEXT(".pipeline_terminal_view.json");
	ChildSlot
	[
		SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 8.f, 8.f, 4.f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(NSLOCTEXT(
				"PipelineTerminalPanel",
				"Intro",
				"Job status refreshes every two seconds from Saved/Dataset."))
			.Font(FAppStyle::GetFontStyle("Small"))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 6.f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Text(NSLOCTEXT(
				"PipelineTerminalPanel",
				"Disclaimer",
				"Monitor only. Manage renders in Movie Render Queue. Batch processing requires an external runner."))
			.Font(FAppStyle::GetFontStyle("Small"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 4.f)
		[
			SNew(STextBlock)
			.Text_Lambda([this]()
			{
				return FText::FromString(SummaryTimeText);
			})
			.Font(FAppStyle::GetFontStyle("Small"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 4.f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Visibility_Lambda([this]()
			{
				return MrqStatusLine.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
			})
			.Text_Lambda([this]()
			{
				return FText::FromString(MrqStatusLine);
			})
			.Font(FAppStyle::GetFontStyle("Small"))
			.ColorAndOpacity(FSlateColor(FLinearColor(0.2f, 0.7f, 0.3f)))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 6.f)
		[
			SNew(STextBlock)
			.AutoWrapText(true)
			.Visibility_Lambda([this]()
			{
				return ActivityHintLine.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
			})
			.Text_Lambda([this]()
			{
				return FText::FromString(ActivityHintLine);
			})
			.Font(FAppStyle::GetFontStyle("Small"))
			.ColorAndOpacity(FSlateColor::UseSubduedForeground())
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 2.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.GroupBorder"))
			.Padding(FMargin(6.f))
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.MinWidth(28.f)
				.Padding(4.f, 0.f)
				[
					SNew(STextBlock)
					.Text(NSLOCTEXT("PipelineTerminalPanel", "HdrId", "#"))
					.Font(FAppStyle::GetFontStyle("Bold"))
				]
				+ SHorizontalBox::Slot()
				.FillWidth(1.f)
				.Padding(4.f, 0.f)
				[
					SNew(STextBlock)
					.Text(NSLOCTEXT("PipelineTerminalPanel", "HdrPath", "Job path"))
					.Font(FAppStyle::GetFontStyle("Bold"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.MinWidth(60.f)
				.Padding(4.f, 0.f)
				[
					SNew(STextBlock)
					.Text(NSLOCTEXT("PipelineTerminalPanel", "HdrSize", "Size"))
					.Font(FAppStyle::GetFontStyle("Bold"))
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				.MinWidth(76.f)
				.Padding(4.f, 0.f)
				[
					SNew(STextBlock)
					.Text(NSLOCTEXT("PipelineTerminalPanel", "HdrStatus", "Status"))
					.Font(FAppStyle::GetFontStyle("Bold"))
				]
			]
		]
		+ SVerticalBox::Slot()
		.FillHeight(1.f)
		.Padding(8.f, 0.f, 8.f, 6.f)
		[
			SNew(SBorder)
			.BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder"))
			.Padding(FMargin(2.f))
			[
				SAssignNew(JobListView, SListView<TSharedPtr<FPipelineJobRowItem>>)
				.ListItemsSource(&JobItems)
				.SelectionMode(ESelectionMode::None)
				.OnGenerateRow(this, &SPipelineTerminalPanel::OnGenerateJobRow)
			]
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 2.f)
		[
			SAssignNew(RenderProgressLabel, STextBlock)
			.Text(NSLOCTEXT("PipelineTerminalPanel", "RenderProgLbl", "Rendered"))
			.Font(FAppStyle::GetFontStyle("Small"))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 6.f)
		[
			SAssignNew(RenderProgressBar, SProgressBar)
			.Percent_Lambda([this]() { return RenderProgressFraction; })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 2.f)
		[
			SAssignNew(ExtractProgressLabel, STextBlock)
			.Text(NSLOCTEXT("PipelineTerminalPanel", "ExtractProgLbl", "Extracted"))
			.Font(FAppStyle::GetFontStyle("Small"))
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 8.f)
		[
			SAssignNew(ExtractProgressBar, SProgressBar)
			.Percent_Lambda([this]() { return ExtractProgressFraction; })
		]
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(8.f, 0.f, 8.f, 8.f)
		[
			SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("PipelineTerminalPanel", "Refresh", "Refresh"))
				.OnClicked(this, &SPipelineTerminalPanel::OnRefreshClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("PipelineTerminalPanel", "OpenSavedDataset", "Open Dataset"))
				.OnClicked(this, &SPipelineTerminalPanel::OnOpenSavedDatasetClicked)
			]
			+ SWrapBox::Slot()
			[
				SNew(SButton)
				.Text(NSLOCTEXT("PipelineTerminalPanel", "StartOutput", "Write Snapshot"))
				.ToolTipText(NSLOCTEXT(
					"PipelineTerminalPanel",
					"StartOutputTip",
					"Scan Saved/Dataset and update the local JSON now."))
				.OnClicked(this, &SPipelineTerminalPanel::OnStartOutputClicked)
			]

		]
	];

	RefreshFromDisk();
	RegisterActiveTimer(2.0f, FWidgetActiveTimerDelegate::CreateSP(this, &SPipelineTerminalPanel::HandleRefreshTimer));
}

EActiveTimerReturnType SPipelineTerminalPanel::HandleRefreshTimer(double InCurrentTime, float InDeltaTime)
{
	RefreshFromDisk();
	return EActiveTimerReturnType::Continue;
}

void SPipelineTerminalPanel::ApplyProgressFromCounts(
	const int32 Extracted,
	const int32 RenderedAwaiting,
	const int32 PendingRender,
	const int32 TotalRoots)
{
	const int32 Total = FMath::Max(1, TotalRoots);
	const int32 RenderDone = RenderedAwaiting + Extracted;
	RenderProgressFraction = FMath::Clamp(static_cast<float>(RenderDone) / static_cast<float>(Total), 0.f, 1.f);
	ExtractProgressFraction = FMath::Clamp(static_cast<float>(Extracted) / static_cast<float>(Total), 0.f, 1.f);

	if (RenderProgressLabel.IsValid())
	{
		RenderProgressLabel->SetText(FText::Format(
			NSLOCTEXT("PipelineTerminalPanel", "RenderProgFmt", "Rendered  {0} / {1}"),
			FText::AsNumber(RenderDone),
			FText::AsNumber(TotalRoots)));
	}
	if (ExtractProgressLabel.IsValid())
	{
		ExtractProgressLabel->SetText(FText::Format(
			NSLOCTEXT("PipelineTerminalPanel", "ExtractProgFmt", "Extracted  {0} / {1}"),
			FText::AsNumber(Extracted),
			FText::AsNumber(TotalRoots)));
	}
}

FReply SPipelineTerminalPanel::OnRefreshClicked()
{
	UE_LOG(LogTemp, Log, TEXT("PipelineTerminal: refreshed %s"), *JsonPathHint);
	RefreshFromDisk();
	return FReply::Handled();
}

FReply SPipelineTerminalPanel::OnOpenSavedDatasetClicked()
{
	IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
	if (!PF.DirectoryExists(*DatasetDirAbs))
	{
		PF.CreateDirectoryTree(*DatasetDirAbs);
		UE_LOG(LogTemp, Log, TEXT("PipelineTerminal: created folder %s"), *DatasetDirAbs);
	}
	FPlatformProcess::ExploreFolder(*DatasetDirAbs);
	return FReply::Handled();
}

FReply SPipelineTerminalPanel::OnStartOutputClicked()
{
	const bool bOk = DataFactoryPipelineSnapshot::WriteTerminalViewJson();
	if (bOk)
	{
		UE_LOG(LogTemp, Log, TEXT("PipelineTerminal: wrote snapshot %s"), *JsonPathHint);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("PipelineTerminal: snapshot write failed"));
	}
	RefreshFromDisk();
	return FReply::Handled();
}

void SPipelineTerminalPanel::RefreshFromDisk()
{
	const FString JsonPath = JsonPathHint;

	if (!FPaths::FileExists(JsonPath))
	{
		ActivityHintLine.Reset();
		MrqStatusLine.Reset();
		SummaryTimeText = TEXT("Waiting for a snapshot. Check write access to Saved/Dataset.");
		RenderProgressFraction = 0.f;
		ExtractProgressFraction = 0.f;
		JobItems.Reset();
		if (RenderProgressLabel.IsValid())
		{
			RenderProgressLabel->SetText(NSLOCTEXT("PipelineTerminalPanel", "RenderProgLbl", "Rendered"));
		}
		if (ExtractProgressLabel.IsValid())
		{
			ExtractProgressLabel->SetText(NSLOCTEXT("PipelineTerminalPanel", "ExtractProgLbl", "Extracted"));
		}
		if (JobListView.IsValid())
		{
			JobListView->RequestListRefresh();
		}
		return;
	}

	FString JsonString;
	if (!FFileHelper::LoadFileToString(JsonString, *JsonPath))
	{
		ActivityHintLine.Reset();
		MrqStatusLine.Reset();
		SummaryTimeText = TEXT("Unable to read snapshot.");
		JobItems.Reset();
		if (JobListView.IsValid())
		{
			JobListView->RequestListRefresh();
		}
		return;
	}

	TSharedPtr<FJsonValue> JsonValue;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonString);
	if (!FJsonSerializer::Deserialize(Reader, JsonValue) || !JsonValue.IsValid())
	{
		ActivityHintLine.Reset();
		MrqStatusLine.Reset();
		SummaryTimeText = TEXT("Invalid snapshot JSON.");
		JobItems.Reset();
		if (JobListView.IsValid())
		{
			JobListView->RequestListRefresh();
		}
		return;
	}

	const TSharedPtr<FJsonObject> Root = JsonValue->AsObject();
	if (!Root.IsValid())
	{
		ActivityHintLine.Reset();
		MrqStatusLine.Reset();
		SummaryTimeText = TEXT("Invalid snapshot object.");
		JobItems.Reset();
		if (JobListView.IsValid())
		{
			JobListView->RequestListRefresh();
		}
		return;
	}

	FString GenAt;
	Root->TryGetStringField(FStringView(TEXT("generated_at_utc")), GenAt);
	SummaryTimeText = GenAt.IsEmpty() ? TEXT("") : FString::Printf(TEXT("Snapshot (UTC)  %s"), *GenAt);

	bool bLogRecent = false;
	const TSharedPtr<FJsonObject>* ActivityObj = nullptr;
	if (Root->TryGetObjectField(FStringView(TEXT("activity")), ActivityObj) && ActivityObj != nullptr && ActivityObj->IsValid())
	{
		(*ActivityObj)->TryGetBoolField(FStringView(TEXT("automatic_array_log_recent")), bLogRecent);
	}
	ActivityHintLine.Reset();
	if (bLogRecent)
	{
		if (!ActivityHintLine.IsEmpty())
		{
			ActivityHintLine += LINE_TERMINATOR;
		}
		ActivityHintLine += TEXT("Recent batch activity detected.");
	}

	MrqStatusLine.Reset();
	const TSharedPtr<FJsonObject>* MrqStatusObj = nullptr;
	if (Root->TryGetObjectField(FStringView(TEXT("mrq_status")), MrqStatusObj) && MrqStatusObj != nullptr && MrqStatusObj->IsValid())
	{
		double TotalInQueue = 0;
		double ConsumedJobs = 0;
		double RemainingJobs = 0;
		bool bMrqRendering = false;
		FString CurrentJobName;
		(*MrqStatusObj)->TryGetNumberField(FStringView(TEXT("total_jobs_in_queue")), TotalInQueue);
		(*MrqStatusObj)->TryGetNumberField(FStringView(TEXT("consumed_jobs")), ConsumedJobs);
		(*MrqStatusObj)->TryGetNumberField(FStringView(TEXT("remaining_jobs")), RemainingJobs);
		(*MrqStatusObj)->TryGetBoolField(FStringView(TEXT("is_rendering")), bMrqRendering);
		(*MrqStatusObj)->TryGetStringField(FStringView(TEXT("current_job_name")), CurrentJobName);

		if (TotalInQueue > 0 || bMrqRendering)
		{
			MrqStatusLine = FString::Printf(
				TEXT("Movie Render Queue  %d jobs (%d done, %d left)%s%s"),
				static_cast<int32>(TotalInQueue),
				static_cast<int32>(ConsumedJobs),
				static_cast<int32>(RemainingJobs),
				bMrqRendering ? TEXT(" | Rendering") : TEXT(" | Idle"),
				CurrentJobName.IsEmpty() ? TEXT("") : *FString::Printf(TEXT(" | Current job  %s"), *CurrentJobName));
		}
	}

	int32 Extracted = 0;
	int32 RenderedAwaiting = 0;
	int32 PendingRender = 0;
	int32 TotalRoots = 0;

	const TSharedPtr<FJsonObject>* CountsObjPtr = nullptr;
	if (Root->TryGetObjectField(FStringView(TEXT("counts")), CountsObjPtr) && CountsObjPtr != nullptr && CountsObjPtr->IsValid())
	{
		const TSharedPtr<FJsonObject>& CountsObj = *CountsObjPtr;
		double D = 0;
		if (CountsObj->TryGetNumberField(FStringView(TEXT("extracted")), D))
		{
			Extracted = static_cast<int32>(D);
		}
		if (CountsObj->TryGetNumberField(FStringView(TEXT("rendered_awaiting_extract")), D))
		{
			RenderedAwaiting = static_cast<int32>(D);
		}
		if (CountsObj->TryGetNumberField(FStringView(TEXT("pending_render")), D))
		{
			PendingRender = static_cast<int32>(D);
		}
		if (CountsObj->TryGetNumberField(FStringView(TEXT("total_job_roots")), D))
		{
			TotalRoots = static_cast<int32>(D);
		}
	}

	const TSharedPtr<FJsonObject>* ProgressPtr = nullptr;
	bool bUsedProgressObject = false;
	bool bUsedSchedulerProgress = false;
	const TSharedPtr<FJsonObject>* SchedulerProgressPtr = nullptr;
	if (Root->TryGetObjectField(FStringView(TEXT("scheduler_progress")), SchedulerProgressPtr) && SchedulerProgressPtr != nullptr && SchedulerProgressPtr->IsValid())
	{
		double PlanDone = 0;
		double PlanTotal = 0;
		double PlanFraction = 0;
		double RenderDoneSch = 0;
		double RenderTotalSch = 0;
		double RenderFractionSch = 0;
		(*SchedulerProgressPtr)->TryGetNumberField(FStringView(TEXT("plan_done_count")), PlanDone);
		(*SchedulerProgressPtr)->TryGetNumberField(FStringView(TEXT("plan_total_count")), PlanTotal);
		(*SchedulerProgressPtr)->TryGetNumberField(FStringView(TEXT("plan_fraction")), PlanFraction);
		(*SchedulerProgressPtr)->TryGetNumberField(FStringView(TEXT("render_done_count")), RenderDoneSch);
		(*SchedulerProgressPtr)->TryGetNumberField(FStringView(TEXT("render_total_count")), RenderTotalSch);
		(*SchedulerProgressPtr)->TryGetNumberField(FStringView(TEXT("render_fraction")), RenderFractionSch);

		if (RenderProgressLabel.IsValid())
		{
			RenderProgressLabel->SetText(FText::Format(
				NSLOCTEXT("PipelineTerminalPanel", "RenderProgSchedulerFmt", "Rendered  {0} / {1} scheduled"),
				FText::AsNumber(static_cast<int32>(RenderDoneSch)),
				FText::AsNumber(static_cast<int32>(RenderTotalSch))));
		}
		if (ExtractProgressLabel.IsValid())
		{
			ExtractProgressLabel->SetText(FText::Format(
				NSLOCTEXT("PipelineTerminalPanel", "ExtractProgSchedulerFmt", "Extracted  {0} / {1} scheduled"),
				FText::AsNumber(static_cast<int32>(PlanDone)),
				FText::AsNumber(static_cast<int32>(PlanTotal))));
		}
		RenderProgressFraction = FMath::Clamp(static_cast<float>(RenderFractionSch), 0.f, 1.f);
		ExtractProgressFraction = FMath::Clamp(static_cast<float>(PlanFraction), 0.f, 1.f);
		bUsedSchedulerProgress = (PlanTotal > 0 || RenderTotalSch > 0);
	}

	if (!bUsedSchedulerProgress && Root->TryGetObjectField(FStringView(TEXT("progress")), ProgressPtr) && ProgressPtr != nullptr && ProgressPtr->IsValid())
	{
		double Rf = 0;
		double Ef = 0;
		const bool bHasRf = (*ProgressPtr)->TryGetNumberField(FStringView(TEXT("render_fraction")), Rf);
		const bool bHasEf = (*ProgressPtr)->TryGetNumberField(FStringView(TEXT("extract_fraction")), Ef);
		if (bHasRf)
		{
			RenderProgressFraction = FMath::Clamp(static_cast<float>(Rf), 0.f, 1.f);
		}
		if (bHasEf)
		{
			ExtractProgressFraction = FMath::Clamp(static_cast<float>(Ef), 0.f, 1.f);
		}
		bUsedProgressObject = bHasRf && bHasEf;

		double D = 0;
		int32 Rdc = 0;
		int32 Edc = 0;
		if ((*ProgressPtr)->TryGetNumberField(FStringView(TEXT("render_done_count")), D))
		{
			Rdc = static_cast<int32>(D);
		}
		if ((*ProgressPtr)->TryGetNumberField(FStringView(TEXT("extract_done_count")), D))
		{
			Edc = static_cast<int32>(D);
		}
		if (RenderProgressLabel.IsValid())
		{
			RenderProgressLabel->SetText(FText::Format(
				NSLOCTEXT("PipelineTerminalPanel", "RenderProgFmt", "Rendered  {0} / {1}"),
				FText::AsNumber(Rdc),
				FText::AsNumber(TotalRoots)));
		}
		if (ExtractProgressLabel.IsValid())
		{
			ExtractProgressLabel->SetText(FText::Format(
				NSLOCTEXT("PipelineTerminalPanel", "ExtractProgFmt", "Extracted  {0} / {1}"),
				FText::AsNumber(Edc),
				FText::AsNumber(TotalRoots)));
		}
	}

	if (!bUsedProgressObject)
	{
		ApplyProgressFromCounts(Extracted, RenderedAwaiting, PendingRender, TotalRoots);
	}

	if (ExtractProgressLabel.IsValid() && bLogRecent && RenderedAwaiting > 0 && TotalRoots > 0 && Extracted < TotalRoots)
	{
		FString S = ExtractProgressLabel->GetText().ToString();
		S += TEXT("  ·  Recent work may still be syncing.");
		ExtractProgressLabel->SetText(FText::FromString(S));
	}

	JobItems.Reset();

	const TArray<TSharedPtr<FJsonValue>>* JobsArray = nullptr;
	if (Root->TryGetArrayField(FStringView(TEXT("jobs")), JobsArray) && JobsArray)
	{
		int32 FallbackIndex = 0;
		for (const TSharedPtr<FJsonValue>& Val : *JobsArray)
		{
			const TSharedPtr<FJsonObject> Obj = Val.IsValid() ? Val->AsObject() : nullptr;
			if (!Obj.IsValid())
			{
				continue;
			}

			TSharedPtr<FPipelineJobRowItem> Row = MakeShared<FPipelineJobRowItem>();
			double Ri = 0;
			if (Obj->TryGetNumberField(FStringView(TEXT("row_index")), Ri))
			{
				Row->RowIndex = static_cast<int32>(Ri);
			}
			else
			{
				++FallbackIndex;
				Row->RowIndex = FallbackIndex;
			}
			Obj->TryGetStringField(FStringView(TEXT("raw_path")), Row->RawPath);
			if (Row->RawPath.IsEmpty())
			{
				FString Id;
				Obj->TryGetStringField(FStringView(TEXT("id")), Id);
				Row->RawPath = Id;
			}
			if (!Obj->TryGetStringField(FStringView(TEXT("size_human")), Row->SizeHuman) || Row->SizeHuman.IsEmpty())
			{
				Row->SizeHuman = TEXT("—");
			}
			FString Phase;
			Obj->TryGetStringField(FStringView(TEXT("phase")), Phase);
			if (Phase == TEXT("extracted")) Row->Status = TEXT("Extracted");
			else if (Phase == TEXT("rendered")) Row->Status = TEXT("Rendered");
			else if (Phase == TEXT("pending_render")) Row->Status = TEXT("Queued");
			else Row->Status = Phase.IsEmpty() ? TEXT("Unknown") : Phase;
			JobItems.Add(Row);
		}
	}
	if (JobItems.IsEmpty() && ActivityHintLine.IsEmpty()) ActivityHintLine = TEXT("No batch jobs found in this project.");

	if (JobListView.IsValid())
	{
		JobListView->RequestListRefresh();
	}
	if (RenderProgressBar.IsValid())
	{
		RenderProgressBar->Invalidate(EInvalidateWidget::LayoutAndVolatility);
	}
	if (ExtractProgressBar.IsValid())
	{
		ExtractProgressBar->Invalidate(EInvalidateWidget::LayoutAndVolatility);
	}
}

TSharedRef<ITableRow> SPipelineTerminalPanel::OnGenerateJobRow(
	TSharedPtr<FPipelineJobRowItem> Item,
	const TSharedRef<STableViewBase>& OwnerTable)
{
	if (!Item.IsValid())
	{
		return SNew(STableRow<TSharedPtr<FPipelineJobRowItem>>, OwnerTable);
	}

	return SNew(STableRow<TSharedPtr<FPipelineJobRowItem>>, OwnerTable)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.MinWidth(28.f)
			.VAlign(VAlign_Center)
			.Padding(6.f, 2.f)
			[
				SNew(STextBlock)
				.Text(FText::AsNumber(Item->RowIndex))
				.Font(FAppStyle::GetFontStyle("Small"))
			]
			+ SHorizontalBox::Slot()
			.FillWidth(1.f)
			.VAlign(VAlign_Center)
			.Padding(4.f, 2.f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Item->RawPath))
				.Font(FAppStyle::GetFontStyle("Small"))
				.AutoWrapText(false)
				.ToolTipText(FText::FromString(Item->RawPath))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.MinWidth(60.f)
			.VAlign(VAlign_Center)
			.Padding(4.f, 2.f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Item->SizeHuman))
				.Font(FAppStyle::GetFontStyle("Small"))
			]
			+ SHorizontalBox::Slot()
			.AutoWidth()
			.MinWidth(76.f)
			.VAlign(VAlign_Center)
			.Padding(4.f, 2.f)
			[
				SNew(STextBlock)
				.Text(FText::FromString(Item->Status))
				.Font(FAppStyle::GetFontStyle("Small"))
			]
		];
}

#undef LOCTEXT_NAMESPACE
