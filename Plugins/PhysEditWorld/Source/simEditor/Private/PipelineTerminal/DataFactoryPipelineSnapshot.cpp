#include "PipelineTerminal/DataFactoryPipelineSnapshot.h"

#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformFileManager.h"
#include "Math/UnrealMathUtility.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MoviePipelineQueue.h"
#include "MoviePipelineQueueSubsystem.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Containers/StringView.h"

namespace
{
	static FString NormalizeKeySlashes(FString S)
	{
		S.ReplaceInline(TEXT("\\"), TEXT("/"));
		return S;
	}

	static TSet<FString> LoadCompletedKeys(const FString& StatePath)
	{
		TSet<FString> Out;
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *StatePath))
		{
			return Out;
		}

		TSharedPtr<FJsonValue> RootVal;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, RootVal) || !RootVal.IsValid())
		{
			return Out;
		}

		const TSharedPtr<FJsonObject> Root = RootVal->AsObject();
		if (!Root.IsValid())
		{
			return Out;
		}

		const TArray<TSharedPtr<FJsonValue>>* Arr = nullptr;
		if (!Root->TryGetArrayField(FStringView(TEXT("completed_output_keys")), Arr) || !Arr)
		{
			return Out;
		}

		for (const TSharedPtr<FJsonValue>& V : *Arr)
		{
			if (!V.IsValid() || V->Type != EJson::String)
			{
				continue;
			}
			Out.Add(NormalizeKeySlashes(V->AsString()));
		}
		return Out;
	}

	static bool HasRenderOutputUnder(const FString& Dir)
	{
		TArray<FString> Files;
		IFileManager::Get().FindFilesRecursive(Files, *Dir, TEXT("*.mp4"), true, false, true);
		for (const FString& File : Files)
		{
			if (FPaths::GetCleanFilename(File).Equals(TEXT("video.mp4"), ESearchCase::IgnoreCase))
			{
				return true;
			}
		}
		return false;
	}

	static int64 DirSizeBytesCapped(const FString& Dir)
	{
		int32 Count = 0;
		int64 Total = 0;
		const int64 Cap = int64(8) * 1024 * 1024 * 1024;

		struct FSizeVisitor final : IPlatformFile::FDirectoryVisitor
		{
			int32* CountPtr = nullptr;
			int64* TotalPtr = nullptr;
			int64 CapBytes = 0;
			virtual bool Visit(const TCHAR* FilenameOrDirectory, bool bIsDirectory) override
			{
				if (bIsDirectory)
				{
					return true;
				}
				if (++(*CountPtr) > 12000)
				{
					return false;
				}
				const int64 Sz = IFileManager::Get().FileSize(FilenameOrDirectory);
				if (Sz != INDEX_NONE)
				{
					*TotalPtr += Sz;
				}
				return *TotalPtr < CapBytes;
			}
		} Visitor;
		Visitor.CountPtr = &Count;
		Visitor.TotalPtr = &Total;
		Visitor.CapBytes = Cap;
		IFileManager::Get().IterateDirectoryRecursively(*Dir, Visitor);
		return FMath::Min(Total, Cap);
	}

	static FString FormatSizeHuman(int64 Bytes)
	{
		if (Bytes <= 0)
		{
			return TEXT("—");
		}
		const double B = static_cast<double>(Bytes);
		if (B >= 1024.0 * 1024.0 * 1024.0 * 1024.0)
		{
			return FString::Printf(TEXT("%.2f TB"), B / (1024.0 * 1024.0 * 1024.0 * 1024.0));
		}
		if (B >= 1024.0 * 1024.0 * 1024.0)
		{
			return FString::Printf(TEXT("%.2f GB"), B / (1024.0 * 1024.0 * 1024.0));
		}
		if (B >= 1024.0 * 1024.0)
		{
			return FString::Printf(TEXT("%.2f MB"), B / (1024.0 * 1024.0));
		}
		if (B >= 1024.0)
		{
			return FString::Printf(TEXT("%.2f KB"), B / 1024.0);
		}
		return FString::Printf(TEXT("%lld B"), static_cast<long long>(Bytes));
	}

	static FString PhaseToZh(const FString& Phase)
	{
		if (Phase == TEXT("extracted"))
		{
			return TEXT("已提取并清理");
		}
		if (Phase == TEXT("rendered"))
		{
			return TEXT("已渲染待提取");
		}
		if (Phase == TEXT("rendering"))
		{
			return TEXT("正在渲染");
		}
		if (Phase == TEXT("queued"))
		{
			return TEXT("已挂起");
		}
		if (Phase == TEXT("planned"))
		{
			return TEXT("未新建");
		}
		return TEXT("在队中待渲染");
	}

	static void CollectChildDirLeaves(const FString& Parent, TArray<FString>& OutSortedLeaves)
	{
		OutSortedLeaves.Reset();
		if (!IFileManager::Get().DirectoryExists(*Parent))
		{
			return;
		}
		IFileManager::Get().FindFiles(OutSortedLeaves, *(Parent / TEXT("*")), false, true);
		OutSortedLeaves.RemoveAll([](const FString& N) { return N.StartsWith(TEXT(".")); });
		OutSortedLeaves.Sort([](const FString& A, const FString& B) { return A.Compare(B, ESearchCase::IgnoreCase) < 0; });
	}

	static FString UtcIso8601SecondsZ()
	{
		const FDateTime T = FDateTime::UtcNow();
		return FString::Printf(
			TEXT("%04d-%02d-%02dT%02d:%02d:%02dZ"),
			T.GetYear(),
			T.GetMonth(),
			T.GetDay(),
			T.GetHour(),
			T.GetMinute(),
			T.GetSecond());
	}

	static bool HasRecentAutomaticArrayLogActivity(const FString& DatasetDir, double MaxAgeSeconds)
	{
		const FString LogDir = DatasetDir / TEXT(".automatic_array_logs");
		IPlatformFile& PF = FPlatformFileManager::Get().GetPlatformFile();
		if (!PF.DirectoryExists(*LogDir))
		{
			return false;
		}
		TArray<FString> Logs;
		IFileManager::Get().FindFilesRecursive(Logs, *LogDir, TEXT("*.log"), true, false, true);
		const FDateTime Now = FDateTime::Now();
		for (const FString& LogFilePath : Logs)
		{
			const FFileStatData Stat = PF.GetStatData(*LogFilePath);
			if (!Stat.bIsValid || Stat.bIsDirectory)
			{
				continue;
			}
			const FTimespan Age = Now - Stat.ModificationTime;
			if (Age.GetTotalSeconds() >= 0.0 && Age.GetTotalSeconds() < MaxAgeSeconds)
			{
				return true;
			}
		}
		return false;
	}

	static TSharedPtr<FJsonObject> LoadAutomaticArrayStatus(const FString& DatasetDir)
	{
		const FString StatusPath = DatasetDir / TEXT(".automatic_array_status.json");
		if (!IFileManager::Get().FileExists(*StatusPath))
		{
			return nullptr;
		}
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *StatusPath))
		{
			return nullptr;
		}
		TSharedPtr<FJsonValue> RootVal;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, RootVal) || !RootVal.IsValid())
		{
			return nullptr;
		}
		const TSharedPtr<FJsonObject> Obj = RootVal->AsObject();
		return Obj.IsValid() ? Obj : nullptr;
	}
}

