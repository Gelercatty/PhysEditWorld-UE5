#include "Placement/StaticSceneCollisionLibrary.h"

#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodySetup.h"
#include "RHI.h"


namespace StaticSceneCollision
{
	static constexpr ECollisionChannel PlacementChannel = ECC_GameTraceChannel1;

	static UWorld* ResolveWorld(UObject* WorldContextObject)
	{
		return GEngine
			? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull)
			: nullptr;
	}

	static FString ActorDisplayName(const AActor* Actor)
	{
		if (!Actor)
		{
			return FString();
		}
#if WITH_EDITOR
		return Actor->GetActorLabel();
#else
		return Actor->GetName();
#endif
	}

	static bool IsComponentVisible(const UStaticMeshComponent* Component)
	{
		if (!Component || !Component->IsVisible())
		{
			return false;
		}
		const AActor* Owner = Component->GetOwner();
		return !Component->bHiddenInGame && (!Owner || !Owner->IsHidden());
	}

	static FString MeshPath(const UStaticMeshComponent* Component)
	{
		const UStaticMesh* Mesh = Component ? Component->GetStaticMesh() : nullptr;
		return Mesh ? Mesh->GetPathName() : FString();
	}
}


FStaticCollisionPrepResult UStaticSceneCollisionLibrary::PrepareWorld(
	UObject* WorldContextObject,
	bool bIncludeHidden,
	bool bForceRebuildPhysicsMeshes)
{
	using namespace StaticSceneCollision;

	FStaticCollisionPrepResult Result;
	const double StartSeconds = FPlatformTime::Seconds();
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World)
	{
		Result.Error = TEXT("Unable to resolve world");
		return Result;
	}

	TArray<UStaticMeshComponent*> Components;
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TInlineComponentArray<UStaticMeshComponent*> ActorComponents;
		It->GetComponents(ActorComponents);
		for (UStaticMeshComponent* Component : ActorComponents)
		{
			++Result.ScannedStaticMeshComponents;
			if (!Component || !Component->GetStaticMesh())
			{
				continue;
			}
			if (!bIncludeHidden && !IsComponentVisible(Component))
			{
				++Result.HiddenComponentsSkipped;
				continue;
			}
			Components.Add(Component);
		}
	}

	TSet<UBodySetup*> ProcessedBodySetups;
	for (UStaticMeshComponent* Component : Components)
	{
		UStaticMesh* Mesh = Component->GetStaticMesh();
		if (!Mesh)
		{
			continue;
		}

		bool bUsesWpo = false;
		bool bUsesTranslucency = false;
		for (int32 MaterialIndex = 0; MaterialIndex < Component->GetNumMaterials(); ++MaterialIndex)
		{
			UMaterialInterface* Material = Component->GetMaterial(MaterialIndex);
			if (!Material)
			{
				continue;
			}
			bUsesWpo |= Material->IsUsingWorldPositionOffset_Concurrent(GMaxRHIShaderPlatform);
			const EBlendMode BlendMode = Material->GetBlendMode();
			bUsesTranslucency |= BlendMode != BLEND_Opaque && BlendMode != BLEND_Masked;
		}
		Result.WpoComponents += bUsesWpo ? 1 : 0;
		Result.TranslucentComponents += bUsesTranslucency ? 1 : 0;

		UBodySetup* BodySetup = Component->GetBodySetup();
		if (!BodySetup)
		{
			Mesh->CreateBodySetup();
			BodySetup = Component->GetBodySetup();
		}
		if (!BodySetup)
		{
			++Result.MissingTriangleCollision;
			if (Result.MissingTriangleExamples.Num() < 32)
			{
				Result.MissingTriangleExamples.Add(Mesh->GetPathName());
			}
			continue;
		}

		if (!ProcessedBodySetups.Contains(BodySetup))
		{
			ProcessedBodySetups.Add(BodySetup);
			++Result.UniqueBodySetups;
			if (!Mesh->ContainsPhysicsTriMeshData(true))
			{
				++Result.MissingTriangleCollision;
				if (Result.MissingTriangleExamples.Num() < 32)
				{
					Result.MissingTriangleExamples.Add(Mesh->GetPathName());
				}
				continue;
			}

			BodySetup->bNeverNeedsCookedCollisionData = false;
			BodySetup->CollisionTraceFlag = CTF_UseComplexAsSimple;
			if (bForceRebuildPhysicsMeshes)
			{
				BodySetup->InvalidatePhysicsData();
				BodySetup->CreatePhysicsMeshes();
				++Result.RebuiltBodySetups;
			}
			else if (!BodySetup->bCreatedPhysicsMeshes)
			{
				BodySetup->CreatePhysicsMeshes();
			}
		}

		Component->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Component->SetCollisionObjectType(ECC_WorldStatic);
		Component->SetCollisionResponseToChannel(PlacementChannel, ECR_Block);
		Component->RecreatePhysicsState();
		++Result.PreparedStaticMeshComponents;
	}

	// Landscapes and other already-collidable static primitives do not need a
	// triangle recook, but must answer the dedicated placement channel.
	for (TActorIterator<AActor> It(World); It; ++It)
	{
		TInlineComponentArray<UPrimitiveComponent*> PrimitiveComponents;
		It->GetComponents(PrimitiveComponents);
		for (UPrimitiveComponent* Component : PrimitiveComponents)
		{
			if (!Component || Component->IsA<UStaticMeshComponent>())
			{
				continue;
			}
			const FString ClassName = Component->GetClass()->GetName();
			if (ClassName.Contains(TEXT("Landscape")) || ClassName.Contains(TEXT("Heightfield")))
			{
				Component->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
				Component->SetCollisionResponseToChannel(PlacementChannel, ECR_Block);
				Component->RecreatePhysicsState();
			}
		}
	}

	Result.bSucceeded = true;
	Result.ElapsedSeconds = static_cast<float>(FPlatformTime::Seconds() - StartSeconds);
	return Result;
}


