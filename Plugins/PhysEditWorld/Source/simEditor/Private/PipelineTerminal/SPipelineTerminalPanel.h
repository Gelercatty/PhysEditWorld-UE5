#pragma once

#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class SProgressBar;
class STextBlock;

struct FPipelineJobRowItem
{
	int32 RowIndex = 0;
	FString RawPath;
	FString SizeHuman;
	FString Status;
};

class SPipelineTerminalPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPipelineTerminalPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	EActiveTimerReturnType HandleRefreshTimer(double InCurrentTime, float InDeltaTime);

	void RefreshFromDisk();
	void ApplyProgressFromCounts(int32 Extracted, int32 RenderedAwaiting, int32 PendingRender, int32 TotalRoots);

	FReply OnRefreshClicked();
	FReply OnOpenSavedDatasetClicked();
	FReply OnStartOutputClicked();

	TSharedRef<ITableRow> OnGenerateJobRow(TSharedPtr<FPipelineJobRowItem> Item, const TSharedRef<STableViewBase>& OwnerTable);

	FString DatasetDirAbs;


	float RenderProgressFraction = 0.f;
	float ExtractProgressFraction = 0.f;

	FString SummaryTimeText;
	FString ActivityHintLine;
	FString MrqStatusLine;
	FString JsonPathHint;

	TArray<TSharedPtr<FPipelineJobRowItem>> JobItems;
	TSharedPtr<SListView<TSharedPtr<FPipelineJobRowItem>>> JobListView;

	TSharedPtr<SProgressBar> RenderProgressBar;
	TSharedPtr<SProgressBar> ExtractProgressBar;
	TSharedPtr<STextBlock> RenderProgressLabel;
	TSharedPtr<STextBlock> ExtractProgressLabel;
};
