#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"

class FReplayTrajectoryCaptureBootstrap
{
public:
	void Startup();
	void Shutdown();

private:
	void HandlePostWorldInitialization(UWorld* World, const UWorld::InitializationValues InitializationValues);

	FDelegateHandle WorldInitializationHandle;
	TWeakObjectPtr<UWorld> StartedWorld;
	FString ExpectedLevelPackageName;
	bool bCaptureRequested = false;
};
