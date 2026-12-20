#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Input/FInputFrame.h"
#include "InputRecorderComponent.generated.h"

class UEnhancedInputComponent;
class UInputAction;
class UInputMappingContext;
struct FInputActionInstance;

USTRUCT(BlueprintType)
struct FInputRecordingContextRegistration
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input Recording")
	TObjectPtr<UInputMappingContext> MappingContext = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input Recording")
	int32 ReplayPriority = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input Recording")
	bool bRecordContext = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input Recording")
	bool bApplyContextDuringReplay = true;
};

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class SIM_API UInputRecorderComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UInputRecorderComponent();

	UFUNCTION(BlueprintCallable, Category="DataCapture")
	void StartRecording();

	UFUNCTION(BlueprintCallable, Category="DataCapture")
	void StopAndSave(const FString& SceneID);

	UFUNCTION(BlueprintCallable, Category="Input Recording")
	void RebuildRegisteredInputActions();

	UFUNCTION(BlueprintPure, Category="Input Recording")
	bool IsRecording() const;

	UFUNCTION(BlueprintPure, Category="Input Recording")
	float GetRecordingElapsedSeconds() const;

	bool HasRecordedActions() const { return !InputFrames.IsEmpty(); }

	UFUNCTION(BlueprintPure, Category="Input Recording")
	float GetLastSavedRecordingDurationSeconds() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input Recording")
	TArray<FInputRecordingContextRegistration> RegisteredMappingContexts;

	UPROPERTY(BlueprintReadOnly, Category="Input Recording")
	FString LastSavedRecordingPath;

	UPROPERTY(BlueprintReadOnly, Category="Input Recording")
	float LastSavedRecordingDurationSeconds = 0.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	struct FRecordedActionRegistration
	{
		const UInputAction* Action = nullptr;
		FString ActionName;
		FString ActionAssetPath;
		TArray<FString> KeyNames;
		TArray<FString> ContextAssetPaths;
		TArray<int32> ContextPriorities;
		bool bApplyContextsOnReplay = false;
	};

	void RefreshActionBindings();
	void RemoveActionBindings();
	UEnhancedInputComponent* ResolveEnhancedInputComponent() const;
	void HandleRecordedActionEvent(const FInputActionInstance& ActionInstance);
	FString BuildCSV(float InTerminalTimeSeconds, bool bAppendTerminalMarker) const;

	bool bIsRecording = false;
	TArray<FInputFrame> InputFrames;
	FTransform RecordedInitialPlayerTransform = FTransform::Identity;
	FRotator RecordedInitialControlRotation = FRotator::ZeroRotator;
	bool bHasRecordedInitialControlRotation = false;
	double RecordingStartTimeSeconds = 0.0;
	int32 CurrentFrameIndex = 0;
	TWeakObjectPtr<UEnhancedInputComponent> BoundInput;
	TArray<uint32> BindingHandles;
	TMap<const UInputAction*, FRecordedActionRegistration> RecordedActionRegistrations;
};
