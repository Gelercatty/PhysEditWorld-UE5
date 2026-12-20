#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "SceneDepthClearanceLibrary.generated.h"


USTRUCT(BlueprintType)
struct SIM_API FSceneDepthClearanceResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	bool bCaptureSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	bool bGroundFound = false;

	/** True when the rendered ground pass was transparent/missing and the
	 * collision/Nav rough ground Z had to be retained. */
	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	bool bUsedRoughGroundFallback = false;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	bool bIsClear = false;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	float VisibleGroundZ = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	float MinClearanceRatio = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	int32 ViolatingPixelCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	int32 ValidDepthPixelCount = 0;

	/** Raw R-channel range from the downward probe (diagnostic/calibration). */
	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	float GroundProbeMinDepth = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	float GroundProbeMaxDepth = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Scene Depth Clearance")
	FString Error;
};


/**
 * Rasterized-depth validation for candidate character placement.
 *
 * Unlike collision traces, SceneDepth sees opaque/masked visible geometry,
 * including meshes with collision disabled and material WPO.  The six 90-degree
 * captures test a continuous axis-aligned box, not a sparse set of capsules.
 */
UCLASS()
class SIM_API USceneDepthClearanceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Scene Depth Clearance",
		meta = (WorldContext = "WorldContextObject"))
	static FSceneDepthClearanceResult EvaluateCandidate(
		UObject* WorldContextObject,
		FVector RoughGroundLocation,
		FVector BoxHalfExtent,
		int32 FaceResolution = 128,
		float GroundProbeHeight = 300.0f,
		float MaxCaptureDistance = 1000.0f,
		float InsideTolerance = 5.0f);
};
