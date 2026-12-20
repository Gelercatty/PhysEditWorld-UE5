#pragma once

#include "FreeFall/FactoryFreeFallGeneratorSettings.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/SCompoundWidget.h"

class IDetailsView;
class SWidget;
class UArrowComponent;
class ULineBatchComponent;
class UWorld;
class AActor;
struct FPropertyChangedEvent;

class SFactoryFreeFallGeneratorPanel : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SFactoryFreeFallGeneratorPanel) {}
	SLATE_END_ARGS()

	~SFactoryFreeFallGeneratorPanel();
	void Construct(const FArguments& InArgs);

private:
	FReply OnRefreshClicked();
	FReply OnPreviewClicked();
	FReply OnClearPreviewClicked();
	FReply OnGenerateClicked();

	void RefreshFromWorld();
	bool BuildSamples(TArray<FTransform>& OutTransforms, bool bUpdateDetails = true);
	void UpdatePreviewFromSettings(bool bUpdateDetails = false);
	void DrawPreview(const TArray<FTransform>& InTransforms);
	void ClearPreview();
	ULineBatchComponent* EnsurePreviewLineBatch(UWorld* World);
	FVector ResolvePreviewCenterLocation() const;
	void SyncSettingsFromPreviewActor();
	void OnSettingsPropertyChanged(UObject* Object, FPropertyChangedEvent& Event);
	void Notify(const FString& Message, bool bSuccess) const;

	TSharedPtr<IDetailsView> DetailsView;
	TStrongObjectPtr<UFactoryFreeFallGeneratorSettings> Settings;
	TArray<FTransform> LastPreviewTransforms;
	TWeakObjectPtr<AActor> PreviewActor;
	TWeakObjectPtr<UArrowComponent> PreviewHandleComponent;
	TWeakObjectPtr<ULineBatchComponent> PreviewLineBatch;
	FDelegateHandle SettingsPropertyChangedHandle;
	bool bSyncingPreviewActorTransform = false;
};
