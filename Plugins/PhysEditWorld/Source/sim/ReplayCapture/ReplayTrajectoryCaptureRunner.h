#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Input/FInputFrame.h"
#include "ReplayCapture/ReplayTrajectoryCaptureTypes.h"
#include "Templates/UniquePtr.h"
#include "ReplayTrajectoryCaptureRunner.generated.h"

class ACharacter;
class APlayerController;
class FArchive;
class UInputReplayerComponent;

UCLASS(NotBlueprintable, Transient)
class SIM_API AReplayTrajectoryCaptureRunner final : public AActor
{
	GENERATED_BODY()

public:
	AReplayTrajectoryCaptureRunner();

protected:
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class ECaptureState : uint8
	{
		WaitingForTarget,
		ReadyForSequence,
		Replaying,
		Finished
	};

	bool LoadPlan();
	bool ParsePlanJson(const FString& JsonText, FString& OutError);
	bool ResolveReplayTarget();
	ACharacter* SpawnReplayCharacter();
	UInputReplayerComponent* EnsureReplayerComponent(ACharacter* CharacterOwner) const;
	void DisableInteractiveReplayControllers();
	void StartNextSequence();
	bool StartSequence(const FReplayTrajectoryCaptureSequence& Sequence);
	void ConsumeAppliedInputs();
	void WriteTrajectorySample(float DeltaSeconds);
	void FinishCurrentSequence(const FString& Status, const FString& Message);
	void FinishRun(bool bSuccess, const FString& Message);
	void WriteRunStatus(const FString& State, const FString& Message) const;
	bool CloseTrajectoryWriter(bool bCommitOutput);
	FString BuildTrajectoryHeader() const;
	FString BuildTrajectoryRow(float DeltaSeconds) const;
	FString BuildTrajectoryPath(const FReplayTrajectoryCaptureSequence& Sequence, int32 SequenceIndex) const;
	FString SanitizeFileNamePart(const FString& Value) const;
	FString CsvEscape(const FString& Value) const;
	void AppendUtf8(const FString& Text);

	FReplayTrajectoryCapturePlan Plan;
	TArray<FReplayTrajectoryCaptureResult> Results;
	ECaptureState State = ECaptureState::WaitingForTarget;
	int32 CurrentSequenceIndex = -1;
	int64 CurrentSampleCount = 0;
	double TargetWaitSeconds = 0.0;
	double ObservedDeltaSum = 0.0;
	double ObservedDeltaMin = TNumericLimits<double>::Max();
	double ObservedDeltaMax = 0.0;
	FString PlanPath;
	FString CurrentTrajectoryPath;
	FString CurrentPartialTrajectoryPath;
	TUniquePtr<FArchive> TrajectoryWriter;

	UPROPERTY()
	UInputReplayerComponent* Replayer = nullptr;

	UPROPERTY()
	ACharacter* Character = nullptr;

	UPROPERTY()
	APlayerController* PlayerController = nullptr;

	FVector CurrentMoveValue = FVector::ZeroVector;
	FVector CurrentLookValue = FVector::ZeroVector;
	float CurrentJumpValue = 0.0f;
	FInputFrame LastAppliedInputFrame;
	bool bHasLastAppliedInputFrame = false;
	int32 AppliedEventCountThisSample = 0;
	FString AppliedActionsThisSample;
	bool bAttemptedCharacterSpawn = false;
};
