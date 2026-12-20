#include "Cameras/FactoryCameraRepairComponent.h"
#include "Cameras/FactoryRenderCamera.h"
#include "Cameras/FactoryFirstPersonMesh.h"
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PoseableMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/SpringArmComponent.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Rendering/SkeletalMeshRenderData.h"
#include "Rendering/SkinWeightVertexBuffer.h"

class FFactoryFPViewExtension : public FSceneViewExtensionBase
{
public:
    FFactoryFPViewExtension(const FAutoRegister& AutoRegister, UFactoryCameraRepairComponent* InOwner)
        : FSceneViewExtensionBase(AutoRegister), Owner(InOwner) {}
    virtual void SetupViewFamily(FSceneViewFamily&) override {}
    virtual void SetupView(FSceneViewFamily&, FSceneView& View) override
    {
        if (Owner.IsValid()) Owner->ConfigureView(View);
    }
    virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}
private:
    TWeakObjectPtr<UFactoryCameraRepairComponent> Owner;
};

UFactoryCameraRepairComponent::UFactoryCameraRepairComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PostUpdateWork;
}

bool UFactoryCameraRepairComponent::Initialize(ACharacter* InCharacter, const TArray<FName>& RequestedCameras)
{
    Character = InCharacter;
    TArray<UCameraComponent*> FoundCameras;
    Character->GetComponents(FoundCameras);
    static const TSet<FName> Names = {TEXT("FW_Camera"), TEXT("BK_Camera"), TEXT("LF_Camera"), TEXT("RT_Camera"),
        TEXT("FP_Camera"), TEXT("TP_Camera"), TEXT("FL_Camera"), TEXT("FR_Camera")};
    for (UCameraComponent* Camera : FoundCameras)
        if (Names.Contains(Camera->GetFName()) && RequestedCameras.Contains(Camera->GetFName()))
        {
            Cameras.Add(Camera);
            CameraRelativeTransforms.Add(Camera->GetFName(), Camera->GetRelativeTransform());
        }
    TArray<USpringArmComponent*> Arms;
    Character->GetComponents(Arms);
    for (USpringArmComponent* Arm : Arms) AddTickPrerequisiteComponent(Arm);

    TArray<USkeletalMeshComponent*> Meshes;
    Character->GetComponents(Meshes);
    for (USkeletalMeshComponent* Mesh : Meshes)
    {
        if (!Mesh->GetSkeletalMeshAsset() || !Mesh->IsVisible()) continue;
        Mesh->SetCastHiddenShadow(true);
        FName Head;
        for (FName Candidate : {FName(TEXT("neck_01")), FName(TEXT("neck")), FName(TEXT("Neck")), FName(TEXT("mixamorig:Neck")),
            FName(TEXT("head")), FName(TEXT("Head")), FName(TEXT("mixamorig:Head"))})
            if (Mesh->GetBoneIndex(Candidate) != INDEX_NONE) { Head = Candidate; break; }
        if (Head.IsNone())
        {
            UE_LOG(LogTemp, Error, TEXT("FactoryCameraRepair: no head bone on %s; refusing unverified FP mesh"), *Mesh->GetName());
            bStructuralFailure = true;
            return false;
        }
        UFactoryFirstPersonMesh* Copy = NewObject<UFactoryFirstPersonMesh>(Character);
        Copy->SetSkinnedAssetAndUpdate(Mesh->GetSkinnedAsset());
        Copy->SetupAttachment(Mesh);
        Copy->SetRelativeTransform(FTransform::Identity);
        Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Copy->SetCastShadow(false);
        for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i) Copy->SetMaterial(i, Mesh->GetMaterial(i));
        Copy->RegisterComponent();
        FName ActualHead;
        for (FName Name : {FName(TEXT("head")), FName(TEXT("Head")), FName(TEXT("mixamorig:Head"))})
            if (Mesh->GetBoneIndex(Name) != INDEX_NONE) { ActualHead = Name; break; }
        if (ActualHead.IsNone() || !Copy->InitializeBodyMask(ActualHead)) { bStructuralFailure = true; return false; }
        OriginalMeshes.Add(Mesh);
        FPMeshes.Add(Copy);
        HeadBones.Add(ActualHead);
        AddTickPrerequisiteComponent(Mesh);
        UE_LOG(LogTemp, Log, TEXT("FactoryCameraRepair: FP-only pose mesh | Source=%s | Head=%s"), *Mesh->GetName(), *Head.ToString());
        for (FName Bone = TEXT("head"); !Bone.IsNone(); Bone = Mesh->GetParentBone(Bone))
            UE_LOG(LogTemp, Log, TEXT("FactoryCameraRepair: head ancestry | Bone=%s"), *Bone.ToString());
        for (int32 i = 0; i < Mesh->GetNumMaterials(); ++i)
            UE_LOG(LogTemp, Log, TEXT("FactoryCameraRepair: material | Slot=%d | Name=%s"), i, *GetNameSafe(Mesh->GetMaterial(i)));
    }
    if (Cameras.Num() != RequestedCameras.Num() || Cameras.IsEmpty() || FPMeshes.IsEmpty()) { bStructuralFailure = true; return false; }
    ViewExtension = FSceneViewExtensions::NewExtension<FFactoryFPViewExtension>(this);
    return true;
}

