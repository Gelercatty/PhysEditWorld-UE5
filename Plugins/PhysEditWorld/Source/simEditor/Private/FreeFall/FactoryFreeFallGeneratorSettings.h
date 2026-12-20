#pragma once

#include "CoreMinimal.h"
#include "Engine/EngineTypes.h"
#include "UObject/Object.h"
#include "FactoryFreeFallGeneratorSettings.generated.h"

class ACharacter;

UCLASS()
class SIMEDITOR_API UFactoryFreeFallGeneratorSettings : public UObject
{
	GENERATED_BODY()

public:
	UFactoryFreeFallGeneratorSettings();

	UPROPERTY(VisibleAnywhere, Category="Workflow")
	FString SceneID;

	UPROPERTY(EditAnywhere, Category="Reference")
	TSoftObjectPtr<ACharacter> TargetCharacter;

	UPROPERTY(EditAnywhere, Category="Grid")
	bool bUseTargetAsGridCenter = true;

	UPROPERTY(EditAnywhere, Category="Grid", meta=(EditCondition="!bUseTargetAsGridCenter"))
	FVector2D GridCenterXY = FVector2D::ZeroVector;

	UPROPERTY(EditAnywhere, Category="Grid", meta=(ClampMin="1.0"))
	float SpawnHeightZ = 2000.0f;

	UPROPERTY(EditAnywhere, Category="Grid", meta=(DisplayName="Randomize Z Offset"))
	bool bRandomizeZOffset = false;

	UPROPERTY(EditAnywhere, Category="Grid", meta=(EditCondition="bRandomizeZOffset", DisplayName="Random Z Offset Range"))
	FVector2D RandomZOffsetRange = FVector2D(-100.0f, 100.0f);

	UPROPERTY(EditAnywhere, Category="Grid", meta=(ClampMin="1.0"))
	float GridSizeX = 2000.0f;

	UPROPERTY(EditAnywhere, Category="Grid", meta=(ClampMin="1.0"))
	float GridSizeY = 2000.0f;

	UPROPERTY(EditAnywhere, Category="Grid", meta=(ClampMin="1.0"))
	float GridSpacing = 200.0f;

	UPROPERTY(EditAnywhere, Category="Filtering", meta=(ClampMin="0"))
	int32 EdgeCullCells = 1;

	UPROPERTY(EditAnywhere, Category="Filtering", meta=(ClampMin="0.0"))
	float CollisionHalfExtentXY = 45.0f;

	UPROPERTY(EditAnywhere, Category="Filtering", meta=(ClampMin="0.0"))
	float CollisionHalfHeight = 120.0f;

	UPROPERTY(EditAnywhere, Category="Filtering")
	TEnumAsByte<ECollisionChannel> CollisionChannel = ECC_Pawn;

	UPROPERTY(EditAnywhere, Category="Output", meta=(ClampMin="0.001"))
	float DurationSeconds = 5.0f;

	UPROPERTY(EditAnywhere, Category="Output", meta=(ClampMin="0"))
	int32 MaxSamples = 0;

	UPROPERTY(EditAnywhere, Category="Output")
	int32 RandomSeed = 1337;

	UPROPERTY(EditAnywhere, Category="Output")
	bool bShuffleSamples = true;

	UPROPERTY(EditAnywhere, Category="Output")
	FString OutputNamePrefix = TEXT("FreeFall");

	UPROPERTY(EditAnywhere, Category="View", meta=(ClampMin="-89.0", ClampMax="89.0"))
	float InitialPitchDegrees = 0.0f;

	UPROPERTY(EditAnywhere, Category="Preview", meta=(DisplayName="Show Persistent Preview"))
	bool bShowPreview = true;

	UPROPERTY(VisibleAnywhere, Category="Result")
	int32 LastTotalCandidateCount = 0;

	UPROPERTY(VisibleAnywhere, Category="Result")
	int32 LastEdgeRejectedCount = 0;

	UPROPERTY(VisibleAnywhere, Category="Result")
	int32 LastCollisionRejectedCount = 0;

	UPROPERTY(VisibleAnywhere, Category="Result")
	int32 LastGeneratedCsvCount = 0;

	UPROPERTY(VisibleAnywhere, Category="Result")
	FString LastOutputDirectory;

	UPROPERTY(VisibleAnywhere, Category="Result")
	FString LastStatusMessage;
};
