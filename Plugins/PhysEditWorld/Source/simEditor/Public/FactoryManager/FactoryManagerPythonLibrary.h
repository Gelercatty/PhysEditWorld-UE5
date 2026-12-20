#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "FactoryManagerPythonLibrary.generated.h"

class ACharacter;

USTRUCT(BlueprintType)
struct SIMEDITOR_API FFactoryHeadlessSceneRequest
{
	GENERATED_BODY()

	/** Optional generated class path, for example /Game/ThirdPerson/Blueprints/BP_ThirdPersonCharacter.BP_ThirdPersonCharacter_C. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	FString CharacterClassPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	FTransform CharacterTransform = FTransform::Identity;

	/** Reuse a compatible character already present in the level before spawning one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bReuseExistingCharacter = true;

	/**
	 * Remove the previous Factory-managed/replay character and spawn a fresh
	 * CharacterClassPath instance. Other NPC characters are preserved.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bReplaceExistingCharacter = false;

	/** Apply CharacterTransform even when an existing character is reused. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bApplyCharacterTransform = true;

	/** Replay mode disables Auto Possess Player and ensures an input replayer exists. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bReplayMode = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bEnsureReplayBatchController = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bEnsurePhysicsController = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bEnsureCaptureController = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="FactoryManager|Headless")
	bool bEnsurePostProcessVolume = false;
};

USTRUCT(BlueprintType)
struct SIMEDITOR_API FFactoryHeadlessSceneResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	bool bSuccess = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	FString SceneID;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	FString LevelPackagePath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	FString CharacterObjectPath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	int32 ReplacedCharacterCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	FString ReplayControllerObjectPath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	FString PhysicsControllerObjectPath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Headless")
	FString Message;
};

USTRUCT(BlueprintType)
struct SIMEDITOR_API FFactoryGenerationBoundsExportResult
{
	GENERATED_BODY()

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Bounds")
	bool bSuccess = false;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Bounds")
	int32 RegionCount = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Bounds")
	FString LevelPackagePath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Bounds")
	FString AbsoluteJsonPath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Bounds")
	FString RelativeJsonPath;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="FactoryManager|Bounds")
	FString Message;
};

/**
 * UI-free FactoryManager entry points. Unreal Python exposes these functions as
 * unreal.FactoryManagerPythonLibrary.initialize_current_level(...).
 */
UCLASS()
class SIMEDITOR_API UFactoryManagerPythonLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="FactoryManager|Headless")
	static FFactoryHeadlessSceneResult InitializeCurrentLevel(const FFactoryHeadlessSceneRequest& Request);

	UFUNCTION(BlueprintPure, Category="FactoryManager|Headless")
	static FString GetCurrentLevelPackagePath();

	/** Python: unreal.FactoryManagerPythonLibrary.export_current_level_generation_bounds(). */
	UFUNCTION(BlueprintCallable, Category="FactoryManager|Bounds")
	static FFactoryGenerationBoundsExportResult ExportCurrentLevelGenerationBounds();

	UFUNCTION(BlueprintPure, Category="FactoryManager|Bounds")
	static FString GetCurrentLevelGenerationBoundsJsonPath();
};
