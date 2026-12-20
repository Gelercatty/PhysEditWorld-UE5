#include "FactoryManager/FactoryManagerSettings.h"

UFactoryManagerSettings::UFactoryManagerSettings()
{
	RenderOutputMode = EFactoryRenderOutputMode::RGB;
	CameraConfigJsonPath = TEXT("None");
	PhysicalAsset.Names = TEXT("default_config");
	PhysicalConfigJsonPath = TEXT("default_config.json");
	PhysicsPresetImportRootPath = TEXT("/Game/Physics/GeneratedPresets");
	CurrentLevelRecordedDurationText = TEXT("00:00:00");
}
