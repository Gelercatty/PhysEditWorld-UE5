#pragma once

#include "CoreMinimal.h"
#include "Graph/MovieGraphNode.h"
#include "MovieGraphPhysicsConfigSettingNode.generated.h"

UCLASS(BlueprintType)
class SIM_API UMovieGraphPhysicsConfigSettingNode : public UMovieGraphSettingNode
{
	GENERATED_BODY()

public:
	UMovieGraphPhysicsConfigSettingNode();

	UPROPERTY(BlueprintReadWrite, Category="Overrides")
	uint8 bOverride_PhysicsConfigJsonPath : 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Physics", meta=(EditCondition="bOverride_PhysicsConfigJsonPath"))
	FString PhysicsConfigJsonPath;

	UFUNCTION(BlueprintPure, Category="Physics")
	FString ResolvePhysicsConfigJsonPath() const;

	virtual EMovieGraphBranchRestriction GetBranchRestriction() const override { return EMovieGraphBranchRestriction::Globals; }

	virtual void PostLoad() override;

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

#if WITH_EDITOR
	virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	virtual FText GetMenuCategory() const override;
	virtual FLinearColor GetNodeTitleColor() const override;
#endif

private:
	void SyncOverrideFlags();
};
