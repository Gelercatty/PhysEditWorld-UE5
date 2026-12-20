#include "MoviePipeline/MovieGraph16BitPNGOutputNode.h"

#include "Async/Async.h"
#include "Graph/MovieGraphBlueprintLibrary.h"
#include "Graph/MovieGraphFilenameResolveParams.h"
#include "Graph/MovieGraphPipeline.h"
#include "Graph/Nodes/MovieGraphGlobalOutputSettingNode.h"
#include "HAL/FileManager.h"
#include "IImageWrapper.h"
#include "IImageWrapperModule.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MoviePipelineUtils.h"
#include "Modules/ModuleManager.h"

UMovieGraph16BitPNGOutputNode::UMovieGraph16BitPNGOutputNode()
{
	FileNameFormat = TEXT("{sequence_name}.{layer_name}.{frame_number}");
	PendingWriteTasks.Store(0);
}

void UMovieGraph16BitPNGOutputNode::OnAllFramesSubmittedImpl(UMovieGraphPipeline* InPipeline, TObjectPtr<UMovieGraphEvaluatedConfig>& InPrimaryJobEvaluatedGraph)
{
}

FString UMovieGraph16BitPNGOutputNode::CreateFileName(
	UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData,
	const UMovieGraph16BitPNGOutputNode* InParentNode,
	const UMovieGraphPipeline* InPipeline,
	const FMovieGraphPassData& InRenderData,
	FMovieGraphResolveArgs& OutMergedFormatArgs,
	FString& OutFrameTemplatedFileName) const
{
	constexpr bool bIncludeCDOs = true;
	constexpr bool bExactMatch = true;
	UMovieGraphGlobalOutputSettingNode* OutputSettingNode =
		InRawFrameData->EvaluatedConfig->GetSettingForBranch<UMovieGraphGlobalOutputSettingNode>(GlobalsPinName, bIncludeCDOs, bExactMatch);
	if (!OutputSettingNode)
	{
		return FString();
	}

	FString FileNameFormatString = OutputSettingNode->OutputDirectory.Path / InParentNode->FileNameFormat;
	DisambiguateFilename(FileNameFormatString, InRawFrameData, InParentNode, InRenderData);

	constexpr bool bIncludeRenderPass = false;
	constexpr bool bTestFrameNumber = true;
	constexpr bool bIncludeCameraName = false;
	UE::MoviePipeline::ValidateOutputFormatString(FileNameFormatString, bIncludeRenderPass, bTestFrameNumber, bIncludeCameraName);

	TMap<FString, FString> AdditionalFormatArgs;
	AdditionalFormatArgs.Add(TEXT("ext"), TEXT("png"));

	const UE::MovieGraph::FMovieGraphSampleState* Payload = InRenderData.Value->GetPayload<UE::MovieGraph::FMovieGraphSampleState>();
	FMovieGraphFilenameResolveParams Params = FMovieGraphFilenameResolveParams::MakeResolveParams(
		InRenderData.Key,
		InPipeline,
		InRawFrameData->EvaluatedConfig.Get(),
		Payload->TraversalContext,
		AdditionalFormatArgs);

	const FString ResolvedFileName = UMovieGraphBlueprintLibrary::ResolveFilenameFormatArguments(FileNameFormatString, Params, OutMergedFormatArgs);
	OutFrameTemplatedFileName = GetFrameTemplatedFileName(Params, FileNameFormatString, OutMergedFormatArgs);
	return ResolvedFileName;
}

