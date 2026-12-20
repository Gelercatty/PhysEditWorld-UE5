#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "LowGravityAnimAutoInjectorSubsystem.generated.h"

UCLASS()
class SIM_API ULowGravityAnimAutoInjectorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;
	virtual bool IsTickableInEditor() const override { return true; }

private:
	float AccumulatorSeconds = 0.0f;
	float InjectIntervalSeconds = 1.0f;
	bool bLoggedStartup = false;
};
