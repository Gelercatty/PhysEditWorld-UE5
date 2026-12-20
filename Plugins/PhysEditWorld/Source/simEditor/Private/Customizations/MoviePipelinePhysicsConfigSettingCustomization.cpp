#include "Customizations/MoviePipelinePhysicsConfigSettingCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "DesktopPlatformModule.h"
#include "Framework/Application/SlateApplication.h"
#include "HAL/FileManager.h"
#include "IDesktopPlatform.h"
#include "MoviePipeline/MoviePipelinePhysicsConfigSetting.h"
#include "Physics/ManagedPhysicsConfigJson.h"
#include "PropertyHandle.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "MoviePipelinePhysicsConfigSettingCustomization"

TSharedRef<IDetailCustomization> FMoviePipelinePhysicsConfigSettingCustomization::MakeInstance()
{
	return MakeShared<FMoviePipelinePhysicsConfigSettingCustomization>();
}

void FMoviePipelinePhysicsConfigSettingCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	EnablePhysicsHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMoviePipelinePhysicsConfigSetting, bEnablePhysicsConfig));
	PhysicsJsonPathHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMoviePipelinePhysicsConfigSetting, PhysicsConfigJsonPath));

	IDetailCategoryBuilder& PhysicsCategory = DetailBuilder.EditCategory(TEXT("Physics"));
	if (EnablePhysicsHandle.IsValid())
	{
		PhysicsCategory.AddProperty(EnablePhysicsHandle);
	}

	if (PhysicsJsonPathHandle.IsValid())
	{
		PhysicsCategory.AddCustomRow(LOCTEXT("PhysicsJsonSearch", "Physics JSON"))
		.NameContent()
		[
			PhysicsJsonPathHandle->CreatePropertyNameWidget(LOCTEXT("PhysicsJsonLabel", "Physics JSON Path"))
		]
		.ValueContent()
		.MinDesiredWidth(400.0f)
		.MaxDesiredWidth(700.0f)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SNew(SHorizontalBox)
				+ SHorizontalBox::Slot()
				.FillWidth(1.0f)
				.Padding(0.0f, 0.0f, 4.0f, 0.0f)
				[
					SNew(SEditableTextBox)
					.IsEnabled_Lambda([Handle = EnablePhysicsHandle]()
					{
						bool bEnabled = false;
						return !Handle.IsValid() || Handle->GetValue(bEnabled) != FPropertyAccess::Success || bEnabled;
					})
					.Text_Lambda([Handle = PhysicsJsonPathHandle]()
					{
						FString Value;
						return Handle.IsValid() && Handle->GetValue(Value) == FPropertyAccess::Success
							? FText::FromString(Value)
							: FText::GetEmpty();
					})
					.OnTextChanged(this, &FMoviePipelinePhysicsConfigSettingCustomization::PreviewPathChanged)
					.OnTextCommitted(this, &FMoviePipelinePhysicsConfigSettingCustomization::HandlePathChanged)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.IsEnabled_Lambda([Handle = EnablePhysicsHandle]()
					{
						bool bEnabled = false;
						return !Handle.IsValid() || Handle->GetValue(bEnabled) != FPropertyAccess::Success || bEnabled;
					})
					.Text(LOCTEXT("BrowsePhysicsJson", "Browse..."))
					.OnClicked(this, &FMoviePipelinePhysicsConfigSettingCustomization::OnBrowseClicked)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(this, &FMoviePipelinePhysicsConfigSettingCustomization::GetValidationText)
				.Visibility(this, &FMoviePipelinePhysicsConfigSettingCustomization::GetValidationVisibility)
				.ColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.15f, 0.15f)))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
		];

		RefreshValidation();
	}
}

FReply FMoviePipelinePhysicsConfigSettingCustomization::OnBrowseClicked()
{
	if (!PhysicsJsonPathHandle.IsValid())
	{
		return FReply::Handled();
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		ValidationText = LOCTEXT("DesktopPlatformUnavailable", "Desktop platform service is unavailable.");
		return FReply::Handled();
	}

	const FString RootDirectory = FManagedPhysicsConfigJson::GetConfigRootDirectory();
	const void* ParentWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);

	TArray<FString> SelectedFiles;
	const bool bSelected = DesktopPlatform->OpenFileDialog(
		ParentWindowHandle,
		LOCTEXT("ChoosePhysicsJson", "Choose Physics Config JSON").ToString(),
		RootDirectory,
		TEXT(""),
		TEXT("JSON Files (*.json)|*.json"),
		EFileDialogFlags::None,
		SelectedFiles);

	if (!bSelected || SelectedFiles.Num() == 0)
	{
		return FReply::Handled();
	}

	FString RelativePath;
	if (!TryConvertAbsolutePathToRelative(SelectedFiles[0], RelativePath))
	{
		ValidationText = FText::Format(
			LOCTEXT("OutsidePhysicsRoot", "Selected file must be inside {0}."),
			FText::FromString(RootDirectory));
		return FReply::Handled();
	}

	PhysicsJsonPathHandle->SetValue(RelativePath);
	RefreshValidation();
	return FReply::Handled();
}

