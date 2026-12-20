#include "SceneDepth/SceneDepthClearanceLibrary.h"

#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet/KismetMathLibrary.h"


namespace SceneDepthClearance
{
	struct FCaptureOwner
	{
		UWorld* World = nullptr;
		ASceneCapture2D* Actor = nullptr;
		UTextureRenderTarget2D* Target = nullptr;

		~FCaptureOwner()
		{
			if (World && Actor)
			{
				World->DestroyActor(Actor);
			}
		}
	};

	static bool CreateCapture(
		UWorld* World,
		int32 Resolution,
		float MaxCaptureDistance,
		FCaptureOwner& OutOwner,
		FString& OutError)
	{
		if (!World)
		{
			OutError = TEXT("World is null");
			return false;
		}

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.ObjectFlags |= RF_Transient;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ASceneCapture2D* CaptureActor = World->SpawnActor<ASceneCapture2D>(
			FVector::ZeroVector, FRotator::ZeroRotator, SpawnParameters);
		if (!CaptureActor)
		{
			OutError = TEXT("Failed to spawn SceneCapture2D");
			return false;
		}

		UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(CaptureActor);
		if (!Target)
		{
			World->DestroyActor(CaptureActor);
			OutError = TEXT("Failed to allocate depth render target");
			return false;
		}

		Target->RenderTargetFormat = RTF_RGBA32f;
		Target->ClearColor = FLinearColor::Black;
		Target->bAutoGenerateMips = false;
		Target->InitAutoFormat(Resolution, Resolution);
		Target->UpdateResourceImmediate(true);

		USceneCaptureComponent2D* Capture = CaptureActor->GetCaptureComponent2D();
		Capture->TextureTarget = Target;
		Capture->CaptureSource = ESceneCaptureSource::SCS_SceneDepth;
		Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_RenderScenePrimitives;
		Capture->CompositeMode = ESceneCaptureCompositeMode::SCCM_Overwrite;
		Capture->ProjectionType = ECameraProjectionMode::Perspective;
		Capture->FOVAngle = 90.0f;
		Capture->bCaptureEveryFrame = false;
		Capture->bCaptureOnMovement = false;
		Capture->bAlwaysPersistRenderingState = false;
		Capture->MaxViewDistanceOverride = MaxCaptureDistance;

		OutOwner.World = World;
		OutOwner.Actor = CaptureActor;
		OutOwner.Target = Target;
		return true;
	}

	static bool CaptureDepthFace(
		FCaptureOwner& Owner,
		const FVector& Location,
		const FRotator& Rotation,
		TArray<FLinearColor>& OutPixels,
		FString& OutError)
	{
		if (!Owner.Actor || !Owner.Target)
		{
			OutError = TEXT("Depth capture is not initialized");
			return false;
		}

		Owner.Actor->SetActorLocationAndRotation(Location, Rotation);
		Owner.Actor->GetCaptureComponent2D()->CaptureScene();

		FTextureRenderTargetResource* Resource = Owner.Target->GameThread_GetRenderTargetResource();
		if (!Resource)
		{
			OutError = TEXT("Depth render target has no resource");
			return false;
		}

		FReadSurfaceDataFlags ReadFlags(RCM_MinMax);
		ReadFlags.SetLinearToGamma(false);
		OutPixels.Reset();
		if (!Resource->ReadLinearColorPixels(OutPixels, ReadFlags))
		{
			OutError = TEXT("Failed to read SceneDepth pixels");
			return false;
		}
		return true;
	}

	static float Median(TArray<float>& Values)
	{
		Values.Sort();
		const int32 Count = Values.Num();
		if (Count == 0)
		{
			return 0.0f;
		}
		if ((Count & 1) != 0)
		{
			return Values[Count / 2];
		}
		return 0.5f * (Values[Count / 2 - 1] + Values[Count / 2]);
	}

	static float DistanceToBoxBoundary(const FVector& UnitDirection, const FVector& HalfExtent)
	{
		constexpr float Epsilon = 1.e-6f;
		float Distance = TNumericLimits<float>::Max();
		if (FMath::Abs(UnitDirection.X) > Epsilon)
		{
			Distance = FMath::Min(Distance, HalfExtent.X / FMath::Abs(UnitDirection.X));
		}
		if (FMath::Abs(UnitDirection.Y) > Epsilon)
		{
			Distance = FMath::Min(Distance, HalfExtent.Y / FMath::Abs(UnitDirection.Y));
		}
		if (FMath::Abs(UnitDirection.Z) > Epsilon)
		{
			Distance = FMath::Min(Distance, HalfExtent.Z / FMath::Abs(UnitDirection.Z));
		}
		return Distance;
	}
}