bool DataFactoryPipelineSnapshot::WriteTerminalViewJson()
{
	const FString SavedDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir());
	const FString DatasetDir = SavedDir / TEXT("Dataset");
	const FString RawRoot = DatasetDir / TEXT("batch_jobs_raw");
	const FString CleanedRoot = DatasetDir / TEXT("batch_jobs_cleaned");
	const FString StatePath = RawRoot / TEXT(".automatic_array_state.json");
	const FString OutPath = DatasetDir / TEXT(".pipeline_terminal_view.json");
	const FString PauseAfterPath = DatasetDir / TEXT(".pipeline_pause_after_current");
	const FString PauseRenderPath = DatasetDir / TEXT(".pipeline_pause_render");
	const FString StopExtractPath = DatasetDir / TEXT(".pipeline_stop_extract");

	IFileManager::Get().MakeDirectory(*DatasetDir, true);

	const TSet<FString> Completed = LoadCompletedKeys(StatePath);
	const TSharedPtr<FJsonObject> SchedulerStatus = LoadAutomaticArrayStatus(DatasetDir);

	TArray<TSharedPtr<FJsonValue>> JobsArray;
	int32 RowIndex = 0;

	const TArray<TSharedPtr<FJsonValue>>* SchedulerJobs = nullptr;
	if (SchedulerStatus.IsValid()
		&& SchedulerStatus->TryGetArrayField(FStringView(TEXT("jobs")), SchedulerJobs)
		&& SchedulerJobs != nullptr
		&& SchedulerJobs->Num() > 0)
	{
		JobsArray = *SchedulerJobs;
	}
	else if (IFileManager::Get().DirectoryExists(*RawRoot))
	{
		TArray<FString> Scenes;
		CollectChildDirLeaves(RawRoot, Scenes);
		for (const FString& Scene : Scenes)
		{
			const FString ScenePath = RawRoot / Scene;
			TArray<FString> Actions;
			CollectChildDirLeaves(ScenePath, Actions);
			for (const FString& Action : Actions)
			{
				const FString ActionPath = ScenePath / Action;
				TArray<FString> PhysicsList;
				CollectChildDirLeaves(ActionPath, PhysicsList);
				for (const FString& Physics : PhysicsList)
				{
					const FString OutputRoot = FPaths::ConvertRelativePathToFull(ActionPath / Physics);
					FString RawAbs = FPaths::ConvertRelativePathToFull(RawRoot);
					if (!RawAbs.EndsWith(TEXT("/")))
					{
						RawAbs += TEXT("/");
					}
					FString Rel = OutputRoot;
					FPaths::MakePathRelativeTo(Rel, *RawAbs);
					Rel = NormalizeKeySlashes(Rel);

					const bool bHasRenderOutput = HasRenderOutputUnder(OutputRoot);
					const bool bDone = Completed.Contains(Rel);
					FString Phase;
					if (bDone)
					{
						Phase = TEXT("extracted");
					}
					else if (bHasRenderOutput)
					{
						Phase = TEXT("rendered");
					}
					else
					{
						Phase = TEXT("pending_render");
					}

					const int64 SizeB = DirSizeBytesCapped(OutputRoot);
					++RowIndex;

					TSharedPtr<FJsonObject> J = MakeShared<FJsonObject>();
					J->SetNumberField(TEXT("row_index"), RowIndex);
					J->SetStringField(TEXT("id"), Rel);
					J->SetStringField(TEXT("scene"), Scene);
					J->SetStringField(TEXT("action"), Action);
					J->SetStringField(TEXT("physics"), Physics);
					J->SetStringField(TEXT("phase"), Phase);
					J->SetStringField(TEXT("status_zh"), PhaseToZh(Phase));
					J->SetStringField(TEXT("raw_path"), OutputRoot);
					J->SetNumberField(TEXT("size_bytes"), static_cast<double>(SizeB));
					J->SetStringField(TEXT("size_human"), FormatSizeHuman(SizeB));
					J->SetBoolField(TEXT("has_render_output"), bHasRenderOutput);
					J->SetBoolField(TEXT("in_completed_state"), bDone);
					JobsArray.Add(MakeShared<FJsonValueObject>(J));
				}
			}
		}
	}

	int32 Extracted = 0;
	int32 RenderedAwaiting = 0;
	int32 PendingRender = 0;
	for (const TSharedPtr<FJsonValue>& V : JobsArray)
	{
		if (!V.IsValid())
		{
			continue;
		}
		const TSharedPtr<FJsonObject> O = V->AsObject();
		if (!O.IsValid())
		{
			continue;
		}
		FString P;
		O->TryGetStringField(FStringView(TEXT("phase")), P);
		if (P == TEXT("extracted"))
		{
			++Extracted;
		}
		else if (P == TEXT("rendered"))
		{
			++RenderedAwaiting;
		}
		else
		{
			++PendingRender;
		}
	}

	const int32 Total = JobsArray.Num();
	const int32 SafeTotal = FMath::Max(1, Total);
	const int32 RenderDone = RenderedAwaiting + Extracted;
	const double RenderFrac = static_cast<double>(RenderDone) / static_cast<double>(SafeTotal);
	const double ExtractFrac = static_cast<double>(Extracted) / static_cast<double>(SafeTotal);

	const bool bLogRecent = HasRecentAutomaticArrayLogActivity(DatasetDir, 180.0);

	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("version"), 2);
	Root->SetStringField(TEXT("generated_at_utc"), UtcIso8601SecondsZ());
	Root->SetStringField(TEXT("project_root"), FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()));

	TSharedPtr<FJsonObject> Paths = MakeShared<FJsonObject>();
	Paths->SetStringField(TEXT("batch_jobs_raw"), RawRoot);
	Paths->SetStringField(TEXT("batch_jobs_cleaned"), CleanedRoot);
	Paths->SetStringField(TEXT("automatic_array_state"), StatePath);
	Paths->SetStringField(TEXT("terminal_view_json"), OutPath);
	Paths->SetStringField(TEXT("pause_after_current_flag"), PauseAfterPath);
	Root->SetObjectField(TEXT("paths"), Paths);

	TSharedPtr<FJsonObject> Counts = MakeShared<FJsonObject>();
	Counts->SetNumberField(TEXT("extracted"), Extracted);
	Counts->SetNumberField(TEXT("rendered_awaiting_extract"), RenderedAwaiting);
	Counts->SetNumberField(TEXT("pending_render"), PendingRender);
	Counts->SetNumberField(TEXT("total_job_roots"), Total);
	Counts->SetNumberField(TEXT("completed_keys_in_state"), static_cast<double>(Completed.Num()));
	Root->SetObjectField(TEXT("counts"), Counts);

	TSharedPtr<FJsonObject> Progress = MakeShared<FJsonObject>();
	Progress->SetNumberField(TEXT("render_done_count"), RenderDone);
	Progress->SetNumberField(TEXT("extract_done_count"), Extracted);
	Progress->SetNumberField(TEXT("total_job_roots"), Total);
	Progress->SetNumberField(TEXT("render_fraction"), RenderFrac);
	Progress->SetNumberField(TEXT("extract_fraction"), ExtractFrac);
	Root->SetObjectField(TEXT("progress"), Progress);

	TSharedPtr<FJsonObject> Flags = MakeShared<FJsonObject>();
	Flags->SetBoolField(TEXT("pause_after_current_requested"), IFileManager::Get().FileExists(*PauseAfterPath));
	Flags->SetBoolField(TEXT("user_pause_render"), IFileManager::Get().FileExists(*PauseRenderPath));
	Flags->SetBoolField(TEXT("user_stop_extract"), IFileManager::Get().FileExists(*StopExtractPath));
	Root->SetObjectField(TEXT("flags"), Flags);

	TSharedPtr<FJsonObject> Activity = MakeShared<FJsonObject>();
	Activity->SetBoolField(TEXT("automatic_array_log_recent"), bLogRecent);
	Activity->SetStringField(TEXT("automatic_array_logs_dir"), DatasetDir / TEXT(".automatic_array_logs"));
	Root->SetObjectField(TEXT("activity"), Activity);

	TSharedPtr<FJsonObject> Ui = MakeShared<FJsonObject>();
	Ui->SetStringField(
		TEXT("hint_zh"),
		TEXT("优先显示 AutoArray 调度计划中的全量任务；若调度器状态缺失，则退回到扫描 batch_jobs_raw 的磁盘目录。"
			 "状态含义：未新建 / 已挂起 / 正在渲染 / 已渲染待提取 / 已提取并清理。"));
	Root->SetObjectField(TEXT("ui"), Ui);

	if (SchedulerStatus.IsValid())
	{
		double TotalDone = 0;
		double TotalAll = 0;
		double RenderDoneCount = 0;
		double RenderAll = 0;
		SchedulerStatus->TryGetNumberField(FStringView(TEXT("progress_total_done")), TotalDone);
		SchedulerStatus->TryGetNumberField(FStringView(TEXT("progress_total_total")), TotalAll);
		SchedulerStatus->TryGetNumberField(FStringView(TEXT("samples_rendered_done")), RenderDoneCount);
		SchedulerStatus->TryGetNumberField(FStringView(TEXT("samples_rendered_total")), RenderAll);
		const double SafePlanTotal = FMath::Max(1.0, TotalAll);
		const double SafeRenderTotal = FMath::Max(1.0, RenderAll);

		TSharedPtr<FJsonObject> SchedulerProgress = MakeShared<FJsonObject>();
		SchedulerProgress->SetNumberField(TEXT("plan_done_count"), TotalDone);
		SchedulerProgress->SetNumberField(TEXT("plan_total_count"), TotalAll);
		SchedulerProgress->SetNumberField(TEXT("plan_fraction"), TotalDone / SafePlanTotal);
		SchedulerProgress->SetNumberField(TEXT("render_done_count"), RenderDoneCount);
		SchedulerProgress->SetNumberField(TEXT("render_total_count"), RenderAll);
		SchedulerProgress->SetNumberField(TEXT("render_fraction"), RenderDoneCount / SafeRenderTotal);

		FString Phase;
		if (SchedulerStatus->TryGetStringField(FStringView(TEXT("phase")), Phase))
		{
			SchedulerProgress->SetStringField(TEXT("phase"), Phase);
		}
		Root->SetObjectField(TEXT("scheduler_progress"), SchedulerProgress);
	}

	Root->SetArrayField(TEXT("jobs"), JobsArray);

	DataFactoryPipelineSnapshot::AppendMrqQueueStatus(Root);

	FString OutString;
	const TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&OutString);
	if (!FJsonSerializer::Serialize(Root.ToSharedRef(), Writer))
	{
		return false;
	}

	return FFileHelper::SaveStringToFile(OutString, *OutPath, FFileHelper::EEncodingOptions::ForceUTF8);
}

