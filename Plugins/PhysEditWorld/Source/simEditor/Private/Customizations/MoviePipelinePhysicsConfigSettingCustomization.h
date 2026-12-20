#pragma once

#include "CoreMinimal.h"
#include "IDetailCustomization.h"

class IPropertyHandle;

class FMoviePipelinePhysicsConfigSettingCustomization : public IDetailCustomization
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
	bool TryConvertAbsolutePathToRelative(const FString& AbsolutePath, FString& OutRelativePath) const;
	bool IsValidPhysicsJsonPath(const FString& InPath, FString* OutErrorMessage = nullptr) const;

private:
	TSharedPtr<IPropertyHandle> EnablePhysicsHandle;
	TSharedPtr<IPropertyHandle> PhysicsJsonPathHandle;
	FText ValidationText;
};
