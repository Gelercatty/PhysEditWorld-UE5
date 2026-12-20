#pragma once

#include "Widgets/SCompoundWidget.h"

class UInputRecorderComponent;
class UInputReplayerComponent;

// Quick Start only touches the temporary player in its own Play In Editor session.
class SPhysEditWorld : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SPhysEditWorld) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);
	virtual ~SPhysEditWorld() override;
	bool CanClose() const { return State == EState::Idle; }

private:
	enum class EState { Idle, Starting, Recording, Replaying, Finishing };
	EState State = EState::Idle;
	bool bPreview = false;
	bool bSaveRequested = false;
	FString Scene, Latest, Status;
	double RequestedAt = 0;
	FDelegateHandle FrameHandle;
	TWeakObjectPtr<UInputRecorderComponent> Recorder;
	TWeakObjectPtr<UInputReplayerComponent> Replayer;
	FString Folder() const;
	void Refresh();
	bool Ready() const;
	FReply Start(bool bReplay);
	FReply Save();
	void Frame();
	void Finish(const FString& Message);
};
