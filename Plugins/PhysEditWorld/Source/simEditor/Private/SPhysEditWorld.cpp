#include "SPhysEditWorld.h"

#include "Editor.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/SViewport.h"
#include "Widgets/Layout/SBorder.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "UObject/UObjectIterator.h"
#include "Framework/Docking/TabManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "Input/InputRecorderComponent.h"
#include "Input/InputReplayerComponent.h"
#include "InputMappingContext.h"
#include "Misc/CoreDelegates.h"
#include "Misc/PackageName.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "Styling/AppStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SWrapBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
	FString CurrentMapName()
	{
		UWorld* World = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!IsValid(World) || World->bIsTearingDown) return {};
		const FString Path = World->GetOutermost()->GetName();
		return Path.StartsWith(TEXT("/Temp/")) ? FString() : FPackageName::GetShortName(Path);
	}
}

FString SPhysEditWorld::Folder() const
{
	return FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("RecordedInputs") / Scene);
}

void SPhysEditWorld::Refresh()
{
	Scene = CurrentMapName();
	Latest.Reset();
	if (Scene.IsEmpty())
	{
		Status = TEXT("Open a saved level with a playable character.");
		return;
	}
	// Match recorder names only. FreeFall and other tools share this directory.
	const FString Dir = Folder();
	TArray<FString> Files;
	IFileManager& FM = IFileManager::Get();
	FM.FindFiles(Files, *(Dir / (Scene + TEXT("_*.csv"))), true, false);
	FDateTime Newest = FDateTime::MinValue();
	for (const FString& File : Files)
	{
		FString Stamp = FPaths::GetBaseFilename(File).Mid(Scene.Len() + 1);
		if (Stamp.StartsWith(TEXT("take")))
		{
			FString Number, Rest;
			if (!Stamp.Mid(4).Split(TEXT("_"), &Number, &Rest) || !Number.IsNumeric()) continue;
			Stamp = Rest;
		}
		if (Stamp.Len() != 15 || Stamp[8] != '_' || !Stamp.Left(8).IsNumeric() || !Stamp.Right(6).IsNumeric()) continue;
		const FDateTime Time = FM.GetTimeStamp(*(Dir / File));
		if (Time > Newest)
		{
			Newest = Time;
			Latest = Dir / File;
		}
	}
	Status = Latest.IsEmpty() ? TEXT("Ready for your first recording.") : TEXT("Ready to record or replay.");
}

bool SPhysEditWorld::Ready() const
{
	return CanClose() && GEditor && !GEditor->IsPlaySessionInProgress() && !Scene.IsEmpty();
}

void SPhysEditWorld::Construct(const FArguments& Args)
{
	Refresh();
	FrameHandle = FCoreDelegates::OnEndFrame.AddSP(this, &SPhysEditWorld::Frame);
	ChildSlot
	[
		SNew(SScrollBox)
		+ SScrollBox::Slot().Padding(16)
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).Font(FAppStyle::GetFontStyle("HeadingExtraSmall"))
				.Text(FText::FromString(TEXT("Record and replay")))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 6, 0, 12)
			[
				SNew(STextBlock).AutoWrapText(true).Text_Lambda([this]()
				{
					return FText::FromString(TEXT("Current level  /  ") + (Scene.IsEmpty() ? FString(TEXT("Unsaved")) : Scene));
				})
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).AutoWrapText(true)
				.Text(FText::FromString(TEXT("Start in a Third Person level. Record opens a 60 Hz play session using the active input mappings. Your level and Blueprints stay unchanged.")))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 12)
			[
				SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
				+ SWrapBox::Slot()
				[
					SNew(SButton).ButtonStyle(FAppStyle::Get(), "PrimaryButton")
					.Text(FText::FromString(TEXT("Record")))
					.IsEnabled_Lambda([this](){ return Ready(); })
					.OnClicked(this, &SPhysEditWorld::Start, false)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(FText::FromString(TEXT("Stop and Save")))
					.IsEnabled_Lambda([this](){ return State == EState::Recording; })
					.OnClicked(this, &SPhysEditWorld::Save)
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(FText::FromString(TEXT("Replay Latest")))
					.IsEnabled_Lambda([this](){ return Ready() && !Latest.IsEmpty(); })
					.OnClicked(this, &SPhysEditWorld::Start, true)
				]
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).AutoWrapText(true)
				.Text(FText::FromString(TEXT("Click the play window. Move with WASD and jump with Space. Press T to save and return, or Esc to discard. During replay, leave movement controls untouched.")))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 14)
			[
				SNew(STextBlock).AutoWrapText(true).ColorAndOpacity(FLinearColor(0.40f, 0.80f, 1.f))
				.Text_Lambda([this](){
					if (CanClose() && GEditor && GEditor->IsPlaySessionInProgress())
						return FText::FromString(TEXT("End the active play session first."));
					return FText::FromString(Status);
				})
			]
			+ SVerticalBox::Slot().AutoHeight()
			[
				SNew(STextBlock).AutoWrapText(true).Text_Lambda([this](){
					return FText::FromString(Latest.IsEmpty() ? FString(TEXT("No saved recording for this level."))
						: TEXT("Latest  /  ") + FPaths::GetCleanFilename(Latest));
				})
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 10)
			[
				SNew(SWrapBox).UseAllottedSize(true).InnerSlotPadding(FVector2D(6, 6))
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(FText::FromString(TEXT("Open Recordings")))
					.IsEnabled_Lambda([this](){ return !Scene.IsEmpty(); })
					.OnClicked_Lambda([this](){
						const FString Dir = Folder();
						if (IFileManager::Get().MakeDirectory(*Dir, true)) FPlatformProcess::ExploreFolder(*Dir);
						else Status = TEXT("Cannot open ") + Dir;
						return FReply::Handled();
					})
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(FText::FromString(TEXT("Refresh")))
					.IsEnabled_Lambda([this](){ return CanClose(); })
					.OnClicked_Lambda([this](){ Refresh(); return FReply::Handled(); })
				]
				+ SWrapBox::Slot()
				[
					SNew(SButton).Text(FText::FromString(TEXT("Advanced Setup")))
					.IsEnabled_Lambda([this](){ return Ready(); })
					.OnClicked_Lambda([](){
						FGlobalTabmanager::Get()->TryInvokeTab(FTabId(TEXT("FactoryManager")));
						return FReply::Handled();
					})
				]
			]
		]
	];
}

