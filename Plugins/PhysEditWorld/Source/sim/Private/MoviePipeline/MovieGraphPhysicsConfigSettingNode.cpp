#include "MoviePipeline/MovieGraphPhysicsConfigSettingNode.h"

#include "UObject/UnrealType.h"
#include "Physics/ManagedPhysicsConfigJson.h"

UMovieGraphPhysicsConfigSettingNode::UMovieGraphPhysicsConfigSettingNode()
{
	SyncOverrideFlags();
}

FString UMovieGraphPhysicsConfigSettingNode::ResolvePhysicsConfigJsonPath() const
{
	return FManagedPhysicsConfigJson::ResolveConfigPath(PhysicsConfigJsonPath);
}

void UMovieGraphPhysicsConfigSettingNode::PostLoad()
{
	Super::PostLoad();
	SyncOverrideFlags();
}

#if WITH_EDITOR
void UMovieGraphPhysicsConfigSettingNode::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	SyncOverrideFlags();
}
#endif

void UMovieGraphPhysicsConfigSettingNode::SyncOverrideFlags()
{
	// These settings are authored as explicit graph settings, so they should always flatten
	// with their current values instead of falling back to the class defaults.
	bOverride_PhysicsConfigJsonPath = true;
}

#if WITH_EDITOR
FText UMovieGraphPhysicsConfigSettingNode::GetNodeTitle(const bool bGetDescriptive) const
{
	return NSLOCTEXT("MovieGraphPhysicsConfigSettingNode", "NodeTitle", "Physics Config");
}

FText UMovieGraphPhysicsConfigSettingNode::GetMenuCategory() const
{
	return NSLOCTEXT("MovieGraphPhysicsConfigSettingNode", "MenuCategory", "Settings");
}

FLinearColor UMovieGraphPhysicsConfigSettingNode::GetNodeTitleColor() const
{
	return FLinearColor(0.20f, 0.56f, 0.30f);
}
#endif
