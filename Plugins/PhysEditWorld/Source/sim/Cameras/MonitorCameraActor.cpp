#include "Cameras/MonitorCameraActor.h"

#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

AMonitorCameraActor::AMonitorCameraActor()
{
	PrimaryActorTick.bCanEverTick = false;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);

	CameraComponent = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	CameraComponent->SetupAttachment(SceneRoot);
}

void AMonitorCameraActor::ApplyPlayerInput(APlayerController* PlayerController, float DeltaTime)
{
	if (!PlayerController || DeltaTime <= 0.0f)
	{
		return;
	}

	FVector MovementInput = FVector::ZeroVector;
	if (PlayerController->IsInputKeyDown(EKeys::W))
	{
		MovementInput.X += 1.0f;
	}
	if (PlayerController->IsInputKeyDown(EKeys::S))
	{
		MovementInput.X -= 1.0f;
	}
	if (PlayerController->IsInputKeyDown(EKeys::D))
	{
		MovementInput.Y += 1.0f;
	}
	if (PlayerController->IsInputKeyDown(EKeys::A))
	{
		MovementInput.Y -= 1.0f;
	}
	if (PlayerController->IsInputKeyDown(EKeys::E))
	{
		MovementInput.Z += 1.0f;
	}
	if (PlayerController->IsInputKeyDown(EKeys::Q))
	{
		MovementInput.Z -= 1.0f;
	}

	if (!MovementInput.IsNearlyZero())
	{
		MovementInput = MovementInput.GetClampedToMaxSize(1.0f);

		const FRotator CurrentRotation = GetActorRotation();
		const FVector Forward = FRotationMatrix(FRotator(0.0f, CurrentRotation.Yaw, 0.0f)).GetUnitAxis(EAxis::X);
		const FVector Right = FRotationMatrix(FRotator(0.0f, CurrentRotation.Yaw, 0.0f)).GetUnitAxis(EAxis::Y);
		const FVector WorldOffset = ((Forward * MovementInput.X) + (Right * MovementInput.Y) + (FVector::UpVector * MovementInput.Z)) * MoveSpeed * DeltaTime;
		AddActorWorldOffset(WorldOffset, true);
	}

	float MouseDeltaX = 0.0f;
	float MouseDeltaY = 0.0f;
	PlayerController->GetInputMouseDelta(MouseDeltaX, MouseDeltaY);

	if (!FMath::IsNearlyZero(MouseDeltaX) || !FMath::IsNearlyZero(MouseDeltaY))
	{
		FRotator NewRotation = GetActorRotation();
		NewRotation.Yaw += MouseDeltaX * LookSpeed;
		const float PitchDirection = bInvertPitch ? 1.0f : -1.0f;
		NewRotation.Pitch = FMath::ClampAngle(NewRotation.Pitch + (MouseDeltaY * LookSpeed * PitchDirection), MinPitch, MaxPitch);
		NewRotation.Roll = 0.0f;
		SetActorRotation(NewRotation);
	}
}

void AMonitorCameraActor::SyncToReferenceTransform(const FVector& Location, const FRotator& Rotation)
{
	SetActorLocationAndRotation(Location, Rotation);
}
