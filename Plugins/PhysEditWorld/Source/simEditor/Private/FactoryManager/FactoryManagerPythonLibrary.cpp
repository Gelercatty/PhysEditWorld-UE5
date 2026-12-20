#include "FactoryManager/FactoryManagerPythonLibrary.h"

#include "FactoryManager/FactoryGenerationBoundsJson.h"

#include "Controllers/ActionSequenceCaptureController.h"
#include "Editor.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/WorldSettings.h"
#include "Input/InputReplayerComponent.h"
#include "Misc/PackageName.h"
#include "Physics/PhysicsSettingsController.h"
#include "Replay/ReplayBatchController.h"

namespace FactoryManagerPython
{
	static UWorld* GetEditorWorld()
	{
		if (!GEditor)
		{
			return nullptr;
		}

		for (const FWorldContext& Context : GEditor->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::Editor && IsValid(Context.World()) && !Context.World()->bIsTearingDown)
			{
				return Context.World();
			}
		}

		UWorld* World = GEditor->GetEditorWorldContext().World();
		return IsValid(World) && !World->bIsTearingDown ? World : nullptr;
	}

	template <typename TActorType>
	static TActorType* FindFirstActor(UWorld* World)
	{
		TArray<TActorType*> Candidates;
		for (TActorIterator<TActorType> It(World); It; ++It)
		{
			if (IsValid(*It) && !It->IsActorBeingDestroyed())
			{
				Candidates.Add(*It);
			}
		}
		Candidates.Sort([](const TActorType& Left, const TActorType& Right)
		{
			return Left.GetPathName() < Right.GetPathName();
		});
		return Candidates.IsEmpty() ? nullptr : Candidates[0];
	}

	template <typename TActorType>
	static TActorType* FindOrSpawnActor(UWorld* World, const TCHAR* Label)
	{
		if (TActorType* Existing = FindFirstActor<TActorType>(World))
		{
			return Existing;
		}

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		TActorType* Spawned = World->SpawnActor<TActorType>(TActorType::StaticClass(), FTransform::Identity, SpawnParameters);
		if (Spawned)
		{
			Spawned->SetActorLabel(Label);
		}
		return Spawned;
	}

	template <typename TComponentType>
	static TComponentType* EnsureComponent(AActor* Owner)
	{
		if (TComponentType* Existing = Owner ? Owner->FindComponentByClass<TComponentType>() : nullptr)
		{
			return Existing;
		}
		if (!Owner)
		{
			return nullptr;
		}

		Owner->Modify();
		TComponentType* Component = NewObject<TComponentType>(Owner, TComponentType::StaticClass(), NAME_None, RF_Transactional);
		Owner->AddInstanceComponent(Component);
		Component->OnComponentCreated();
		Component->RegisterComponent();
		return Component;
	}

	static UClass* ResolveCharacterClass(UWorld* World, const FString& ClassPath, FString& OutError)
	{
		if (!ClassPath.TrimStartAndEnd().IsEmpty())
		{
			UClass* CharacterClass = LoadClass<ACharacter>(nullptr, *ClassPath.TrimStartAndEnd());
			if (!CharacterClass)
			{
				OutError = FString::Printf(TEXT("Unable to load character class: %s"), *ClassPath);
				return nullptr;
			}
			return CharacterClass;
		}

		if (AWorldSettings* WorldSettings = World->GetWorldSettings())
		{
			if (const AGameModeBase* GameModeCDO = WorldSettings->DefaultGameMode
				? WorldSettings->DefaultGameMode->GetDefaultObject<AGameModeBase>()
				: nullptr)
			{
				UClass* PawnClass = GameModeCDO->DefaultPawnClass;
				if (PawnClass && PawnClass->IsChildOf(ACharacter::StaticClass()))
				{
					return PawnClass;
				}
			}
		}

		return nullptr;
	}

	static bool IsFactoryManagedCharacter(const ACharacter* Character)
	{
		return Character
			&& (Character->GetActorLabel().Equals(TEXT("FactoryManagedCharacter"), ESearchCase::IgnoreCase)
				|| Character->FindComponentByClass<UInputReplayerComponent>() != nullptr);
	}

	static ACharacter* ResolveCharacter(
		UWorld* World,
		const FFactoryHeadlessSceneRequest& Request,
		FString& OutError,
		int32& OutReplacedCharacterCount)
	{
		OutReplacedCharacterCount = 0;
		UClass* RequestedClass = nullptr;
		if (!Request.CharacterClassPath.TrimStartAndEnd().IsEmpty())
		{
			RequestedClass = ResolveCharacterClass(World, Request.CharacterClassPath, OutError);
		}
		if (!OutError.IsEmpty())
		{
			return nullptr;
		}

		if (Request.bReplaceExistingCharacter)
		{
			TArray<ACharacter*> ManagedCharacters;
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed() && IsFactoryManagedCharacter(*It))
				{
					ManagedCharacters.Add(*It);
				}
			}
			ManagedCharacters.Sort([](const ACharacter& Left, const ACharacter& Right)
			{
				return Left.GetPathName() < Right.GetPathName();
			});

			if (!RequestedClass && !ManagedCharacters.IsEmpty())
			{
				RequestedClass = ManagedCharacters[0]->GetClass();
			}
			for (ACharacter* ManagedCharacter : ManagedCharacters)
			{
				ManagedCharacter->Modify();
				if (!World->DestroyActor(ManagedCharacter))
				{
					OutError = FString::Printf(
						TEXT("Failed to replace Factory-managed character: %s"),
						*ManagedCharacter->GetPathName());
					return nullptr;
				}
				++OutReplacedCharacterCount;
			}
		}
		else if (Request.bReuseExistingCharacter)
		{
			TArray<ACharacter*> Candidates;
			for (TActorIterator<ACharacter> It(World); It; ++It)
			{
				if (IsValid(*It) && !It->IsActorBeingDestroyed() && (!RequestedClass || It->IsA(RequestedClass)))
				{
					Candidates.Add(*It);
				}
			}
			Candidates.Sort([](const ACharacter& Left, const ACharacter& Right)
			{
				return Left.GetPathName() < Right.GetPathName();
			});
			if (!Candidates.IsEmpty())
			{
				return Candidates[0];
			}
		}

		if (!RequestedClass)
		{
			RequestedClass = ResolveCharacterClass(World, FString(), OutError);
		}
		if (!RequestedClass)
		{
			OutError = TEXT("No reusable character was found and no CharacterClassPath or Character GameMode default is available.");
			return nullptr;
		}

		FActorSpawnParameters SpawnParameters;
		SpawnParameters.Name = MakeUniqueObjectName(World->PersistentLevel, RequestedClass, TEXT("FactoryManagedCharacter"));
		SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
		ACharacter* Character = World->SpawnActor<ACharacter>(RequestedClass, Request.CharacterTransform, SpawnParameters);
		if (!Character)
		{
			OutError = FString::Printf(TEXT("Failed to spawn character class: %s"), *RequestedClass->GetPathName());
			return nullptr;
		}
		Character->SetActorLabel(TEXT("FactoryManagedCharacter"));
		return Character;
	}
}