SPhysEditWorld::~SPhysEditWorld()
{
	FCoreDelegates::OnEndFrame.Remove(FrameHandle);
}

FReply SPhysEditWorld::Start(bool bReplay)
{
	if (!Ready()) return FReply::Handled();
	if (Scene != CurrentMapName() || (bReplay && !FPaths::FileExists(Latest)))
	{
		Refresh();
		Status = TEXT("The level or take changed. Check the selection and try again.");
		return FReply::Handled();
	}
	bPreview = bReplay;
	State = EState::Starting;
	Status = TEXT("Opening play window...");
	RequestedAt = FPlatformTime::Seconds();
	FRequestPlaySessionParams Params;
	Params.EditorPlaySettings = DuplicateObject<ULevelEditorPlaySettings>(
		GetDefault<ULevelEditorPlaySettings>(), GetTransientPackage());
	Params.EditorPlaySettings->SetPlayNetMode(EPlayNetMode::PIE_Standalone);
	Params.EditorPlaySettings->SetPlayNumberOfClients(1);
	Params.EditorPlaySettings->SetRunUnderOneProcess(true);
	Params.bAllowOnlineSubsystem = false;
	GEditor->RequestPlaySession(Params);
	return FReply::Handled();
}

void SPhysEditWorld::Finish(const FString& Message)
{
	Status = Message;
	UE_LOG(LogTemp, Display, TEXT("PhysEditWorld: %s"), *Status);
	State = EState::Finishing;
	if (GEditor && GEditor->PlayWorld) GEditor->RequestEndPlayMap();
}

FReply SPhysEditWorld::Save()
{
	if (State == EState::Recording && Recorder.IsValid() && Recorder->IsRecording())
	{
		if (!Recorder->HasRecordedActions())
		{
			Status = TEXT("No actions yet. Move or jump before saving.");
			GEngine->AddOnScreenDebugMessage(-1, 3.f, FColor::Yellow, Status);
			return FReply::Handled();
		}
		Recorder->StopAndSave(Scene);
		if (!Recorder->LastSavedRecordingPath.IsEmpty())
		{
			Latest = Recorder->LastSavedRecordingPath;
			Finish(FString::Printf(TEXT("Saved %.2f s. Choose Replay Latest to preview."), Recorder->LastSavedRecordingDurationSeconds));
		}
		else Finish(TEXT("Save failed. Check write access to Saved/RecordedInputs."));
	}
	return FReply::Handled();
}

