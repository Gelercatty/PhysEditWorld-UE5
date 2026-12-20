#include "Assets/ManagedPhysicsPresetAssetFactory.h"

#include "AssetTypeCategories.h"
#include "Physics/ManagedPhysicsPresetAsset.h"

UManagedPhysicsPresetAssetFactory::UManagedPhysicsPresetAssetFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UManagedPhysicsPresetAsset::StaticClass();
}

UObject* UManagedPhysicsPresetAssetFactory::FactoryCreateNew(
	UClass* Class,
	UObject* InParent,
	FName Name,
	EObjectFlags Flags,
	UObject* Context,
	FFeedbackContext* Warn)
{
	return NewObject<UManagedPhysicsPresetAsset>(InParent, Class, Name, Flags | RF_Transactional);
}

bool UManagedPhysicsPresetAssetFactory::ShouldShowInNewMenu() const
{
	return true;
}

uint32 UManagedPhysicsPresetAssetFactory::GetMenuCategories() const
{
	return EAssetTypeCategories::Misc;
}
