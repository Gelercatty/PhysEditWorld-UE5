#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Input/FInputFrame.h"
#include "InputReplayerComponent.generated.h"

class UEnhancedInputLocalPlayerSubsystem;
class UInputMappingContext;
class USpringArmComponent;

UCLASS(ClassGroup=(Custom), meta=(BlueprintSpawnableComponent))
class SIM_API UInputReplayerComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UInputReplayerComponent();

	UFUNCTION(BlueprintCallable, Category="DataCapture")
	bool LoadFromCSV(const FString& FilePath);

	UFUNCTION(BlueprintCallable, Category="DataCapture")
	void StartReplay();

	UFUNCTION(BlueprintCallable, Category="DataCapture")
	void StopReplay();

	bool GetCurrentReplayFrame(FInputFrame& OutFrame) const;
	void ConsumeAppliedReplayFrames(TArray<FInputFrame>& OutFrames);

	FString GetLoadedSequenceId() const;
	float GetCurrentReplayTimeSeconds() const;
	float GetLoadedReplayDurationSeconds() const;
	bool HasLoadedReplayTerminalMarker() const;

	UPROPERTY(BlueprintReadOnly, Category="DataCapture")
	bool bIsReplaying = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="DataCapture")
	bool bApplyLoadedMappingContextsOnReplay = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="DataCapture")
	bool bDisableSpringArmLagOnReplayStart = true;

protected:
	virtual void TickComponent(float DeltaTime, ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

private:
	bool LoadActionTimelineCSV(const FString& FileContent);
	UEnhancedInputLocalPlayerSubsystem* ResolveInputSubsystem() const;
	void ActivateLoadedContexts();
	void DeactivateLoadedContexts();
	void ApplyReplayFrame(const FInputFrame& Frame);
	void ApplyNoLagCameraStart();
	void RestoreSpringArmLagSettings();

	TArray<FInputFrame> InputFrames;
	int32 CurrentFrameIndex = 0;
	float CurrentReplayTimeSeconds = 0.0f;
	int32 DebugLoggedFrameCount = 0;
	FInputFrame LastAppliedFrame;
	bool bHasLastAppliedFrame = false;
	TArray<FInputFrame> RecentlyAppliedFrames;
	FString LoadedSequenceId;
	TArray<TObjectPtr<UInputMappingContext>> ActiveReplayContexts;
	bool bHasLoadedInitialPlayerTransform = false;
	FTransform LoadedInitialPlayerTransform = FTransform::Identity;
	bool bHasLoadedInitialControlRotation = false;
	FRotator LoadedInitialControlRotation = FRotator::ZeroRotator;
	float LoadedReplayDurationSeconds = 0.0f;
	bool bHasLoadedReplayTerminalMarker = false;
	TArray<TWeakObjectPtr<USpringArmComponent>> TweakedSpringArms;
	TArray<bool> CachedSpringArmCameraLag;
	TArray<bool> CachedSpringArmRotationLag;
};