FFactoryHeadlessSceneResult UFactoryManagerPythonLibrary::InitializeCurrentLevel(const FFactoryHeadlessSceneRequest& Request)
{
	FFactoryHeadlessSceneResult Result;
	UWorld* World = FactoryManagerPython::GetEditorWorld();
	if (!World)
	{
		Result.Message = TEXT("No usable editor world is loaded.");
		return Result;
	}

	Result.LevelPackagePath = World->GetOutermost()->GetName();
	Result.SceneID = FPackageName::GetShortName(Result.LevelPackagePath);

	FString CharacterError;
	ACharacter* Character = FactoryManagerPython::ResolveCharacter(
		World, Request, CharacterError, Result.ReplacedCharacterCount);
	if (!Character)
	{
		Result.Message = CharacterError;
		return Result;
	}

	Character->Modify();
	if (Request.bApplyCharacterTransform)
	{
		Character->SetActorTransform(Request.CharacterTransform, false, nullptr, ETeleportType::TeleportPhysics);
	}
	Character->AutoPossessPlayer = Request.bReplayMode ? EAutoReceiveInput::Disabled : EAutoReceiveInput::Player0;
	if (!FactoryManagerPython::EnsureComponent<UInputReplayerComponent>(Character))
	{
		Result.Message = TEXT("Failed to attach InputReplayerComponent to the character.");
		return Result;
	}
	Result.CharacterObjectPath = Character->GetPathName();

	if (Request.bEnsureReplayBatchController)
	{
		AReplayBatchController* Controller = FactoryManagerPython::FindOrSpawnActor<AReplayBatchController>(
			World, TEXT("FactoryManager_ReplayBatchController"));
		if (!Controller)
		{
			Result.Message = TEXT("Failed to ensure ReplayBatchController.");
			return Result;
		}
		Controller->Modify();
		Controller->bReplayEnabled = Request.bReplayMode;
		Controller->bAutoAdvance = false;
		Result.ReplayControllerObjectPath = Controller->GetPathName();
	}

	if (Request.bEnsurePhysicsController)
	{
		APhysicsSettingsController* Controller = FactoryManagerPython::FindOrSpawnActor<APhysicsSettingsController>(
			World, TEXT("FactoryManager_PhysicsSettingsController"));
		if (!Controller)
		{
			Result.Message = TEXT("Failed to ensure PhysicsSettingsController.");
			return Result;
		}
		Result.PhysicsControllerObjectPath = Controller->GetPathName();
	}

	if (Request.bEnsureCaptureController)
	{
		AActionSequenceCaptureController* Controller = FactoryManagerPython::FindOrSpawnActor<AActionSequenceCaptureController>(
			World, TEXT("FactoryManager_ActionSequenceCaptureController"));
		if (!Controller)
		{
			Result.Message = TEXT("Failed to ensure ActionSequenceCaptureController.");
			return Result;
		}
		Controller->Modify();
		Controller->SceneID = Result.SceneID;
	}

	if (Request.bEnsurePostProcessVolume
		&& !FactoryManagerPython::FindOrSpawnActor<APostProcessVolume>(World, TEXT("FactoryManager_PostProcessVolume")))
	{
		Result.Message = TEXT("Failed to ensure PostProcessVolume.");
		return Result;
	}

	World->MarkPackageDirty();
	Result.bSuccess = true;
	Result.Message = FString::Printf(
		TEXT("Initialized %s with character %s (replaced %d)."),
		*Result.LevelPackagePath,
		*Result.CharacterObjectPath,
		Result.ReplacedCharacterCount);
	UE_LOG(LogTemp, Log, TEXT("FactoryManagerHeadless: %s"), *Result.Message);
	return Result;
}