FString UMovieGraph16BitPNGOutputNode::GetFrameTemplatedFileName(
	const FMovieGraphFilenameResolveParams& InParams,
	const FString& InFileNameFormatString,
	FMovieGraphResolveArgs& OutMergedFormatArgs) const
{
	const FString FramePlaceholder = TEXT("{frame_placeholder}");

	FString FrameTemplatedFormatString = InFileNameFormatString;
	if (FrameTemplatedFormatString.Contains(TEXT("{frame_number}")))
	{
		FrameTemplatedFormatString = InFileNameFormatString.Replace(TEXT("{frame_number}"), *FramePlaceholder);
	}
	else if (FrameTemplatedFormatString.Contains(TEXT("{frame_number_rel}")))
	{
		FrameTemplatedFormatString = InFileNameFormatString.Replace(TEXT("{frame_number_rel}"), *FramePlaceholder);
	}
	else if (FrameTemplatedFormatString.Contains(TEXT("{frame_number_shot}")))
	{
		FrameTemplatedFormatString = InFileNameFormatString.Replace(TEXT("{frame_number_shot}"), *FramePlaceholder);
	}
	else if (FrameTemplatedFormatString.Contains(TEXT("{frame_number_shot_rel}")))
	{
		FrameTemplatedFormatString = InFileNameFormatString.Replace(TEXT("{frame_number_shot_rel}"), *FramePlaceholder);
	}

	FMovieGraphFilenameResolveParams ParamsCopy = InParams;
	ParamsCopy.bForceRelativeFrameNumbers = false;
	return UMovieGraphBlueprintLibrary::ResolveFilenameFormatArguments(FrameTemplatedFormatString, ParamsCopy, OutMergedFormatArgs);
}

void UMovieGraph16BitPNGOutputNode::OnReceiveImageDataImpl(
	UMovieGraphPipeline* InPipeline,
	UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData,
	const TSet<FMovieGraphRenderDataIdentifier>& InMask)
{
	check(InRawFrameData);

	TArray<FMovieGraphPassData> CompositedPasses = GetCompositedPasses(InRawFrameData);

	for (TPair<FMovieGraphRenderDataIdentifier, TUniquePtr<FImagePixelData>>& RenderData : InRawFrameData->ImageOutputData)
	{
		if (CompositedPasses.ContainsByPredicate([&RenderData](const FMovieGraphPassData& CompositedPass)
			{
				return CompositedPass.Key == RenderData.Key;
			}))
		{
			continue;
		}

		if (!InMask.Contains(RenderData.Key))
		{
			continue;
		}

		checkf(RenderData.Value.IsValid(), TEXT("Unexpected empty image data: incorrectly moved or its production failed?"));

		constexpr bool bIncludeCDOs = false;
		constexpr bool bExactMatch = true;
		const UMovieGraph16BitPNGOutputNode* ParentNode = Cast<UMovieGraph16BitPNGOutputNode>(
			InRawFrameData->EvaluatedConfig->GetSettingForBranch(GetClass(), RenderData.Key.RootBranchName, bIncludeCDOs, bExactMatch));
		checkf(ParentNode, TEXT("16-bit PNG output should not exist without a parent node in the graph."));

		FMovieGraphResolveArgs FinalResolvedKVPs;
		FString FrameTemplatedFileName;
		FString FileName = CreateFileName(InRawFrameData, ParentNode, InPipeline, RenderData, FinalResolvedKVPs, FrameTemplatedFileName);
		if (!ensureMsgf(!FileName.IsEmpty(), TEXT("Unexpected empty file name, skipping frame.")))
		{
			continue;
		}

		if (FPaths::IsRelative(FileName))
		{
			FileName = FPaths::ConvertRelativePathToFull(FileName);
		}

		const UE::MovieGraph::FMovieGraphSampleState* Payload = RenderData.Value->GetPayload<UE::MovieGraph::FMovieGraphSampleState>();
		if (!ensureMsgf(Payload, TEXT("16-bit PNG output requires a MovieGraph sample payload.")))
		{
			continue;
		}

		const bool bIsCropRectValid = Payload && !Payload->CropRectangle.IsEmpty();
		const bool bCanCropResolution = Payload && (RenderData.Value->GetSize() == Payload->OverscannedResolution);
		const FIntRect CropRect = (ShouldCropOverscanImpl() && bIsCropRectValid && bCanCropResolution)
			? Payload->CropRectangle
			: FIntRect(FIntPoint::ZeroValue, RenderData.Value->GetSize());

		TUniquePtr<FImagePixelData> PixelData;
		if (GetNumFileOutputNodes(*InRawFrameData->EvaluatedConfig, RenderData.Key.RootBranchName) > 1)
		{
			PixelData = RenderData.Value->CopyImageData();
		}
		else
		{
			PixelData = RenderData.Value->MoveImageDataToNew();
		}

		UE::MovieGraph::FMovieGraphOutputFutureData OutputData;
		OutputData.Shot = InPipeline->GetActiveShotList().IsValidIndex(Payload->TraversalContext.ShotIndex)
			? InPipeline->GetActiveShotList()[Payload->TraversalContext.ShotIndex]
			: nullptr;
		OutputData.FilePath = FileName;
		OutputData.FrameTemplatedFilePath = FrameTemplatedFileName;
		OutputData.DataIdentifier = RenderData.Key;
		OutputData.OriginNodeClass = GetClass();
		OutputData.RenderLayerIndex = Payload->RenderLayerIndex;

		PendingWriteTasks++;

		TFuture<bool> Future = Async(EAsyncExecution::ThreadPool,
			[PixelData = MoveTemp(PixelData), CropRect, FileName, Channel = ParentNode->SourceChannel, CapturedMinValueMeters = ParentNode->MinValueMeters, CapturedMaxValueMeters = ParentNode->MaxValueMeters, bWorldCm = ParentNode->bInterpretAsWorldCentimeters, this]() mutable
			{
				TArray64<uint16> GrayPixels;
				int32 Width = 0;
				int32 Height = 0;
				const bool bBuilt = BuildGray16Pixels(PixelData.Get(), CropRect, Channel, CapturedMinValueMeters, CapturedMaxValueMeters, bWorldCm, GrayPixels, Width, Height);
				const bool bSaved = bBuilt && WriteGray16PngToDisk(FileName, GrayPixels, Width, Height);
				PendingWriteTasks--;
				return bSaved;
			});

		InPipeline->AddOutputFuture(MoveTemp(Future), OutputData);
	}
}