FSceneDepthClearanceResult USceneDepthClearanceLibrary::EvaluateCandidate(
	UObject* WorldContextObject,
	FVector RoughGroundLocation,
	FVector BoxHalfExtent,
	int32 FaceResolution,
	float GroundProbeHeight,
	float MaxCaptureDistance,
	float InsideTolerance)
{
	using namespace SceneDepthClearance;

	FSceneDepthClearanceResult Result;
	UWorld* World = GEngine
		? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
		: nullptr;
	if (!World)
	{
		Result.Error = TEXT("Unable to resolve world from context object");
		return Result;
	}

	FaceResolution = FMath::Clamp(FaceResolution, 32, 1024);
	GroundProbeHeight = FMath::Max(GroundProbeHeight, 10.0f);
	MaxCaptureDistance = FMath::Max(MaxCaptureDistance, GroundProbeHeight + 10.0f);
	InsideTolerance = FMath::Max(InsideTolerance, 0.0f);
	BoxHalfExtent.X = FMath::Max(BoxHalfExtent.X, 1.0f);
	BoxHalfExtent.Y = FMath::Max(BoxHalfExtent.Y, 1.0f);
	BoxHalfExtent.Z = FMath::Max(BoxHalfExtent.Z, 1.0f);

	FCaptureOwner CaptureOwner;
	if (!CreateCapture(World, FaceResolution, MaxCaptureDistance, CaptureOwner, Result.Error))
	{
		return Result;
	}

	// First find the actually rendered support surface.  The central pixels of a
	// downward 90-degree depth face are robust to one-pixel edges and WPO snow.
	const FVector ProbeLocation(
		RoughGroundLocation.X,
		RoughGroundLocation.Y,
		RoughGroundLocation.Z + GroundProbeHeight);
	TArray<FLinearColor> Pixels;
	if (!CaptureDepthFace(CaptureOwner, ProbeLocation, FRotator(-90.0f, 0.0f, 0.0f), Pixels, Result.Error))
	{
		return Result;
	}
	Result.GroundProbeMinDepth = TNumericLimits<float>::Max();
	Result.GroundProbeMaxDepth = -TNumericLimits<float>::Max();
	for (const FLinearColor& Pixel : Pixels)
	{
		if (FMath::IsFinite(Pixel.R))
		{
			Result.GroundProbeMinDepth = FMath::Min(Result.GroundProbeMinDepth, Pixel.R);
			Result.GroundProbeMaxDepth = FMath::Max(Result.GroundProbeMaxDepth, Pixel.R);
		}
	}
	if (Result.GroundProbeMinDepth == TNumericLimits<float>::Max())
	{
		Result.GroundProbeMinDepth = 0.0f;
		Result.GroundProbeMaxDepth = 0.0f;
	}

	TArray<float> CenterDepths;
	const int32 Center = FaceResolution / 2;
	for (int32 Y = Center - 1; Y <= Center + 1; ++Y)
	{
		for (int32 X = Center - 1; X <= Center + 1; ++X)
		{
			const float Depth = Pixels[Y * FaceResolution + X].R;
			if (FMath::IsFinite(Depth) && Depth > 1.0f && Depth < MaxCaptureDistance)
			{
				CenterDepths.Add(Depth);
			}
		}
	}
	if (CenterDepths.Num() == 0)
	{
		// Translucent materials do not normally write opaque SceneDepth.  Keep the
		// collision/Nav result as the support plane, but still run all six rendered
		// faces: opaque visible obstacles with collision disabled remain detectable.
		Result.VisibleGroundZ = RoughGroundLocation.Z;
		Result.bGroundFound = true;
		Result.bUsedRoughGroundFallback = true;
	}
	else
	{
		const float DownwardDepth = Median(CenterDepths);
		Result.VisibleGroundZ = ProbeLocation.Z - DownwardDepth;
		Result.bGroundFound = true;
	}

	const FVector CaptureCenter(
		RoughGroundLocation.X,
		RoughGroundLocation.Y,
		Result.VisibleGroundZ + BoxHalfExtent.Z);
	const FRotator FaceRotations[6] = {
		FRotator(0.0f, 0.0f, 0.0f),
		FRotator(0.0f, 180.0f, 0.0f),
		FRotator(0.0f, 90.0f, 0.0f),
		FRotator(0.0f, -90.0f, 0.0f),
		FRotator(90.0f, 0.0f, 0.0f),
		FRotator(-90.0f, 0.0f, 0.0f)
	};

	Result.MinClearanceRatio = TNumericLimits<float>::Max();
	for (const FRotator& FaceRotation : FaceRotations)
	{
		if (!CaptureDepthFace(CaptureOwner, CaptureCenter, FaceRotation, Pixels, Result.Error))
		{
			return Result;
		}

		const FQuat FaceQuat = FaceRotation.Quaternion();
		for (int32 Y = 0; Y < FaceResolution; ++Y)
		{
			const float ScreenY = (2.0f * (static_cast<float>(Y) + 0.5f) / FaceResolution) - 1.0f;
			for (int32 X = 0; X < FaceResolution; ++X)
			{
				const float ForwardDepth = Pixels[Y * FaceResolution + X].R;
				if (!FMath::IsFinite(ForwardDepth) || ForwardDepth <= 1.0f
					|| ForwardDepth >= MaxCaptureDistance)
				{
					continue;
				}

				const float ScreenX = (2.0f * (static_cast<float>(X) + 0.5f) / FaceResolution) - 1.0f;
				const FVector LocalRay(1.0f, ScreenX, -ScreenY);
				const float RayScale = LocalRay.Size();
				const FVector WorldRay = FaceQuat.RotateVector(LocalRay / RayScale);
				const float RadialDepth = ForwardDepth * RayScale;
				const float BoxBoundary = DistanceToBoxBoundary(WorldRay, BoxHalfExtent);
				if (!FMath::IsFinite(BoxBoundary) || BoxBoundary <= 0.0f)
				{
					continue;
				}

				++Result.ValidDepthPixelCount;
				Result.MinClearanceRatio = FMath::Min(
					Result.MinClearanceRatio, RadialDepth / BoxBoundary);
				if (RadialDepth < BoxBoundary - InsideTolerance)
				{
					++Result.ViolatingPixelCount;
				}
			}
		}
	}

	Result.bCaptureSucceeded = true;
	Result.bIsClear = Result.ViolatingPixelCount == 0;
	if (Result.MinClearanceRatio == TNumericLimits<float>::Max())
	{
		Result.MinClearanceRatio = 0.0f;
	}
	return Result;
}
