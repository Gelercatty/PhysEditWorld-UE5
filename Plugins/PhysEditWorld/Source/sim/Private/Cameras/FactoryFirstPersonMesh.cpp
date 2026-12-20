#include "Cameras/FactoryFirstPersonMesh.h"

bool UFactoryFirstPersonMesh::InitializeBodyMask(FName HeadBone)
{
    CollapseBone = GetBoneIndex(TEXT("pelvis"));
    if (CollapseBone == INDEX_NONE) return false;
    // Astronaut collar/helmet-looking foreground geometry is weighted to
    // spine_03 (not head). Mask that torso chain in this FP-only copy.
    for (FName Bone = HeadBone; !Bone.IsNone(); Bone = GetParentBone(Bone))
    {
        const int32 Index = GetBoneIndex(Bone);
        if (Index != INDEX_NONE) MaskedBones.AddUnique(Index);
        if (Index == CollapseBone) break;
    }
    for (int32 Index = 0; Index < GetNumBones(); ++Index)
        if (BoneIsChildOf(GetBoneName(Index), HeadBone)) MaskedBones.AddUnique(Index);
    return !MaskedBones.IsEmpty();
}

void UFactoryFirstPersonMesh::RefreshBoneTransforms(FActorComponentTickFunction* TickFunction)
{
    Super::RefreshBoneTransforms(TickFunction);
    if (MaskedBones.IsEmpty() || !BoneSpaceTransforms.IsValidIndex(CollapseBone)) return;
    // Rebuild unmodified component-space pose first. Masking LOCAL spine scale
    // would also erase its child arms; component-space masking preserves limbs.
    FillComponentSpaceTransforms();
    TArray<FTransform>& Transforms = GetEditableComponentSpaceTransforms();
    const FVector Collapse = Transforms[CollapseBone].GetTranslation();
    for (int32 Index : MaskedBones)
    {
        if (!Transforms.IsValidIndex(Index)) continue;
        Transforms[Index].SetScale3D(FVector::ZeroVector);
        Transforms[Index].SetTranslation(Collapse);
    }
    FinalizeBoneTransform();
    UpdateBounds();
    MarkRenderTransformDirty();
    MarkRenderDynamicDataDirty();
}
