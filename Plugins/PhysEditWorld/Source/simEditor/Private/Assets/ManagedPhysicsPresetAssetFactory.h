#pragma once

#include "CoreMinimal.h"
#include "Factories/Factory.h"
#include "ManagedPhysicsPresetAssetFactory.generated.h"

UCLASS()
class SIMEDITOR_API UManagedPhysicsPresetAssetFactory : public UFactory
{
	GENERATED_BODY()

public:
	UManagedPhysicsPresetAssetFactory();

	virtual UObject* FactoryCreateNew(
		UClass* Class,
		UObject* InParent,
		FName Name,
		EObjectFlags Flags,
		UObject* Context,
		FFeedbackContext* Warn) override;

	virtual bool ShouldShowInNewMenu() const override;
	virtual uint32 GetMenuCategories() const override;
};
