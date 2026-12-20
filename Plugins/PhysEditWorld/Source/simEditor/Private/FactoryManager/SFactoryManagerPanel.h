#pragma once

#include "FactoryManager/FactoryManagerSettings.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class IDetailsView;
class SNotificationItem;
class SWidget;

class SFactoryManagerPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFactoryManagerPanel) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

private:
	FReply OnRefreshClicked();
	FReply OnRefreshRecordingProgressClicked();
	FReply OnInitializeClicked();
	FReply OnApplyClicked();
	FReply OnApplyInputContextsClicked();
	FReply OnRecordingModeClicked();
	FReply OnReplayModeClicked();
	FReply OnRgbRenderClicked();
	FReply OnDepthRenderClicked();
	FReply OnBrowseCameraConfigJsonClicked();
	FReply OnExportCameraConfigClicked();
	FReply OnApplyCameraConfigClicked();
	FReply OnExportPhysicalConfigClicked();
	FReply OnImportPhysicalConfigsClicked();
	FReply OnAddGenerationBoundsClicked();
	FReply OnSelectGenerationBoundsClicked();
	FReply OnSaveGenerationBoundsClicked();

	void RefreshFromWorld();
	void RefreshRecordingProgressFromDisk();
	TSharedRef<SWidget> BuildActionPanel();
	TSharedRef<SWidget> BuildCameraConfigPanel();
	TSharedRef<SWidget> BuildPhysicalExportPanel();
	TSharedRef<SWidget> BuildGenerationBoundsPanel();
	TSharedRef<SWidget> BuildSectionHeader(const FText& Title, const FText& Description) const;

	TSharedPtr<IDetailsView> DetailsView;
	TStrongObjectPtr<UFactoryManagerSettings> Settings;
	TSharedPtr<SNotificationItem> RecordingProgressNotification;
	bool bRecordingProgressRefreshInFlight = false;
};