void DataFactoryPipelineSnapshot::AppendMrqQueueStatus(const TSharedPtr<FJsonObject>& Root)
{
	if (!Root.IsValid() || !GEditor)
	{
		return;
	}

	UMoviePipelineQueueSubsystem* QueueSys = GEditor->GetEditorSubsystem<UMoviePipelineQueueSubsystem>();
	if (!QueueSys)
	{
		return;
	}

	UMoviePipelineQueue* Queue = QueueSys->GetQueue();
	if (!Queue)
	{
		return;
	}

	const TArray<UMoviePipelineExecutorJob*>& Jobs = Queue->GetJobs();
	const bool bIsRendering = QueueSys->IsRendering();

	TSharedPtr<FJsonObject> MrqStatus = MakeShared<FJsonObject>();
	MrqStatus->SetNumberField(TEXT("total_jobs_in_queue"), Jobs.Num());
	MrqStatus->SetBoolField(TEXT("is_rendering"), bIsRendering);

	int32 Consumed = 0;
	FString CurrentJobName;
	for (const UMoviePipelineExecutorJob* Job : Jobs)
	{
		if (!Job)
		{
			continue;
		}
		if (Job->IsConsumed())
		{
			++Consumed;
		}
		else if (CurrentJobName.IsEmpty())
		{
			CurrentJobName = Job->JobName;
		}
	}

	MrqStatus->SetNumberField(TEXT("consumed_jobs"), Consumed);
	MrqStatus->SetNumberField(TEXT("remaining_jobs"), FMath::Max(0, Jobs.Num() - Consumed));
	MrqStatus->SetStringField(TEXT("current_job_name"), CurrentJobName);
	Root->SetObjectField(TEXT("mrq_status"), MrqStatus);
}
