#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "StaticSceneCollisionLibrary.generated.h"


USTRUCT(BlueprintType)
struct SIM_API FStaticCollisionPrepResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	bool bSucceeded = false;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 ScannedStaticMeshComponents = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 PreparedStaticMeshComponents = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 UniqueBodySetups = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 RebuiltBodySetups = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 MissingTriangleCollision = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 HiddenComponentsSkipped = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 WpoComponents = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 TranslucentComponents = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	float ElapsedSeconds = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	TArray<FString> MissingTriangleExamples;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	FString Error;
};


USTRUCT(BlueprintType)
struct SIM_API FPlacementTraceResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	bool bHit = false;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	FVector Normal = FVector::UpVector;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	float Distance = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	FString ActorLabel;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	FString ComponentName;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	FString StaticMeshPath;
};


USTRUCT(BlueprintType)
struct SIM_API FPlacementBoxResult
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	bool bIsClear = false;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	int32 BlockingHitCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	TArray<FString> Blockers;

	UPROPERTY(BlueprintReadOnly, Category = "Placement Collision")
	FString Error;
};


/**
 * Builds a query-only, per-triangle collision representation for every visible
 * static mesh in the loaded world.  ECC_GameTraceChannel1 is reserved as the
 * PlacementProbe trace channel by Config/DefaultEngine.ini.
 */
UCLASS()
class SIM_API UStaticSceneCollisionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Placement Collision",
		meta = (WorldContext = "WorldContextObject"))
	static FStaticCollisionPrepResult PrepareWorld(
		UObject* WorldContextObject,
		bool bIncludeHidden = false,
		bool bForceRebuildPhysicsMeshes = true);

	UFUNCTION(BlueprintCallable, Category = "Placement Collision",
		meta = (WorldContext = "WorldContextObject"))
	static FPlacementTraceResult Trace(
		UObject* WorldContextObject,
		FVector Start,
		FVector End);

	UFUNCTION(BlueprintCallable, Category = "Placement Collision",
		meta = (WorldContext = "WorldContextObject"))
	static FPlacementBoxResult TestBox(
		UObject* WorldContextObject,
		FVector Center,
		FVector HalfExtent,
		float SweepDistance = 2.0f);

	UFUNCTION(BlueprintCallable, Category = "Placement Collision",
		meta = (WorldContext = "WorldContextObject"))
	static FPlacementBoxResult TestSphereSweep(
		UObject* WorldContextObject,
		FVector Start,
		FVector End,
		float Radius = 25.0f);
};
