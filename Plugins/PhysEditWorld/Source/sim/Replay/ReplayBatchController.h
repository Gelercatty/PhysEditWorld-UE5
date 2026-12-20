#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Replay/ReplayEntry.h"
#include "Templates/UniquePtr.h"
#include "ReplayBatchController.generated.h"

class FArchive;
struct FInputFrame;
class ACharacter;
class AMonitorCameraActor;
class APlayerController;
class APhysicsSettingsController;
class UInputReplayerComponent;
class UInputRecorderComponent;

UCLASS()
class SIM_API AReplayBatchController : public AActor
{
	GENERATED_BODY()

public:
	AReplayBatchController();

	UPROPERTY(EditAnywhere, Category="Replay")
	TArray<FReplayEntry> ReplayQueue;

	UPROPERTY(EditAnywhere, Category="Replay")
	bool bAutoAdvance = true;

	UPROPERTY(EditAnywhere, Category="Replay")
	bool bReplayEnabled = true;

	UPROPERTY(EditAnywhere, Category="Replay|Recording")
	bool bRecordRawSequenceData = false;

	UPROPERTY(EditAnywhere, Category="Monitor")
	float MonitorMoveSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, Category="Monitor")
	float MonitorLookSpeed = 0.12f;

	UPROPERTY(EditAnywhere, Category="Monitor")
	bool bMonitorInvertPitch = false;

	UFUNCTION(BlueprintCallable, Category="Replay")
	void StartBatchReplay();

	UFUNCTION(BlueprintCallable, Category="Replay")
	bool StartReplayFromCsv(const FString& InCsvPath);

	void SetRawSequenceOutputPathOverride(const FString& InOutputPath);
	void FinishRawSequenceRecording();

 protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaTime) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void StartNextReplay();
	void OnYPressed();
	void OnUPressed();
	void OnMPressed();
	void StartRawSequenceRecording(const FString& FullCsvPath);
	void RecordRawSequenceFrame(float DeltaTime);
	void FinalizeRawSequenceRecording();
	FString BuildRawSequenceHeader() const;
	FString BuildRawSequenceRow(const FInputFrame& InputFrame, const ACharacter* Character, float DeltaTime) const;
	FString BuildRawSequenceRecordId();
	FString SanitizeFileNamePart(const FString& InValue) const;
	void EnsureMonitorCamera();
	void ApplyMonitorCameraTuning();
	void UpdateMonitorCamera(float DeltaTime);
	AActor* ResolveReplayViewTarget() const;
	void ResetReplayCharacterToSpawn() const;
	void SetMonitorViewActive(bool bEnableMonitorView);
	void UpdateViewportOverlay() const;

	int32 CurrentIndex = -1;
	bool bBatchRunning = false;
	bool bRawSequenceRecordingActive = false;
	int32 RawSequenceRecordCounter = 0;
	bool bMonitorViewActive = true;

	UPROPERTY()
	UInputReplayerComponent* ReplayerComp = nullptr;

	UPROPERTY()
	UInputRecorderComponent* RecorderComp = nullptr;

	UPROPERTY()
	APhysicsSettingsController* PhysicsSettingsController = nullptr;

	UPROPERTY()
	AMonitorCameraActor* MonitorCamera = nullptr;

	UPROPERTY()
	APlayerController* CachedPlayerController = nullptr;

	FVector SpawnLocation;
	FRotator SpawnRotation;
	TUniquePtr<FArchive> RawSequenceWriter;
	FString ActiveReplayCsvPath;
	FString ActiveRawSequencePath;
	FString RawSequenceOutputPathOverride;
};
