#include "SimGameMode.h"
#include "Animation/LowGravityAnimTunerComponent.h"
#include "Controllers/ActionSequenceCaptureController.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"

ASimGameMode::ASimGameMode()
{
}

void ASimGameMode::BeginPlay()
{
	Super::BeginPlay();

	bool bFoundExisting = false;
	for (TActorIterator<AActionSequenceCaptureController> It(GetWorld()); It; ++It)
	{
		bFoundExisting = true;
		UE_LOG(LogTemp, Log, TEXT("SimGameMode: reuse existing ActionSequenceCaptureController"));
		break;
	}

	if (!bFoundExisting)
	{
		GetWorld()->SpawnActor<AActionSequenceCaptureController>();
		UE_LOG(LogTemp, Log, TEXT("SimGameMode: auto spawned ActionSequenceCaptureController"));
	}

	InjectLowGravityTuners();
	GetWorldTimerManager().SetTimer(
		LowGravityInjectTimerHandle,
		this,
		&ASimGameMode::InjectLowGravityTuners,
		1.0f,
		true,
		1.0f);
}

void ASimGameMode::InjectLowGravityTuners()
{
	if (!GetWorld())
	{
		return;
	}

	int32 InjectedCount = 0;
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Character = *It;
		if (!IsValid(Character))
		{
			continue;
		}

		ULowGravityAnimTunerComponent* Existing = Character->FindComponentByClass<ULowGravityAnimTunerComponent>();
		if (Existing)
		{
			continue;
		}

		ULowGravityAnimTunerComponent* NewComp = NewObject<ULowGravityAnimTunerComponent>(
			Character,
			ULowGravityAnimTunerComponent::StaticClass(),
			TEXT("LowGravityAnimTunerRuntime"));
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
		UE_LOG(LogTemp, Log, TEXT("SimGameMode: injected LowGravityAnimTunerComponent into %d character(s)."), InjectedCount);
	}
}