void UFactoryCameraRepairComponent::ConfigureView(FSceneView& View)
{
    const AFactoryRenderCamera* Proxy = Cast<AFactoryRenderCamera>(View.ViewActor.Get());
    const bool bFP = Proxy && Proxy->GetWorld() == GetWorld() && Proxy->LogicalCameraName == TEXT("FP_Camera");
    // Never globally hide a bone on the original mesh: that would affect TP and the FP socket.
    for (int32 i = 0; i < FPMeshes.Num(); ++i)
    {
        if (bFP) View.HiddenPrimitives.Add(OriginalMeshes[i]->GetPrimitiveSceneId());
        else View.HiddenPrimitives.Add(FPMeshes[i]->GetPrimitiveSceneId());
        if (FParse::Param(FCommandLine::Get(), TEXT("FactoryFPNoClone")))
            View.HiddenPrimitives.Add(FPMeshes[i]->GetPrimitiveSceneId());
    }
    if (Proxy && !LoggedViews.Contains(Proxy->LogicalCameraName))
    {
        LoggedViews.Add(Proxy->LogicalCameraName);
        UE_LOG(LogTemp, Log, TEXT("FactoryCameraRepair: view visibility | Camera=%s | FPClone=%d"), *Proxy->LogicalCameraName.ToString(), bFP);
    }
}

FactoryCameraAdaptation::Metrics UFactoryCameraRepairComponent::EvaluatePose(const FVector& Location, const FVector& Aim) const
{
    FactoryCameraAdaptation::Metrics Metrics;
    Metrics.RootDistance = FVector::Dist(Location, Character->GetActorLocation());
    Metrics.HeadDistance = TNumericLimits<double>::Max();
    for (const FVector& HeadPosition : CurrentHeadPositions)
        Metrics.HeadDistance = FMath::Min(Metrics.HeadDistance, FVector::Dist(Location, HeadPosition));
    FCollisionQueryParams Params(SCENE_QUERY_STAT(FactoryCameraAdaptation), false, Character);
    Metrics.Overlaps += GetWorld()->OverlapBlockingTestByChannel(Location, FQuat::Identity,
        ECC_Camera, FCollisionShape::MakeSphere(12.f), Params) ? 1 : 0;
    Metrics.Overlaps += GetWorld()->OverlapBlockingTestByChannel(Location, FQuat::Identity,
        ECC_Visibility, FCollisionShape::MakeSphere(12.f), Params) ? 1 : 0;
    FHitResult Hit;
    Metrics.CameraSweepBlocked = GetWorld()->SweepSingleByChannel(Hit, Aim, Location,
        FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f), Params);
    // A single chest ray can be occluded by an interaction prop while the actor
    // is still visible. Score multiple current skeletal targets independently.
    Params.bTraceComplex = true;
    Metrics.TargetCount = CurrentVisibilityTargets.Num();
    Metrics.VisibleTargets = 0;
    for (const FVector& Target : CurrentVisibilityTargets)
        if (!GetWorld()->LineTraceSingleByChannel(Hit, Location, Target, ECC_Visibility, Params))
            ++Metrics.VisibleTargets;
    return Metrics;
}