FString UFactoryManagerPythonLibrary::GetCurrentLevelPackagePath()
{
	if (const UWorld* World = FactoryManagerPython::GetEditorWorld())
	{
		return World->GetOutermost()->GetName();
	}
	return FString();
}

FFactoryGenerationBoundsExportResult UFactoryManagerPythonLibrary::ExportCurrentLevelGenerationBounds()
{
	FFactoryGenerationBoundsExportResult Result;
	FFactoryGenerationBoundsSaveResult SaveResult;
	FFactoryGenerationBoundsJson::TrySaveWorldBounds(FactoryManagerPython::GetEditorWorld(), SaveResult);

	Result.bSuccess = SaveResult.bSuccess;
	Result.RegionCount = SaveResult.RegionCount;
	Result.LevelPackagePath = SaveResult.LevelPackagePath;
	Result.AbsoluteJsonPath = SaveResult.AbsoluteJsonPath;
	Result.RelativeJsonPath = SaveResult.RelativeJsonPath;
	Result.Message = SaveResult.Message;
	return Result;
}

FString UFactoryManagerPythonLibrary::GetCurrentLevelGenerationBoundsJsonPath()
{
	if (const UWorld* World = FactoryManagerPython::GetEditorWorld())
	{
		return FFactoryGenerationBoundsJson::BuildAbsolutePathForLevel(World->GetOutermost()->GetName());
	}
	return FString();
}
