#include "Animation/LowGravityAnimAutoInjectorSubsystem.h"

#include "Animation/LowGravityAnimTunerComponent.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "Engine/World.h"

bool ULowGravityAnimAutoInjectorSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// Disabled: controller-level runtime tuning is the single source of truth.
	return false;
}

void ULowGravityAnimAutoInjectorSubsystem::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	if (!bLoggedStartup)
	{
		bLoggedStartup = true;
		UE_LOG(LogTemp, Log, TEXT("LowGravityAutoInjector: subsystem active in world '%s'."), *World->GetName());
	}

	AccumulatorSeconds += FMath::Max(DeltaTime, 0.0f);
	if (AccumulatorSeconds < InjectIntervalSeconds)
	{
		return;
	}
	AccumulatorSeconds = 0.0f;

	int32 InjectedCount = 0;
	int32 CharacterCount = 0;
	for (TActorIterator<ACharacter> It(World); It; ++It)
	{
		ACharacter* Character = *It;
		if (!IsValid(Character))
		{
			continue;
		}
		++CharacterCount;

		if (Character->FindComponentByClass<ULowGravityAnimTunerComponent>())
		{
			continue;
		}

		ULowGravityAnimTunerComponent* NewComp = NewObject<ULowGravityAnimTunerComponent>(
			Character,
			ULowGravityAnimTunerComponent::StaticClass(),
			TEXT("LowGravityAnimTunerAuto"));
		if (!NewComp)
		{
			continue;
		}

		Character->AddInstanceComponent(NewComp);
		NewComp->RegisterComponent();
		++InjectedCount;
	}

	if (InjectedCount > 0)
	{
		UE_LOG(LogTemp, Log, TEXT("LowGravityAutoInjector: injected tuner into %d character(s)."), InjectedCount);
	}
	else if (CharacterCount == 0)
	{
		UE_LOG(LogTemp, Verbose, TEXT("LowGravityAutoInjector: no characters found in world '%s'."), *World->GetName());
	}
}

TStatId ULowGravityAnimAutoInjectorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(ULowGravityAnimAutoInjectorSubsystem, STATGROUP_Tickables);
}