bool UMovieGraph16BitPNGOutputNode::IsFinishedWritingToDiskImpl() const
{
	return PendingWriteTasks.Load() == 0;
}

float UMovieGraph16BitPNGOutputNode::ReadChannelAsFloat(
	const void* InPixelData,
	EImagePixelType InPixelType,
	int32 InIndex,
	EMovieGraph16BitPNGSourceChannel InChannel)
{
	const int32 ChannelIndex = static_cast<int32>(InChannel);

	switch (InPixelType)
	{
	case EImagePixelType::Color:
	{
		const FColor* Pixels = static_cast<const FColor*>(InPixelData);
		const FColor& Pixel = Pixels[InIndex];
		switch (ChannelIndex)
		{
		case 0: return static_cast<float>(Pixel.R) / 255.0f;
		case 1: return static_cast<float>(Pixel.G) / 255.0f;
		case 2: return static_cast<float>(Pixel.B) / 255.0f;
		default: return static_cast<float>(Pixel.A) / 255.0f;
		}
	}
	case EImagePixelType::Float16:
	{
		const FFloat16Color* Pixels = static_cast<const FFloat16Color*>(InPixelData);
		const FFloat16Color& Pixel = Pixels[InIndex];
		switch (ChannelIndex)
		{
		case 0: return static_cast<float>(Pixel.R);
		case 1: return static_cast<float>(Pixel.G);
		case 2: return static_cast<float>(Pixel.B);
		default: return static_cast<float>(Pixel.A);
		}
	}
	case EImagePixelType::Float32:
	{
		const FLinearColor* Pixels = static_cast<const FLinearColor*>(InPixelData);
		const FLinearColor& Pixel = Pixels[InIndex];
		switch (ChannelIndex)
		{
		case 0: return Pixel.R;
		case 1: return Pixel.G;
		case 2: return Pixel.B;
		default: return Pixel.A;
		}
	}
	default:
		return 0.0f;
	}
}

