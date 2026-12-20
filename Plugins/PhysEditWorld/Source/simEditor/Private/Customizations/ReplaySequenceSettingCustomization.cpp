#include "Customizations/ReplaySequenceSettingCustomization.h"

#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "DesktopPlatformModule.h"
#include "IDesktopPlatform.h"
#include "MoviePipeline/MoviePipelineReplaySequenceSetting.h"
#include "Paths/FactoryPathUtils.h"
#include "PropertyHandle.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "ReplaySequenceSettingCustomization"

TSharedRef<IDetailCustomization> FReplaySequenceSettingCustomization::MakeInstance()
{
	return MakeShared<FReplaySequenceSettingCustomization>();
}

void FReplaySequenceSettingCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	ReplayCsvPathHandle = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UMoviePipelineReplaySequenceSetting, ReplayCsvPath));

	IDetailCategoryBuilder& ReplayCategory = DetailBuilder.EditCategory(TEXT("Replay"));
	if (ReplayCsvPathHandle.IsValid())
	{
		ReplayCategory.AddCustomRow(LOCTEXT("ReplayCsvSearch", "Replay CSV"))
		.NameContent()
		[
			ReplayCsvPathHandle->CreatePropertyNameWidget(LOCTEXT("ReplayCsvLabel", "Replay CSV Path"))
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
					.Text_Lambda([Handle = ReplayCsvPathHandle]()
					{
						FString Value;
						return Handle.IsValid() && Handle->GetValue(Value) == FPropertyAccess::Success
							? FText::FromString(Value)
							: FText::GetEmpty();
					})
					.OnTextChanged(this, &FReplaySequenceSettingCustomization::PreviewPathChanged)
					.OnTextCommitted(this, &FReplaySequenceSettingCustomization::HandlePathChanged)
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("BrowseReplayCsv", "Browse..."))
					.OnClicked(this, &FReplaySequenceSettingCustomization::OnBrowseClicked)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(this, &FReplaySequenceSettingCustomization::GetValidationText)
				.Visibility(this, &FReplaySequenceSettingCustomization::GetValidationVisibility)
				.ColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.15f, 0.15f)))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
		];

		RefreshValidation();
	}
}

FReply FReplaySequenceSettingCustomization::OnBrowseClicked()
{
	if (!ReplayCsvPathHandle.IsValid())
	{
		return FReply::Handled();
	}

	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		ValidationText = LOCTEXT("DesktopPlatformUnavailable", "Desktop platform service is unavailable.");
		return FReply::Handled();
	}

	const FString RootDirectory = GetRecordedInputsRoot();
	const void* ParentWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);

	TArray<FString> SelectedFiles;
	const bool bSelected = DesktopPlatform->OpenFileDialog(
		ParentWindowHandle,
		LOCTEXT("ChooseReplayCsv", "Choose Replay CSV").ToString(),
		RootDirectory,
		TEXT(""),
		TEXT("CSV Files (*.csv)|*.csv"),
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
			LOCTEXT("OutsideRecordedInputs", "Selected file must be inside {0}."),
			FText::FromString(RootDirectory));
		return FReply::Handled();
	}

	ReplayCsvPathHandle->SetValue(RelativePath);
	RefreshValidation();
	return FReply::Handled();
}

void FReplaySequenceSettingCustomization::PreviewPathChanged(const FText& NewText)
{
	RefreshValidationForPath(NewText.ToString());
}

void FReplaySequenceSettingCustomization::HandlePathChanged(const FText& NewText, ETextCommit::Type CommitType)
{
	if (!ReplayCsvPathHandle.IsValid())
	{
		return;
	}

	ReplayCsvPathHandle->SetValue(FFactoryPathUtils::NormalizeReplayCsvPath(NewText.ToString()));
	RefreshValidation();
}

void FReplaySequenceSettingCustomization::RefreshValidation()
{
	if (!ReplayCsvPathHandle.IsValid())
	{
		ValidationText = FText::GetEmpty();
		return;
	}

	FString PathValue;
	if (ReplayCsvPathHandle->GetValue(PathValue) != FPropertyAccess::Success)
	{
		ValidationText = FText::GetEmpty();
		return;
	}

	RefreshValidationForPath(PathValue);
}

void FReplaySequenceSettingCustomization::RefreshValidationForPath(const FString& PathValue)
{
	const FString NormalizedInput = FFactoryPathUtils::NormalizeReplayCsvPath(PathValue);
	FString ErrorMessage;
	if (IsValidReplayCsvPath(NormalizedInput, &ErrorMessage))
	{
		ValidationText = FText::FromString(FString::Printf(TEXT("Resolved: %s"), *FFactoryPathUtils::ResolveReplayCsvPath(NormalizedInput)));
	}
	else
	{
		ValidationText = FText::FromString(ErrorMessage);
	}
}

FText FReplaySequenceSettingCustomization::GetValidationText() const
{
	return ValidationText;
}

EVisibility FReplaySequenceSettingCustomization::GetValidationVisibility() const
{
	return ValidationText.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
}

FString FReplaySequenceSettingCustomization::GetRecordedInputsRoot() const
{
	return FFactoryPathUtils::GetRecordedInputsRootDirectory();
}

bool FReplaySequenceSettingCustomization::TryConvertAbsolutePathToRelative(const FString& AbsolutePath, FString& OutRelativePath) const
{
	return FFactoryPathUtils::TryConvertAbsolutePathToRelativeUnderRoot(AbsolutePath, GetRecordedInputsRoot(), OutRelativePath);
}

bool FReplaySequenceSettingCustomization::IsValidReplayCsvPath(const FString& InPath, FString* OutErrorMessage) const
{
	const FString TrimmedPath = FFactoryPathUtils::NormalizeReplayCsvPath(InPath);
	if (TrimmedPath.IsEmpty())
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("CSV path is required.");
		}
		return false;
	}

	FString RelativePath = TrimmedPath;
	if (!FPaths::IsRelative(RelativePath))
	{
		FString ConvertedRelativePath;
		if (!TryConvertAbsolutePathToRelative(RelativePath, ConvertedRelativePath))
		{
			if (OutErrorMessage)
			{
				*OutErrorMessage = TEXT("Use a path relative to Saved/RecordedInputs, or choose a file inside that folder.");
			}
			return false;
		}

		RelativePath = ConvertedRelativePath;
	}

	if (!RelativePath.EndsWith(TEXT(".csv"), ESearchCase::IgnoreCase))
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("Replay file must be a .csv file.");
		}
		return false;
	}

	FString FullPath;
	if (!FFactoryPathUtils::IsRelativePathInsideRoot(RelativePath, GetRecordedInputsRoot(), TEXT(".csv"), &FullPath))
	{
		if (OutErrorMessage)
		{
			*OutErrorMessage = TEXT("CSV path must stay inside Saved/RecordedInputs.");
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
