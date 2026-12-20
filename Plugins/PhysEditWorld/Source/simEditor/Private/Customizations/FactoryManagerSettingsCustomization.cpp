#include "Customizations/FactoryManagerSettingsCustomization.h"

#include "DesktopPlatformModule.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "FactoryManager/FactoryManagerSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IDesktopPlatform.h"
#include "Misc/Paths.h"
#include "Paths/FactoryPathUtils.h"
#include "PropertyHandle.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "FactoryManagerSettingsCustomization"

namespace
{
	void ShowReplayQueueNotification(const FString& Message, const bool bSuccess)
	{
		FNotificationInfo Info(FText::FromString(Message));
		Info.ExpireDuration = 5.0f;
		Info.bFireAndForget = true;
		const TSharedPtr<SNotificationItem> Item = FSlateNotificationManager::Get().AddNotification(Info);
		if (Item.IsValid())
		{
			Item->SetCompletionState(
				bSuccess ? SNotificationItem::CS_Success : SNotificationItem::CS_Fail);
		}
	}
}

TSharedRef<IDetailCustomization> FFactoryManagerSettingsCustomization::MakeInstance()
{
	return MakeShared<FFactoryManagerSettingsCustomization>();
}

void FFactoryManagerSettingsCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	DetailBuilder.EditCategory(TEXT("Workflow")).SetSortOrder(0);
	DetailBuilder.EditCategory(TEXT("Character")).SetSortOrder(10);
	DetailBuilder.EditCategory(TEXT("Input Recording")).SetSortOrder(20);
	IDetailCategoryBuilder& ReplayCategory = DetailBuilder.EditCategory(TEXT("Replay"));
	ReplayCategory.SetSortOrder(30);
	DetailBuilder.EditCategory(TEXT("Render")).SetSortOrder(40);
	DetailBuilder.EditCategory(TEXT("Physics")).SetSortOrder(50);
	DetailBuilder.EditCategory(TEXT("Scene Bindings")).SetSortOrder(60);
	DetailBuilder.EditCategory(TEXT("Camera Config")).SetSortOrder(70);
	DetailBuilder.EditCategory(TEXT("Physics Export")).SetSortOrder(80);
	DetailBuilder.EditCategory(TEXT("Monitor Camera")).SetSortOrder(90);

	const TSharedRef<IPropertyHandle> ReplayQueueHandle = DetailBuilder.GetProperty(
		GET_MEMBER_NAME_CHECKED(UFactoryManagerSettings, ReplayQueue));
	ReplayCategory.AddCustomRow(LOCTEXT("AddReplayCsvFilesSearch", "Add Replay CSV Files"))
	.WholeRowContent()
	[
		SNew(SHorizontalBox)
		+ SHorizontalBox::Slot()
		.FillWidth(1.0f)
		.VAlign(VAlign_Center)
		.Padding(0.0f, 0.0f, 8.0f, 0.0f)
		[
			SNew(STextBlock)
			.Text(LOCTEXT(
				"AddReplayCsvFilesHint",
				"Select multiple replay CSV files at once. Existing queue entries are skipped."))
			.AutoWrapText(true)
		]
		+ SHorizontalBox::Slot()
		.AutoWidth()
		.VAlign(VAlign_Center)
		[
			SNew(SButton)
			.Text(LOCTEXT("AddReplayCsvFiles", "Add CSV Files..."))
			.ToolTipText(LOCTEXT(
				"AddReplayCsvFilesTooltip",
				"Choose one or more CSV files under Saved/RecordedInputs and append them to Replay Queue."))
			.OnClicked(this, &FFactoryManagerSettingsCustomization::OnAddReplayCsvFiles, ReplayQueueHandle)
		]
	];

	// Adding it explicitly keeps the bulk-import row immediately above the
	// standard array editor, including its existing per-entry controls.
	ReplayCategory.AddProperty(ReplayQueueHandle);
}