bool UMovieGraph16BitPNGOutputNode::BuildGray16Pixels(
	const FImagePixelData* InPixelData,
	const FIntRect& InCropRect,
	EMovieGraph16BitPNGSourceChannel InChannel,
	float InMinValueMeters,
	float InMaxValueMeters,
	bool bInInterpretAsWorldCentimeters,
	TArray64<uint16>& OutPixels,
	int32& OutWidth,
	int32& OutHeight)
{
	if (!InPixelData)
	{
		return false;
	}

	const FIntPoint SourceSize = InPixelData->GetSize();
	if (SourceSize.X <= 0 || SourceSize.Y <= 0)
	{
		return false;
	}

	const FIntRect SourceRect(FIntPoint::ZeroValue, SourceSize);
	const FIntRect ClampedRect(
		FMath::Max(InCropRect.Min.X, SourceRect.Min.X),
		FMath::Max(InCropRect.Min.Y, SourceRect.Min.Y),
		FMath::Min(InCropRect.Max.X, SourceRect.Max.X),
		FMath::Min(InCropRect.Max.Y, SourceRect.Max.Y));

	OutWidth = ClampedRect.Width();
	OutHeight = ClampedRect.Height();
	if (OutWidth <= 0 || OutHeight <= 0)
	{
		return false;
	}

	int64 RawSizeInBytes = 0;
	const void* RawData = nullptr;
	InPixelData->GetRawData(RawData, RawSizeInBytes);
	if (!RawData || RawSizeInBytes <= 0)
	{
		return false;
	}

	const EImagePixelType PixelType = InPixelData->GetType();
	const float MinValueMeters = InMinValueMeters;
	const float MaxValueMeters = FMath::Max(InMaxValueMeters, MinValueMeters + KINDA_SMALL_NUMBER);
	OutPixels.SetNumUninitialized(static_cast<int64>(OutWidth) * static_cast<int64>(OutHeight));

	for (int32 Y = 0; Y < OutHeight; ++Y)
	{
		for (int32 X = 0; X < OutWidth; ++X)
		{
			const int32 SourceX = ClampedRect.Min.X + X;
			const int32 SourceY = ClampedRect.Min.Y + Y;
			const int32 SourceIndex = (SourceY * SourceSize.X) + SourceX;
			float Value = ReadChannelAsFloat(RawData, PixelType, SourceIndex, InChannel);
			if (bInInterpretAsWorldCentimeters)
			{
				Value /= 100.0f;
			}

			const float NormalizedDepth = FMath::Clamp((Value - MinValueMeters) / (MaxValueMeters - MinValueMeters), 0.0f, 1.0f);
			const uint16 Quantized = static_cast<uint16>(FMath::Clamp(FMath::RoundToInt(NormalizedDepth * 65535.0f), 0, 65535));
			OutPixels[(static_cast<int64>(Y) * OutWidth) + X] = Quantized;
		}
	}

	return true;
}

bool UMovieGraph16BitPNGOutputNode::WriteGray16PngToDisk(
	const FString& InFilename,
	const TArray64<uint16>& InPixels,
	int32 InWidth,
	int32 InHeight)
{
	if (InPixels.IsEmpty() || InWidth <= 0 || InHeight <= 0)
	{
		return false;
	}

	const FString Directory = FPaths::GetPath(InFilename);
	if (!Directory.IsEmpty())
	{
		IFileManager::Get().MakeDirectory(*Directory, true);
	}

	IImageWrapperModule& ImageWrapperModule = FModuleManager::LoadModuleChecked<IImageWrapperModule>(TEXT("ImageWrapper"));
	TSharedPtr<IImageWrapper> ImageWrapper = ImageWrapperModule.CreateImageWrapper(EImageFormat::PNG, *InFilename);
	if (!ImageWrapper.IsValid())
	{
		return false;
	}

	if (!ImageWrapper->SetRaw(InPixels.GetData(), InPixels.Num() * sizeof(uint16), InWidth, InHeight, ERGBFormat::Gray, 16))
	{
		return false;
	}

	const TArray64<uint8> Compressed = ImageWrapper->GetCompressed(static_cast<int32>(EImageCompressionQuality::Default));
	if (Compressed.IsEmpty())
	{
		return false;
	}

	return FFileHelper::SaveArrayToFile(Compressed, *InFilename);
}

#if WITH_EDITOR
FText UMovieGraph16BitPNGOutputNode::GetNodeTitle(const bool bGetDescriptive) const
{
	if (bGetDescriptive)
	{
		return NSLOCTEXT("MovieGraph", "ImgSequencePNG16GraySetting_NodeTitleFull", ".png Sequence\n[16bit Gray]");
	}

	return NSLOCTEXT("MovieGraph", "ImgSequencePNG16GraySetting_NodeTitleShort", ".png Sequence (16-bit Gray)");
}

FText UMovieGraph16BitPNGOutputNode::GetKeywords() const
{
	return NSLOCTEXT("MovieGraph", "ImageSequenceOutputNode_PNG16Gray_Keywords", "png image 16bit gray grayscale depth");
}

FLinearColor UMovieGraph16BitPNGOutputNode::GetNodeTitleColor() const
{
	return FLinearColor(0.047f, 0.654f, 0.537f);
}
#endif
