#include "Customizations/ReplayEntryCustomization.h"

#include "DesktopPlatformModule.h"
#include "Paths/FactoryPathUtils.h"
#include "IDetailChildrenBuilder.h"
#include "DetailWidgetRow.h"
#include "IDesktopPlatform.h"
#include "PropertyHandle.h"
#include "PropertyCustomizationHelpers.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/Application/SlateApplication.h"
#include "Styling/AppStyle.h"

#define LOCTEXT_NAMESPACE "ReplayEntryCustomization"

TSharedRef<IPropertyTypeCustomization> FReplayEntryCustomization::MakeInstance()
{
	return MakeShared<FReplayEntryCustomization>();
}

void FReplayEntryCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> StructPropertyHandle,
	FDetailWidgetRow& HeaderRow,
	IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	HeaderRow
	.NameContent()
	[
		StructPropertyHandle->CreatePropertyNameWidget()
	]
	.ValueContent()
	.MinDesiredWidth(250.0f)
	[
		StructPropertyHandle->CreatePropertyValueWidget()
	];
}

void FReplayEntryCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> StructPropertyHandle,
	IDetailChildrenBuilder& StructBuilder,
	IPropertyTypeCustomizationUtils& StructCustomizationUtils)
{
	CSVPathHandle = StructPropertyHandle->GetChildHandle(TEXT("CSVPath"));
	TSharedPtr<IPropertyHandle> PhysicsSettingsHandle = StructPropertyHandle->GetChildHandle(TEXT("PhysicsSettings"));

	if (CSVPathHandle.IsValid())
	{
		StructBuilder.AddCustomRow(LOCTEXT("CSVPathSearch", "CSV Path"))
		.NameContent()
		[
			CSVPathHandle->CreatePropertyNameWidget(LOCTEXT("CSVPathLabel", "CSV Path"))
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
					.Text_Lambda([Handle = CSVPathHandle]()
					{
						FString Value;
						return Handle.IsValid() && Handle->GetValue(Value) == FPropertyAccess::Success
							? FText::FromString(Value)
							: FText::GetEmpty();
					})
					.OnTextCommitted_Lambda([this](const FText& NewText, ETextCommit::Type)
					{
						HandlePathChanged(NewText);
					})
					.OnTextChanged_Lambda([this](const FText& NewText)
					{
						PreviewPathChanged(NewText);
					})
				]
				+ SHorizontalBox::Slot()
				.AutoWidth()
				[
					SNew(SButton)
					.Text(LOCTEXT("BrowseCsv", "Browse..."))
					.OnClicked(this, &FReplayEntryCustomization::OnBrowseClicked)
				]
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 0.0f)
			[
				SNew(STextBlock)
				.Text(this, &FReplayEntryCustomization::GetValidationText)
				.Visibility(this, &FReplayEntryCustomization::GetValidationVisibility)
				.ColorAndOpacity(FSlateColor(FLinearColor(0.8f, 0.15f, 0.15f)))
				.Font(FAppStyle::GetFontStyle("SmallFont"))
			]
		];

		RefreshValidation();
	}

	if (PhysicsSettingsHandle.IsValid())
	{
		StructBuilder.AddProperty(PhysicsSettingsHandle.ToSharedRef());
	}

}

FReply FReplayEntryCustomization::OnBrowseClicked()
{
	if (!CSVPathHandle.IsValid())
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

	CSVPathHandle->SetValue(RelativePath);
	RefreshValidation();
	return FReply::Handled();
}

void FReplayEntryCustomization::PreviewPathChanged(const FText& NewText)
{
	RefreshValidationForPath(NewText.ToString());
}

void FReplayEntryCustomization::HandlePathChanged(const FText& NewText)
{
	if (!CSVPathHandle.IsValid())
	{
		return;
	}

	CSVPathHandle->SetValue(FFactoryPathUtils::NormalizeReplayCsvPath(NewText.ToString()));
	RefreshValidation();
}

void FReplayEntryCustomization::RefreshValidation()
{
	if (!CSVPathHandle.IsValid())
	{
		ValidationText = FText::GetEmpty();
		return;
	}

	FString PathValue;
	if (CSVPathHandle->GetValue(PathValue) != FPropertyAccess::Success)
	{
		ValidationText = FText::GetEmpty();
		return;
	}

	RefreshValidationForPath(PathValue);
}

void FReplayEntryCustomization::RefreshValidationForPath(const FString& PathValue)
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

FText FReplayEntryCustomization::GetValidationText() const
{
	return ValidationText;
}

EVisibility FReplayEntryCustomization::GetValidationVisibility() const
{
	return ValidationText.IsEmpty() ? EVisibility::Collapsed : EVisibility::Visible;
}

FString FReplayEntryCustomization::GetRecordedInputsRoot() const
{
	return FFactoryPathUtils::GetRecordedInputsRootDirectory();
}

bool FReplayEntryCustomization::TryConvertAbsolutePathToRelative(const FString& AbsolutePath, FString& OutRelativePath) const
{
	return FFactoryPathUtils::TryConvertAbsolutePathToRelativeUnderRoot(AbsolutePath, GetRecordedInputsRoot(), OutRelativePath);
}

bool FReplayEntryCustomization::IsValidReplayCsvPath(const FString& InPath, FString* OutErrorMessage) const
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