void FMoviePipelinePhysicsConfigSettingCustomization::PreviewPathChanged(const FText& NewText)
{
	RefreshValidationForPath(NewText.ToString());
}

void FMoviePipelinePhysicsConfigSettingCustomization::HandlePathChanged(const FText& NewText, ETextCommit::Type CommitType)
{
	if (!PhysicsJsonPathHandle.IsValid())
	{
		return;
	}

	PhysicsJsonPathHandle->SetValue(FManagedPhysicsConfigJson::NormalizeRelativePath(NewText.ToString()));
	RefreshValidation();
}

void FMoviePipelinePhysicsConfigSettingCustomization::RefreshValidation()
{
	if (!PhysicsJsonPathHandle.IsValid())
	{
		ValidationText = FText::GetEmpty();
		return;
	}

	FString PathValue;
	if (PhysicsJsonPathHandle->GetValue(PathValue) != FPropertyAccess::Success)
	{
		ValidationText = FText::GetEmpty();
		return;
	}

	RefreshValidationForPath(PathValue);
}

void FMoviePipelinePhysicsConfigSettingCustomization::RefreshValidationForPath(const FString& PathValue)
{
	bool bEnabled = false;
	if (EnablePhysicsHandle.IsValid() && EnablePhysicsHandle->GetValue(bEnabled) == FPropertyAccess::Success && !bEnabled)
	{
		ValidationText = FText::GetEmpty();
		return;
	}

	FString ErrorMessage;
	if (IsValidPhysicsJsonPath(PathValue, &ErrorMessage))
	{
		ValidationText = FText::FromString(FString::Printf(TEXT("Resolved: %s"), *FManagedPhysicsConfigJson::ResolveConfigPath(PathValue)));
	}
	else
	{
		ValidationText = FText::FromString(ErrorMessage);
	}
}

FText FMoviePipelinePhysicsConfigSettingCustomization::GetValidationText() const
{
	return ValidationText;
}

EVisibility FMoviePipelinePhysicsConfigSettingCustomization::GetValidationVisibility() const
{
	return ValidationText.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
}

bool FMoviePipelinePhysicsConfigSettingCustomization::TryConvertAbsolutePathToRelative(const FString& AbsolutePath, FString& OutRelativePath) const
{
	FString RootDirectory = FManagedPhysicsConfigJson::GetConfigRootDirectory();
	FString NormalizedAbsolute = FPaths::ConvertRelativePathToFull(AbsolutePath);
	FPaths::NormalizeFilename(NormalizedAbsolute);

	const FString RootWithSlash = RootDirectory / TEXT("");
	if (!NormalizedAbsolute.StartsWith(RootWithSlash))
	{
		return false;
	}

	FString RelativePath = NormalizedAbsolute;
	if (!FPaths::MakePathRelativeTo(RelativePath, *RootDirectory))
	{
		return false;
	}

	FPaths::NormalizeFilename(RelativePath);
	OutRelativePath = RelativePath;
	return true;
}

bool FMoviePipelinePhysicsConfigSettingCustomization::IsValidPhysicsJsonPath(const FString& InPath, FString* OutErrorMessage) const
{
	const FString RelativePath = FManagedPhysicsConfigJson::NormalizeRelativePath(InPath);
	if (RelativePath.IsEmpty())
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Physics config path is required.");
		}
		return false;
	}

	const FString RootDirectory = FManagedPhysicsConfigJson::GetConfigRootDirectory();
	const FString FullPath = FManagedPhysicsConfigJson::ResolveConfigPath(RelativePath);
	FString RelativeCheck = FullPath;
	if (!FPaths::MakePathRelativeTo(RelativeCheck, *RootDirectory) || RelativeCheck.StartsWith(TEXT("..")))
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Physics config path must stay inside Saved/PhysicalConfigs.");
		}
		return false;
	}

	if (!IFileManager::Get().FileExists(*FullPath))
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = FString::Printf(TEXT("File does not exist: %s"), *FullPath);
		}
		return false;
	}

	return true;
}

#undef LOCTEXT_NAMESPACE
