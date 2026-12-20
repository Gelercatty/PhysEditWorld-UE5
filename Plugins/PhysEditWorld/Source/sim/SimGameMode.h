#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "TimerManager.h"
#include "SimGameMode.generated.h"

UCLASS()
class SIM_API ASimGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ASimGameMode();

protected:
	virtual void BeginPlay() override;

private:
	/** Periodically inject runtime low-gravity tuner into spawned characters. */
	void InjectLowGravityTuners();

	FTimerHandle LowGravityInjectTimerHandle;
};
