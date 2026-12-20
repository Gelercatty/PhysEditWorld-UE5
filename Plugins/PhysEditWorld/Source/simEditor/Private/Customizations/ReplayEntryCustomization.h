#pragma once

#include "CoreMinimal.h"
#include "IPropertyTypeCustomization.h"

class IDetailChildrenBuilder;
class IPropertyHandle;
class STextBlock;

class FReplayEntryCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance();

	virtual void CustomizeHeader(
		TSharedRef<IPropertyHandle> StructPropertyHandle,
		FDetailWidgetRow& HeaderRow,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

	virtual void CustomizeChildren(
		TSharedRef<IPropertyHandle> StructPropertyHandle,
		IDetailChildrenBuilder& StructBuilder,
		IPropertyTypeCustomizationUtils& StructCustomizationUtils) override;

private:
	FReply OnBrowseClicked();
	void PreviewPathChanged(const FText& NewText);
	void HandlePathChanged(const FText& NewText);
	void RefreshValidation();
	void RefreshValidationForPath(const FString& PathValue);
	FText GetValidationText() const;
	EVisibility GetValidationVisibility() const;
	FString GetRecordedInputsRoot() const;
	bool TryConvertAbsolutePathToRelative(const FString& AbsolutePath, FString& OutRelativePath) const;
	bool IsValidReplayCsvPath(const FString& InPath, FString* OutErrorMessage = nullptr) const;

	TSharedPtr<IPropertyHandle> CSVPathHandle;
	FText ValidationText;
};
