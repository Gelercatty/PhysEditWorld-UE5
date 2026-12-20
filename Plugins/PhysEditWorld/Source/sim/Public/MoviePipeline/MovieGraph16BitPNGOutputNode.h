#pragma once

#include "CoreMinimal.h"
#include "Graph/MovieGraphDataTypes.h"
#include "Graph/MovieGraphFilenameResolveParams.h"
#include "Graph/Nodes/MovieGraphFileOutputNode.h"

#include "MovieGraph16BitPNGOutputNode.generated.h"

UENUM(BlueprintType)
enum class EMovieGraph16BitPNGSourceChannel : uint8
{
	Red,
	Green,
	Blue,
	Alpha
};

/**
 * Writes Movie Render Graph output as a 16-bit single-channel grayscale PNG.
 * Intended for data passes such as depth where preserving linear precision matters
 * more than storing four color channels.
 */
UCLASS(BlueprintType)
class SIM_API UMovieGraph16BitPNGOutputNode : public UMovieGraphFileOutputNode
{
	GENERATED_BODY()

public:
	UMovieGraph16BitPNGOutputNode();

	virtual void OnReceiveImageDataImpl(UMovieGraphPipeline* InPipeline, UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData, const TSet<FMovieGraphRenderDataIdentifier>& InMask) override;
	virtual void OnAllFramesSubmittedImpl(UMovieGraphPipeline* InPipeline, TObjectPtr<UMovieGraphEvaluatedConfig>& InPrimaryJobEvaluatedGraph) override;
	virtual bool IsFinishedWritingToDiskImpl() const override;

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetKeywords() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
#endif

protected:
	FString CreateFileName(
		UE::MovieGraph::FMovieGraphOutputMergerFrame* InRawFrameData,
		const UMovieGraph16BitPNGOutputNode* InParentNode,
		const UMovieGraphPipeline* InPipeline,
		const FMovieGraphPassData& InRenderData,
		FMovieGraphResolveArgs& OutMergedFormatArgs,
		FString& OutFrameTemplatedFileName) const;

	FString GetFrameTemplatedFileName(
		const FMovieGraphFilenameResolveParams& InParams,
		const FString& InFileNameFormatString,
		FMovieGraphResolveArgs& OutMergedFormatArgs) const;

	static float ReadChannelAsFloat(const void* InPixelData, EImagePixelType InPixelType, int32 InIndex, EMovieGraph16BitPNGSourceChannel InChannel);
	static bool BuildGray16Pixels(
		const FImagePixelData* InPixelData,
		const FIntRect& InCropRect,
		EMovieGraph16BitPNGSourceChannel InChannel,
		float InMinValueMeters,
		float InMaxValueMeters,
		bool bInInterpretAsWorldCentimeters,
		TArray64<uint16>& OutPixels,
		int32& OutWidth,
		int32& OutHeight);

	static bool WriteGray16PngToDisk(const FString& InFilename, const TArray64<uint16>& InPixels, int32 InWidth, int32 InHeight);

private:
	mutable TAtomic<int32> PendingWriteTasks;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "PNG")
	EMovieGraph16BitPNGSourceChannel SourceChannel = EMovieGraph16BitPNGSourceChannel::Red;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth", meta = (ClampMin = "0.001"))
	float MinValueMeters = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth", meta = (ClampMin = "0.001"))
	float MaxValueMeters = 0xff;

	/** If true, treats the source channel as Unreal world units (centimeters) before normalizing by MaxDepthMeters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Depth")
	bool bInterpretAsWorldCentimeters = true;
};
