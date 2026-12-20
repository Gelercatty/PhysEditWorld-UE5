#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/Views/SListView.h"

class AActor;
class ITableRow;
class STableViewBase;
class STextBlock;
class ULineBatchComponent;
class UWorld;

struct FFactoryNavMeshPathViewEntry
{
	FString RouteId;
	FString CsvFileName;
	TArray<FVector> Points;
	float PathLengthCm = 0.0f;
	int32 JumpPointIndex = INDEX_NONE;
	int32 LandingPointIndex = INDEX_NONE;
	bool bJumpRoute = false;

	FString BuildDisplayLabel() const;
};

class SNavMeshPathViewerPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SNavMeshPathViewerPanel) {}
	SLATE_END_ARGS()

	~SNavMeshPathViewerPanel();
	void Construct(const FArguments& InArgs);

private:
	FReply OnReloadClicked();
	FReply OnDrawSelectedClicked();
	FReply OnDrawAllClicked();
	FReply OnFocusSelectedClicked();
	FReply OnClearClicked();
	void OnPathSelectionChanged(
		TSharedPtr<FFactoryNavMeshPathViewEntry> Item,
		ESelectInfo::Type SelectInfo);
	void OnLineThicknessChanged(float NewValue);

	TSharedRef<ITableRow> GeneratePathRow(
		TSharedPtr<FFactoryNavMeshPathViewEntry> Item,
		const TSharedRef<STableViewBase>& OwnerTable) const;

	bool LoadAuditForCurrentLevel();
	bool PopulateFromAudit(const FString& AuditPath, const TSharedPtr<class FJsonObject>& RootObject);
	void DrawPaths(
		const TArray<TSharedPtr<FFactoryNavMeshPathViewEntry>>& Paths,
		bool bUpdateStatus = true);
	void RefreshDrawnPathStyles();
	ULineBatchComponent* EnsurePreviewLineBatch(UWorld* World);
	void ClearPreview();
	void SetStatus(const FString& Message);

	TArray<TSharedPtr<FFactoryNavMeshPathViewEntry>> PathEntries;
	TSharedPtr<SListView<TSharedPtr<FFactoryNavMeshPathViewEntry>>> PathListView;
	TSharedPtr<STextBlock> SceneTextBlock;
	TSharedPtr<STextBlock> AuditPathTextBlock;
	TSharedPtr<STextBlock> StatusTextBlock;
	TWeakObjectPtr<AActor> PreviewActor;
	TWeakObjectPtr<ULineBatchComponent> PreviewLineBatch;
	TSet<FString> DrawnRouteIds;
	float LineThickness = 4.0f;
	FString LoadedSceneName;
	FString LoadedLevelPath;
	FString LoadedAuditPath;
};