void UFactoryCameraRepairComponent::RepairExternalCamera(UCameraComponent* Camera, float DeltaTime)
{
    using namespace FactoryCameraAdaptation;
    const FName Name = Camera->GetFName();
    const FVector Original = Camera->GetComponentLocation();
    USpringArmComponent* Arm = Cast<USpringArmComponent>(Camera->GetAttachParent());
    const FVector Desired = Arm ? Arm->GetUnfixedCameraPosition() : Original;
    const FVector Aim = CurrentAim;
    FVector NominalOffset = Desired - Aim;
    if (NominalOffset.IsNearlyZero()) NominalOffset = -Camera->GetForwardVector() * 180.f;
    const bool bHasPrevious = PreviousLocations.Contains(Name) && PreviousAims.Contains(Name);
    // Move the previous solution with the current actor; never blindly reuse a
    // world-space pose after the actor/obstacles have moved. Re-evaluate below.
    const FVector Previous = bHasPrevious
        ? PreviousLocations[Name] + Aim - PreviousAims[Name] : Original;
    const bool bAllowOrbit = Name == TEXT("TP_Camera") && FParse::Param(FCommandLine::Get(), TEXT("FactoryAllowTPOrbit"));
    const float SectorLimit = bAllowOrbit ? 90.f : 30.f;
    FVector BestLocation = Original;
    Metrics BestMetrics;
    double BestScore = TNumericLimits<double>::Max();
    bool bSelected = false;
    int32 Evaluated = 0;
    FString Strategy = TEXT("source");
    auto Consider = [&](const FVector& Location, const TCHAR* Label)
    {
        if (Evaluated >= MaxCandidateEvaluations || Location.ContainsNaN() || Aim.ContainsNaN()) return;
        const FVector Offset = Location - Aim;
        // Preserve the identity of FW/BK/LF/RT/FL/FR; no swapping or cross-sector collapse.
        if (Offset.SizeSquared2D() > 1.0 && NominalOffset.SizeSquared2D() > 1.0
            && FMath::Abs(FMath::FindDeltaAngleDegrees(NominalOffset.Rotation().Yaw, Offset.Rotation().Yaw)) > SectorLimit + .01f) return;
        ++Evaluated;
        const Metrics Quality = EvaluatePose(Location, Aim);
        const double Cost = Score(Quality, FVector::Dist(Location, Desired),
            bHasPrevious ? FVector::Dist(Location, Previous) : 0.0);
        if (FMath::IsFinite(Cost) && Cost < BestScore)
        {
            bSelected = true;
            BestScore = Cost;
            BestLocation = Location;
            BestMetrics = Quality;
            Strategy = Label;
        }
    };
    auto ConsiderTransition = [&](const FVector& Target)
    {
        if (!bHasPrevious || Previous.ContainsNaN() || Target.ContainsNaN()) return;
        const FVector Smooth = FMath::Lerp(Previous, Target, FMath::Clamp(DeltaTime * 6.f, 0.f, 1.f));
        const FVector Start = PreviousLocations[Name];
        FCollisionQueryParams Params(SCENE_QUERY_STAT(FactoryCameraTransition), false, Character);
        FHitResult Hit;
        const bool bBlocked = GetWorld()->SweepSingleByChannel(Hit, Start, Smooth,
            FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f), Params);
        Params.bTraceComplex = true;
        if (!bBlocked && !GetWorld()->LineTraceSingleByChannel(Hit, Start, Smooth, ECC_Visibility, Params))
            Consider(Smooth, TEXT("smooth_revalidated"));
    };
    Consider(Original, TEXT("source"));
    Consider(Desired, TEXT("nominal"));
    if (bHasPrevious)
    {
        Consider(Previous, TEXT("previous_revalidated"));
        // A graded path back to nominal framing avoids sticking forever to an
        // old repair. This interpolated candidate is evaluated, never applied blindly.
        ConsiderTransition(Desired);
    }
    TArray<float> YawOffsets = {0.f, 7.5f, -7.5f, 15.f, -15.f, 22.5f, -22.5f, 30.f, -30.f};
    if (bAllowOrbit)
        YawOffsets.Append({45.f, -45.f, 60.f, -60.f, 75.f, -75.f, 90.f, -90.f});
    if (!bSelected || RiskCost(BestMetrics) > 0.0 || BestMetrics.RootDistance < 180.0)
    {
        // Bounded search, including closer framing for narrow rooms. Pick the
        // best finite result even if every candidate has some residual issue.
        for (float Height : {0.f, 30.f, -30.f, 60.f, -60.f, 90.f, -90.f, 120.f, -120.f})
        for (float Angle : YawOffsets)
        for (float Radius : {300.f, 240.f, 180.f, 140.f, 100.f, 70.f})
        {
            const FVector Offset = (NominalOffset.GetSafeNormal() * Radius).RotateAngleAxis(Angle, FVector::UpVector);
            Consider(Aim + Offset + FVector(0, 0, Height), TEXT("search"));
        }
    }
    if (bSelected) ConsiderTransition(BestLocation);
    const bool bHasCandidate = bSelected;
    if (bHasCandidate)
    {
        // Source framing keeps its original rotation. Adapted poses aim at the
        // animated torso; logical name, FOV, aspect ratio and FP are untouched.
        if (Strategy != TEXT("source"))
            Camera->SetWorldLocationAndRotation(BestLocation, (Aim - BestLocation).Rotation());
        PreviousLocations.Add(Name, BestLocation);
        PreviousAims.Add(Name, Aim);
    }
    const bool bWarning = !bHasCandidate || RiskCost(BestMetrics) > 0.0;
    auto Record = MakeShared<FJsonObject>();
    Record->SetStringField(TEXT("camera"), Name.ToString());
    Record->SetStringField(TEXT("strategy"), bHasCandidate ? Strategy : TEXT("source_unresolved"));
    Record->SetBoolField(TEXT("warning"), bWarning);
    Record->SetBoolField(TEXT("candidate_available"), bHasCandidate);
    Record->SetNumberField(TEXT("candidates_evaluated"), Evaluated);
    Record->SetNumberField(TEXT("root_distance_cm"), bHasCandidate ? BestMetrics.RootDistance : 0.0);
    Record->SetNumberField(TEXT("head_distance_cm"), bHasCandidate ? BestMetrics.HeadDistance : 0.0);
    Record->SetNumberField(TEXT("overlap_channels"), bHasCandidate ? BestMetrics.Overlaps : 0);
    Record->SetNumberField(TEXT("visible_targets"), bHasCandidate ? BestMetrics.VisibleTargets : 0);
    Record->SetNumberField(TEXT("target_count"), BestMetrics.TargetCount);
    Record->SetBoolField(TEXT("camera_sweep_blocked"), bHasCandidate && BestMetrics.CameraSweepBlocked);
    Record->SetBoolField(TEXT("tp_orbit_enabled"), bAllowOrbit);
    const FVector Actual = Camera->GetComponentLocation();
    if (!Actual.ContainsNaN())
    {
        auto Position = MakeShared<FJsonObject>();
        Position->SetNumberField(TEXT("x"), Actual.X);
        Position->SetNumberField(TEXT("y"), Actual.Y);
        Position->SetNumberField(TEXT("z"), Actual.Z);
        Record->SetObjectField(TEXT("position"), Position);
    }
    AdaptationRecords.Add(Name, Record);
    if (bWarning && (++WarningTicks.FindOrAdd(Name) == 1 || WarningTicks[Name] % 300 == 0))
        UE_LOG(LogTemp, Warning, TEXT("FactoryCameraAdaptation: best-effort view | Camera=%s | Strategy=%s | Evaluated=%d | Render continues; see camera_adaptation.jsonl"),
            *Name.ToString(), *Strategy, Evaluated);
}

