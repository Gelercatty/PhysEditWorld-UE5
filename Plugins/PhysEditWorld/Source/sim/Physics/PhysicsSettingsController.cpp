#include "Physics/PhysicsSettingsController.h"

#include "Physics/ManagedPhysicsPresetAsset.h"
#include "GameFramework/WorldSettings.h"

APhysicsSettingsController::APhysicsSettingsController()
{
	PrimaryActorTick.bCanEverTick = false;
}

void APhysicsSettingsController::ApplyPhysicsSettings(const FManagedPhysicsSettings& InSettings)
{
	CurrentSettings = InSettings;

	if (AWorldSettings* WorldSettings = GetWorld() ? GetWorld()->GetWorldSettings() : nullptr)
	{
		const float PreviousGravityZ = WorldSettings->WorldGravityZ;
		const bool bPreviousWorldGravitySet = WorldSettings->bWorldGravitySet;
		WorldSettings->bWorldGravitySet = true;
		WorldSettings->WorldGravityZ = -980.0f * CurrentSettings.GravityMultiplier;
		UE_LOG(LogTemp, Log, TEXT("PhysicsSettingsController: world gravity updated | PrevSet=%s | PrevZ=%.3f | NewSet=%s | NewZ=%.3f"),
			bPreviousWorldGravitySet ? TEXT("true") : TEXT("false"),
			PreviousGravityZ,
			WorldSettings->bWorldGravitySet ? TEXT("true") : TEXT("false"),
			WorldSettings->WorldGravityZ);
	}
	else
	{
		UE_LOG(LogTemp, Warning, TEXT("PhysicsSettingsController: no WorldSettings available while applying gravity %.3fG"), CurrentSettings.GravityMultiplier);
	}

	UE_LOG(LogTemp, Log, TEXT("PhysicsSettingsController: applied physics settings (gravity %.3fG)"), CurrentSettings.GravityMultiplier);
}

void APhysicsSettingsController::ApplyPhysicsPreset(const UManagedPhysicsPresetAsset* PresetAsset)
{
	if (!PresetAsset)
	{
		UE_LOG(LogTemp, Warning, TEXT("PhysicsSettingsController: preset asset is null"));
		return;
	}

	ApplyPhysicsSettings(PresetAsset->Settings);
}

void APhysicsSettingsController::SetGraphics(const FManagedPhysicsSettings& InSettings)
{
	ApplyPhysicsSettings(InSettings);
}

void APhysicsSettingsController::SetGraphicsFromPreset(const UManagedPhysicsPresetAsset* PresetAsset)
{
	ApplyPhysicsPreset(PresetAsset);
}
