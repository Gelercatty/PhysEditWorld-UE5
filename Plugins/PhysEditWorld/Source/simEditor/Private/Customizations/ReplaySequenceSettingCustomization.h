#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

class IDetailLayoutBuilder;
class IPropertyHandle;

class FReplaySequenceSettingCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	virtual void CustomizeDetails(IDetailLayoutBuilder& DetailBuilder) override;

private:
	FReply OnBrowseClicked();
	void PreviewPathChanged(const FText& NewText);
	void HandlePathChanged(const FText& NewText, ETextCommit::Type CommitType);
	void RefreshValidation();
	void RefreshValidationForPath(const FString& PathValue);
	FText GetValidationText() const;
	EVisibility GetValidationVisibility() const;
	FString GetRecordedInputsRoot() const;
	bool TryConvertAbsolutePathToRelative(const FString& AbsolutePath, FString& OutRelativePath) const;
	bool IsValidReplayCsvPath(const FString& InPath, FString* OutErrorMessage = nullptr) const;

	TSharedPtr<IPropertyHandle> ReplayCsvPathHandle;
	FText ValidationText;
};