FPlacementTraceResult UStaticSceneCollisionLibrary::Trace(
	UObject* WorldContextObject,
	FVector Start,
	FVector End)
{
	using namespace StaticSceneCollision;

	FPlacementTraceResult Result;
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World)
	{
		return Result;
	}

	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlacementProbeTrace), true);
	Params.bTraceComplex = true;
	Params.bReturnFaceIndex = true;
	FHitResult Hit;
	if (!World->LineTraceSingleByChannel(Hit, Start, End, PlacementChannel, Params))
	{
		return Result;
	}

	Result.bHit = true;
	Result.Location = Hit.ImpactPoint;
	Result.Normal = Hit.ImpactNormal;
	Result.Distance = Hit.Distance;
	Result.ActorLabel = ActorDisplayName(Hit.GetActor());
	Result.ComponentName = Hit.GetComponent() ? Hit.GetComponent()->GetName() : FString();
	Result.StaticMeshPath = MeshPath(Cast<UStaticMeshComponent>(Hit.GetComponent()));
	return Result;
}


FPlacementBoxResult UStaticSceneCollisionLibrary::TestBox(
	UObject* WorldContextObject,
	FVector Center,
	FVector HalfExtent,
	float SweepDistance)
{
	using namespace StaticSceneCollision;

	FPlacementBoxResult Result;
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World)
	{
		Result.Error = TEXT("Unable to resolve world");
		return Result;
	}

	HalfExtent.X = FMath::Max(HalfExtent.X, 1.0f);
	HalfExtent.Y = FMath::Max(HalfExtent.Y, 1.0f);
	HalfExtent.Z = FMath::Max(HalfExtent.Z, 1.0f);
	SweepDistance = FMath::Max(SweepDistance, 0.1f);

	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlacementProbeBox), true);
	Params.bTraceComplex = true;
	Params.bFindInitialOverlaps = true;
	TArray<FHitResult> Hits;
	World->SweepMultiByChannel(
		Hits,
		Center + FVector(0.0f, 0.0f, SweepDistance),
		Center,
		FQuat::Identity,
		PlacementChannel,
		FCollisionShape::MakeBox(HalfExtent),
		Params);

	TSet<FString> UniqueBlockers;
	for (const FHitResult& Hit : Hits)
	{
		if (!Hit.bBlockingHit && !Hit.bStartPenetrating)
		{
			continue;
		}
		const FString Label = ActorDisplayName(Hit.GetActor());
		const FString ComponentName = Hit.GetComponent() ? Hit.GetComponent()->GetName() : FString();
		UniqueBlockers.Add(Label + TEXT("/") + ComponentName);
	}
	Result.Blockers = UniqueBlockers.Array();
	Result.Blockers.Sort();
	Result.BlockingHitCount = Result.Blockers.Num();
	Result.bIsClear = Result.BlockingHitCount == 0;
	return Result;
}


FPlacementBoxResult UStaticSceneCollisionLibrary::TestSphereSweep(
	UObject* WorldContextObject,
	FVector Start,
	FVector End,
	float Radius)
{
	using namespace StaticSceneCollision;

	FPlacementBoxResult Result;
	UWorld* World = ResolveWorld(WorldContextObject);
	if (!World)
	{
		Result.Error = TEXT("Unable to resolve world");
		return Result;
	}

	Radius = FMath::Max(Radius, 1.0f);
	FCollisionQueryParams Params(SCENE_QUERY_STAT(PlacementProbeSphere), true);
	Params.bTraceComplex = true;
	Params.bFindInitialOverlaps = true;
	TArray<FHitResult> Hits;
	World->SweepMultiByChannel(
		Hits,
		Start,
		End,
		FQuat::Identity,
		PlacementChannel,
		FCollisionShape::MakeSphere(Radius),
		Params);

	TSet<FString> UniqueBlockers;
	for (const FHitResult& Hit : Hits)
	{
		if (!Hit.bBlockingHit && !Hit.bStartPenetrating)
		{
			continue;
		}
		const FString Label = ActorDisplayName(Hit.GetActor());
		const FString ComponentName = Hit.GetComponent() ? Hit.GetComponent()->GetName() : FString();
		UniqueBlockers.Add(Label + TEXT("/") + ComponentName);
	}
	Result.Blockers = UniqueBlockers.Array();
	Result.Blockers.Sort();
	Result.BlockingHitCount = Result.Blockers.Num();
	Result.bIsClear = Result.BlockingHitCount == 0;
	return Result;
}