FReply FFactoryManagerSettingsCustomization::OnAddReplayCsvFiles(
	TSharedRef<IPropertyHandle> ReplayQueueHandle)
{
	IDesktopPlatform* DesktopPlatform = FDesktopPlatformModule::Get();
	if (!DesktopPlatform)
	{
		ShowReplayQueueNotification(TEXT("Desktop platform service is unavailable."), false);
		return FReply::Handled();
	}

	const TSharedPtr<IPropertyHandleArray> ReplayQueueArray = ReplayQueueHandle->AsArray();
	if (!ReplayQueueArray.IsValid())
	{
		ShowReplayQueueNotification(TEXT("Replay Queue is unavailable."), false);
		return FReply::Handled();
	}

	const FString RecordedInputsRoot = FFactoryPathUtils::GetRecordedInputsRootDirectory();
	const void* ParentWindowHandle = FSlateApplication::Get().FindBestParentWindowHandleForDialogs(nullptr);
	TArray<FString> SelectedFiles;
	const bool bSelected = DesktopPlatform->OpenFileDialog(
		ParentWindowHandle,
		LOCTEXT("ChooseReplayCsvFiles", "Choose Replay CSV Files").ToString(),
		RecordedInputsRoot,
		TEXT(""),
		TEXT("CSV Files (*.csv)|*.csv"),
		EFileDialogFlags::Multiple,
		SelectedFiles);
	if (!bSelected || SelectedFiles.IsEmpty())
	{
		return FReply::Handled();
	}

	TSet<FString> ExistingPathKeys;
	uint32 ExistingCount = 0;
	if (ReplayQueueArray->GetNumElements(ExistingCount) == FPropertyAccess::Success)
	{
		for (uint32 Index = 0; Index < ExistingCount; ++Index)
		{
			const TSharedRef<IPropertyHandle> EntryHandle = ReplayQueueArray->GetElement(Index);
			const TSharedPtr<IPropertyHandle> CSVPathHandle = EntryHandle->GetChildHandle(
				GET_MEMBER_NAME_CHECKED(FReplayEntry, CSVPath));
			FString ExistingPath;
			if (CSVPathHandle.IsValid()
				&& CSVPathHandle->GetValue(ExistingPath) == FPropertyAccess::Success)
			{
				ExistingPathKeys.Add(
					FFactoryPathUtils::NormalizeReplayCsvPath(ExistingPath).ToLower());
			}
		}
	}

	SelectedFiles.Sort();
	TArray<FString> RelativePathsToAdd;
	int32 DuplicateCount = 0;
	int32 InvalidCount = 0;
	for (const FString& SelectedFile : SelectedFiles)
	{
		FString RelativePath;
		if (!FFactoryPathUtils::TryConvertAbsolutePathToRelativeUnderRoot(
			SelectedFile,
			RecordedInputsRoot,
			RelativePath))
		{
			++InvalidCount;
			continue;
		}

		RelativePath = FFactoryPathUtils::NormalizeReplayCsvPath(RelativePath);
		FString ResolvedPath;
		if (!RelativePath.EndsWith(TEXT(".csv"), ESearchCase::IgnoreCase)
			|| !FFactoryPathUtils::IsRelativePathInsideRoot(
				RelativePath,
				RecordedInputsRoot,
				TEXT(".csv"),
				&ResolvedPath)
			|| !IFileManager::Get().FileExists(*ResolvedPath))
		{
			++InvalidCount;
			continue;
		}

		const FString PathKey = RelativePath.ToLower();
		if (ExistingPathKeys.Contains(PathKey))
		{
			++DuplicateCount;
			continue;
		}

		ExistingPathKeys.Add(PathKey);
		RelativePathsToAdd.Add(RelativePath);
	}

	int32 AddedCount = 0;
	if (!RelativePathsToAdd.IsEmpty())
	{
		const FScopedTransaction Transaction(LOCTEXT(
			"AddReplayCsvFilesTransaction",
			"Add Replay CSV Files"));
		for (const FString& RelativePath : RelativePathsToAdd)
		{
			if (ReplayQueueArray->AddItem() != FPropertyAccess::Success)
			{
				++InvalidCount;
				continue;
			}

			uint32 NewCount = 0;
			if (ReplayQueueArray->GetNumElements(NewCount) != FPropertyAccess::Success
				|| NewCount == 0)
			{
				++InvalidCount;
				continue;
			}

			const TSharedRef<IPropertyHandle> EntryHandle = ReplayQueueArray->GetElement(NewCount - 1);
			const TSharedPtr<IPropertyHandle> CSVPathHandle = EntryHandle->GetChildHandle(
				GET_MEMBER_NAME_CHECKED(FReplayEntry, CSVPath));
			if (!CSVPathHandle.IsValid()
				|| CSVPathHandle->SetValue(RelativePath) != FPropertyAccess::Success)
			{
				ReplayQueueArray->DeleteItem(NewCount - 1);
				++InvalidCount;
				continue;
			}

			++AddedCount;
		}
		ReplayQueueHandle->NotifyFinishedChangingProperties();
	}

	ShowReplayQueueNotification(
		FString::Printf(
			TEXT("Added %d replay CSV file(s). Skipped %d duplicate(s) and %d invalid/outside file(s)."),
			AddedCount,
			DuplicateCount,
			InvalidCount),
		AddedCount > 0);
	return FReply::Handled();
}

#undef LOCTEXT_NAMESPACE
