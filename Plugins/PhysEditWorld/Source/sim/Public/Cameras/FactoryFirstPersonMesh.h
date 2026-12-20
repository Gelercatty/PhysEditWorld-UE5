#pragma once

#include "CoreMinimal.h"
#include "Components/PoseableMeshComponent.h"
#include "FactoryFirstPersonMesh.generated.h"

/** FP-only body copy: hide head/torso without collapsing animated arms or legs. */
UCLASS()
class SIM_API UFactoryFirstPersonMesh : public UPoseableMeshComponent
{
    GENERATED_BODY()
public:
    bool InitializeBodyMask(FName HeadBone);
    virtual void RefreshBoneTransforms(FActorComponentTickFunction* TickFunction = nullptr) override;
private:
    TArray<int32> MaskedBones;
    int32 CollapseBone = INDEX_NONE;
};
