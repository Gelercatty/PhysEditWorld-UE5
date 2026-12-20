#include "ReplayCapture/ReplayTrajectoryCaptureBootstrap.h"

#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "ReplayCapture/ReplayTrajectoryCaptureRunner.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void FReplayTrajectoryCaptureBootstrap::Startup()
{
	FString PlanPath;
	bCaptureRequested = FParse::Value(
		FCommandLine::Get(),
		TEXT("ReplayTrajectoryPlan="),
		PlanPath);

	if (!bCaptureRequested)
	{
		return;
	}

	PlanPath = FPaths::ConvertRelativePathToFull(PlanPath);
	FString PlanJson;
	TSharedPtr<FJsonObject> PlanObject;
	if (!FFileHelper::LoadFileToString(PlanJson, *PlanPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(PlanJson), PlanObject)
		|| !PlanObject.IsValid())
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: bootstrap could not read plan %s"), *PlanPath);
		bCaptureRequested = false;
		return;
	}

	FString ExpectedLevelPath;
	if (!PlanObject->TryGetStringField(TEXT("level_path"), ExpectedLevelPath)
		|| ExpectedLevelPath.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: plan has no level_path %s"), *PlanPath);
		bCaptureRequested = false;
		return;
	}
	ExpectedLevelPackageName = FPackageName::ObjectPathToPackageName(ExpectedLevelPath);

	WorldInitializationHandle = FWorldDelegates::OnPostWorldInitialization.AddRaw(
		this,
		&FReplayTrajectoryCaptureBootstrap::HandlePostWorldInitialization);

	UE_LOG(LogTemp, Display, TEXT("ReplayCapture: bootstrap enabled | Plan=%s | ExpectedLevel=%s"),
		*PlanPath,
		*ExpectedLevelPackageName);
}

void FReplayTrajectoryCaptureBootstrap::Shutdown()
{
	if (WorldInitializationHandle.IsValid())
	{
		FWorldDelegates::OnPostWorldInitialization.Remove(WorldInitializationHandle);
		WorldInitializationHandle.Reset();
	}

	StartedWorld.Reset();
}

void FReplayTrajectoryCaptureBootstrap::HandlePostWorldInitialization(
	UWorld* World,
	const UWorld::InitializationValues InitializationValues)
{
	if (!bCaptureRequested || !World || !World->IsGameWorld() || StartedWorld.IsValid())
	{
		return;
	}

	const FString WorldPackageName = World->GetOutermost()->GetName();
	if (!WorldPackageName.Equals(ExpectedLevelPackageName, ESearchCase::CaseSensitive))
	{
		UE_LOG(LogTemp, Verbose, TEXT("ReplayCapture: ignoring game world %s; expected %s"),
			*WorldPackageName,
			*ExpectedLevelPackageName);
		return;
	}

	FActorSpawnParameters SpawnParameters;
	SpawnParameters.Name = TEXT("ReplayTrajectoryCaptureRunner");
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	if (World->SpawnActor<AReplayTrajectoryCaptureRunner>(
		AReplayTrajectoryCaptureRunner::StaticClass(),
		FVector::ZeroVector,
		FRotator::ZeroRotator,
		SpawnParameters))
	{
		StartedWorld = World;
		UE_LOG(LogTemp, Display, TEXT("ReplayCapture: runner spawned in %s"), *World->GetName());
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("ReplayCapture: failed to spawn runner in %s"), *World->GetName());
	}
}