TSharedPtr<FJsonObject> UFactoryCameraRepairComponent::BuildAdaptationMetadata() const
{
    auto Root = MakeShared<FJsonObject>();
    Root->SetStringField(TEXT("policy"), TEXT("best_effort_v1"));
    Root->SetBoolField(TEXT("camera_quality_rejection_enabled"), false);
    TArray<TSharedPtr<FJsonValue>> Records;
    // Stable camera order makes diagnostics reproducible.
    for (const UCameraComponent* Camera : Cameras)
        if (const auto* Record = AdaptationRecords.Find(Camera->GetFName()))
            Records.Add(MakeShared<FJsonValueObject>(*Record));
    Root->SetArrayField(TEXT("cameras"), Records);
    return Root;
}

void UFactoryCameraRepairComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(DeltaTime, TickType, TickFunction);
    if (!Character || bStructuralFailure) return;
    for (int32 i = 0; i < FPMeshes.Num(); ++i)
    {
        FPMeshes[i]->CopyPoseFromSkeletalComponent(OriginalMeshes[i]);
        const int32 HeadIndex = FPMeshes[i]->GetBoneIndex(HeadBones[i]);
        if (!FPMeshes[i]->BoneSpaceTransforms.IsValidIndex(HeadIndex)) { bStructuralFailure = true; return; }
        FPMeshes[i]->MarkRefreshTransformDirty();
        FPMeshes[i]->RefreshBoneTransforms();
        if (!bLoggedMeshAudit && FParse::Param(FCommandLine::Get(), TEXT("FactoryFPDiagnostics")))
        {
            USkeletalMeshComponent* Mesh = OriginalMeshes[i];
            const auto* RenderData = Mesh->GetSkeletalMeshRenderData();
            FSkinWeightVertexBuffer* Weights = Mesh->GetSkinWeightBuffer(0);
            UCameraComponent* FP = nullptr;
            for (UCameraComponent* Camera : Cameras) if (Camera->GetFName() == TEXT("FP_Camera")) FP = Camera;
            if (RenderData && Weights && FP)
            {
                const auto& LOD = RenderData->LODRenderData[0];
                TArray<FMatrix44f> RefToLocals;
                Mesh->GetCurrentRefToLocalMatrices(RefToLocals, 0);
                TMap<FName, int32> NearBones;
                for (const auto& Section : LOD.RenderSections)
                for (uint32 Vertex = Section.BaseVertexIndex; Vertex < Section.BaseVertexIndex + Section.NumVertices; ++Vertex)
                {
                    const FVector Local(USkinnedMeshComponent::GetSkinnedVertexPosition(Mesh, Vertex, LOD, *Weights, RefToLocals));
                    const FVector Offset = Mesh->GetComponentTransform().TransformPosition(Local) - FP->GetComponentLocation();
                    if (Offset.Size() > 70.f || FVector::DotProduct(Offset, FP->GetForwardVector()) < 0.f) continue;
                    uint16 BestWeight = 0; int32 BestBone = INDEX_NONE;
                    for (uint32 Influence = 0; Influence < Weights->GetMaxBoneInfluences(); ++Influence)
                    {
                        const uint16 Weight = Weights->GetBoneWeight(Vertex, Influence);
                        const uint32 Bone = Weights->GetBoneIndex(Vertex, Influence);
                        if (Weight > BestWeight && Section.BoneMap.IsValidIndex(Bone))
                        { BestWeight = Weight; BestBone = Section.BoneMap[Bone]; }
                    }
                    if (BestBone != INDEX_NONE) ++NearBones.FindOrAdd(Mesh->GetBoneName(BestBone));
                }
                for (const auto& Pair : NearBones)
                    UE_LOG(LogTemp, Log, TEXT("FactoryCameraRepair: FP foreground weights | Bone=%s | Vertices=%d"), *Pair.Key.ToString(), Pair.Value);
                UE_LOG(LogTemp, Log, TEXT("FactoryCameraRepair: mask scale | Bone=%s | Scale=%s"), *HeadBones[i].ToString(),
                    *FPMeshes[i]->GetComponentSpaceTransforms()[HeadIndex].GetScale3D().ToString());
            }
        }
    }
    bLoggedMeshAudit = true;
    CurrentHeadPositions.Reset();
    for (int32 i = 0; i < OriginalMeshes.Num(); ++i)
        CurrentHeadPositions.Add(OriginalMeshes[i]->GetBoneLocation(HeadBones[i]));
    CurrentAim = Character->GetActorLocation() + FVector(0, 0, 50.f);
    // Prefer animated skeletal targets to a fixed capsule-space chest ray.
    if (!OriginalMeshes.IsEmpty())
        for (FName Bone : {FName(TEXT("spine_03")), FName(TEXT("spine_02")), FName(TEXT("Spine2")), FName(TEXT("mixamorig:Spine2"))})
            if (OriginalMeshes[0]->GetBoneIndex(Bone) != INDEX_NONE)
            { CurrentAim = OriginalMeshes[0]->GetBoneLocation(Bone); break; }
    CurrentVisibilityTargets = {CurrentAim, CurrentAim - FVector(0, 0, 30.f),
        CurrentAim + Character->GetActorRightVector() * 22.f,
        CurrentAim - Character->GetActorRightVector() * 22.f};
    if (!CurrentHeadPositions.IsEmpty()) CurrentVisibilityTargets.Add(CurrentHeadPositions[0]);
    for (UCameraComponent* Camera : Cameras)
    {
        if (Camera->GetFName() == TEXT("FP_Camera"))
        {
            continue;
        }
        Camera->SetRelativeTransform(CameraRelativeTransforms[Camera->GetFName()]);
        RepairExternalCamera(Camera, DeltaTime);
    }
}

void UFactoryCameraRepairComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    ViewExtension.Reset();
    for (UPoseableMeshComponent* Mesh : FPMeshes) if (Mesh) Mesh->DestroyComponent();
    Super::EndPlay(Reason);
}
