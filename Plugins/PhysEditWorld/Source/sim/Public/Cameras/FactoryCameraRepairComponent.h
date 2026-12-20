#pragma once

#include "CoreMinimal.h"
#include "Cameras/FactoryCameraAdaptationPolicy.h"
#include "Components/ActorComponent.h"
#include "FactoryCameraRepairComponent.generated.h"

class ACharacter;
class UCameraComponent;
class USkeletalMeshComponent;
class UPoseableMeshComponent;
class FFactoryFPViewExtension;
class FSceneView;
class FJsonObject;

UCLASS()
class SIM_API UFactoryCameraRepairComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UFactoryCameraRepairComponent();
    bool Initialize(ACharacter* Character, const TArray<FName>& RequestedCameras);
    virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    void ConfigureView(FSceneView& View);
    bool HasStructuralFailure() const { return bStructuralFailure; }
    TSharedPtr<FJsonObject> BuildAdaptationMetadata() const;
private:
    FactoryCameraAdaptation::Metrics EvaluatePose(const FVector& Location, const FVector& Aim) const;
    void RepairExternalCamera(UCameraComponent* Camera, float DeltaTime);
    UPROPERTY() TObjectPtr<ACharacter> Character;
    UPROPERTY() TArray<TObjectPtr<UCameraComponent>> Cameras;
    UPROPERTY() TArray<TObjectPtr<USkeletalMeshComponent>> OriginalMeshes;
    UPROPERTY() TArray<TObjectPtr<UPoseableMeshComponent>> FPMeshes;
    TArray<FName> HeadBones;
    TArray<FVector> CurrentHeadPositions;
    TArray<FVector> CurrentVisibilityTargets;
    FVector CurrentAim = FVector::ZeroVector;
    TMap<FName, FTransform> CameraRelativeTransforms;
    TMap<FName, FVector> PreviousLocations;
    TMap<FName, FVector> PreviousAims;
    TMap<FName, TSharedPtr<FJsonObject>> AdaptationRecords;
    TMap<FName, int32> WarningTicks;
    TSharedPtr<FFactoryFPViewExtension, ESPMode::ThreadSafe> ViewExtension;
    TSet<FName> LoggedViews;
    // Only missing/invalid camera or FP mesh structure may fail the job.
    bool bStructuralFailure = false;
    bool bLoggedMeshAudit = false;
};
