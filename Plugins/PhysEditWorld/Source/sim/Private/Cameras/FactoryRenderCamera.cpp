#include "Cameras/FactoryRenderCamera.h"
#include "Camera/CameraComponent.h"

void AFactoryRenderCamera::InitializeIdentity(FName Name)
{
    LogicalCameraName = Name;
    Tags.AddUnique(TEXT("FactoryRenderProxy"));
    Tags.AddUnique(FName(*(TEXT("FactoryLogical:") + Name.ToString())));
    // Keep the native CameraComponent name: renaming default subobjects breaks
    // Sequencer's instance-template duplication. Metadata reads LogicalCameraName.
#if WITH_EDITOR
    SetActorLabel(TEXT("DFCam_") + Name.ToString());
#endif
}