void SPhysEditWorld::Frame()
{
	if (!GEditor) return;
	if (State == EState::Idle)
	{
		if (!GEditor->IsPlaySessionInProgress() && Scene != CurrentMapName()) Refresh();
		return;
	}
	if (!GEditor->IsPlaySessionInProgress())
	{
		if (State != EState::Finishing)
			Status = State == EState::Starting ? TEXT("Play did not start. Check the Output Log.")
				: bPreview ? TEXT("Replay stopped.") : TEXT("Recording discarded. Previous files are unchanged.");
		State = EState::Idle;
		Recorder.Reset();
		Replayer.Reset();
		return;
	}
	UWorld* World = GEditor->PlayWorld;
	if (State == EState::Finishing || !IsValid(World) || World->bIsTearingDown || !World->HasBegunPlay()) return;
	APlayerController* PC = World->GetFirstPlayerController();
	ACharacter* Player = PC ? PC->GetCharacter() : nullptr;
	if (State == EState::Starting)
	{
		ULocalPlayer* Local = PC ? PC->GetLocalPlayer() : nullptr;
		auto* Input = Local ? Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
		TArray<FInputRecordingContextRegistration> Contexts;
		if (Input && Player && Cast<UEnhancedInputComponent>(PC->InputComponent))
		{
			for (TObjectIterator<UInputMappingContext> It; It; ++It)
			{
				int32 Priority = 0;
				if (!It->IsTemplate() && Input->HasMappingContext(*It, Priority))
				{
					auto& Entry = Contexts.AddDefaulted_GetRef();
					Entry.MappingContext = *It;
					Entry.ReplayPriority = Priority;
				}
			}
		}
		if (Contexts.IsEmpty())
		{
			if (FPlatformTime::Seconds() - RequestedAt > 15.0)
				Finish(TEXT("No playable character with Enhanced Input. Try the default Third Person map."));
			return;
		}
		if (Player->FindComponentByClass<UInputRecorderComponent>() || Player->FindComponentByClass<UInputReplayerComponent>())
		{
			Finish(TEXT("This character already has capture components. Use Advanced Setup or an unmodified map."));
			return;
		}
		// Scope fixed simulation steps to this preview, leaving the editor and project defaults alone.
		if (FWorldContext* Context = GEngine->GetWorldContextFromWorld(World))
		{
			Context->PIEFixedTickSeconds = 1.f / 60.f;
		}
		if (auto* View = World->GetGameViewport())
		{
			if (auto Widget = View->GetGameViewportWidget())
				FSlateApplication::Get().SetKeyboardFocus(Widget, EFocusCause::SetDirectly);
		}
		if (bPreview)
		{
			Replayer = NewObject<UInputReplayerComponent>(Player, NAME_None, RF_Transient);
			// Inject before the controller reads input. Otherwise movement trails by one step.
			Replayer->PrimaryComponentTick.TickGroup = TG_PrePhysics;
			Replayer->RegisterComponent();
			PC->AddTickPrerequisiteComponent(Replayer.Get());
			Replayer->bApplyLoadedMappingContextsOnReplay = false;
			if (!Replayer->LoadFromCSV(Latest) || !Replayer->HasLoadedReplayTerminalMarker())
			{
				Finish(TEXT("Invalid recording. Record a new take or restore the original CSV."));
				return;
			}
			Replayer->StartReplay();
			State = EState::Replaying;
			Status = TEXT("Replaying. Press Esc to stop.");
		}
		else
		{
			Recorder = NewObject<UInputRecorderComponent>(Player, NAME_None, RF_Transient);
			Recorder->RegisteredMappingContexts = MoveTemp(Contexts);
			Recorder->RegisterComponent();
			Recorder->StartRecording();
			if (!Recorder->IsRecording())
			{
				Finish(TEXT("No mapped input actions. Check the active Enhanced Input contexts."));
				return;
			}
			bSaveRequested = false;
			FInputKeyBinding SaveKey(FInputChord(EKeys::T), IE_Pressed);
			SaveKey.bConsumeInput = false;
			SaveKey.KeyDelegate.GetDelegateForManualSet().BindSPLambda(SharedThis(this), [this](){ bSaveRequested = true; });
			PC->InputComponent->KeyBindings.Add(MoveTemp(SaveKey));
			State = EState::Recording;
			Status = TEXT("Recording    |    T   Save    |    Esc   Discard");
		}
		UE_LOG(LogTemp, Display, TEXT("PhysEditWorld: %s"), *Status);
		if (auto* View = World->GetGameViewport())
		{
			View->AddViewportWidgetContent(
				SNew(SVerticalBox).Visibility(EVisibility::HitTestInvisible)
				+ SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(12)
				[
					SNew(SBorder).BorderImage(FAppStyle::GetBrush("ToolPanel.DarkGroupBorder")).Padding(FMargin(12, 6))
					[
						SNew(STextBlock).Text_Lambda([Weak = TWeakPtr<SPhysEditWorld>(SharedThis(this))]()
						{
							auto Panel = Weak.Pin();
							return Panel ? FText::FromString(Panel->Status) : FText::GetEmpty();
						})
					]
				]);
		}
		return;
	}
	if (!Player || (bPreview ? !Replayer.IsValid() || Replayer->GetOwner() != Player
		: !Recorder.IsValid() || Recorder->GetOwner() != Player))
	{
		Finish(TEXT("Player changed. Start a new take."));
		return;
	}
	if (State == EState::Recording && bSaveRequested)
	{
		bSaveRequested = false;
		Save();
	}
	if (State == EState::Replaying && !Replayer->bIsReplaying) Finish(TEXT("Replay complete."));
}
