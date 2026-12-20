#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "MonitorCameraActor.generated.h"

class APlayerController;
class UCameraComponent;
class USceneComponent;

UCLASS()
class SIM_API AMonitorCameraActor : public AActor
{
	GENERATED_BODY()

public:
	AMonitorCameraActor();

	void ApplyPlayerInput(APlayerController* PlayerController, float DeltaTime);
	void SyncToReferenceTransform(const FVector& Location, const FRotator& Rotation);

	UPROPERTY(EditAnywhere, Category="Monitor")
	float MoveSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, Category="Monitor")
	float LookSpeed = 0.12f;

	UPROPERTY(EditAnywhere, Category="Monitor")
	bool bInvertPitch = false;

	UPROPERTY(EditAnywhere, Category="Monitor")
	float MinPitch = -85.0f;

	UPROPERTY(EditAnywhere, Category="Monitor")
	float MaxPitch = 85.0f;

	UPROPERTY(VisibleAnywhere, Category="Monitor")
	TObjectPtr<USceneComponent> SceneRoot = nullptr;

	UPROPERTY(VisibleAnywhere, Category="Monitor")
	TObjectPtr<UCameraComponent> CameraComponent = nullptr;
};
