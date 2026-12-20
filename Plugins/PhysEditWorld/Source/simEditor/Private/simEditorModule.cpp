#include "SPhysEditWorld.h"
#include "Modules/ModuleManager.h"

#include "Customizations/FactoryManagerSettingsCustomization.h"
#include "Customizations/MoviePipelinePhysicsConfigSettingCustomization.h"
#include "Customizations/ReplayEntryCustomization.h"
#include "Customizations/ReplaySequenceSettingCustomization.h"
#include "FactoryManager/SFactoryManagerPanel.h"
#include "FreeFall/SFactoryFreeFallGeneratorPanel.h"
#include "NavMeshPathViewer/SNavMeshPathViewerPanel.h"
#include "PipelineTerminal/DataFactoryPipelineEditorTick.h"
#include "PipelineTerminal/SPipelineTerminalPanel.h"
#include "Viewport/FactoryViewportStatus.h"
#include "LevelEditor.h"
#include "PropertyEditorModule.h"
#include "SLevelViewport.h"
#include "Styling/AppStyle.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Docking/SDockTab.h"
#include "Framework/Docking/TabManager.h"
#include "ToolMenus.h"

namespace
{
	static const FName QuickStartTab(TEXT("PhysEditWorld"));
	static const FName FactoryManagerTabName(TEXT("FactoryManager"));
	static const FName FactoryFreeFallGeneratorTabName(TEXT("FactoryFreeFallGenerator"));
	static const FName FactoryNavMeshPathViewerTabName(TEXT("FactoryNavMeshPathViewer"));
	static const FName DataFactoryPipelineTerminalTabName(TEXT("DataFactoryPipelineTerminal"));
}

class FsimEditorModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		FPropertyEditorModule& PropertyEditorModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
		PropertyEditorModule.RegisterCustomPropertyTypeLayout(
			TEXT("ReplayEntry"),
			FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FReplayEntryCustomization::MakeInstance));
		PropertyEditorModule.RegisterCustomClassLayout(
			TEXT("FactoryManagerSettings"),
			FOnGetDetailCustomizationInstance::CreateStatic(&FFactoryManagerSettingsCustomization::MakeInstance));
		PropertyEditorModule.RegisterCustomClassLayout(
			TEXT("MoviePipelineReplaySequenceSetting"),
			FOnGetDetailCustomizationInstance::CreateStatic(&FReplaySequenceSettingCustomization::MakeInstance));
		PropertyEditorModule.RegisterCustomClassLayout(
			TEXT("MoviePipelinePhysicsConfigSetting"),
			FOnGetDetailCustomizationInstance::CreateStatic(&FMoviePipelinePhysicsConfigSettingCustomization::MakeInstance));
		PropertyEditorModule.NotifyCustomizationModuleChanged();

		// Live Coding can reload this editor module without rebuilding the main menu.
		// Remove stale spawners, and keep their automatic Window entries hidden: the
		// user-facing entries are owned explicitly by RegisterDataFactoryToolMenu.
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(QuickStartTab);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FactoryManagerTabName);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FactoryFreeFallGeneratorTabName);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FactoryNavMeshPathViewerTabName);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(DataFactoryPipelineTerminalTabName);

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(QuickStartTab,
			FOnSpawnTab::CreateLambda([](const FSpawnTabArgs&)
			{
				TSharedRef<SPhysEditWorld> Panel = SNew(SPhysEditWorld);
				return SNew(SDockTab).TabRole(ETabRole::NomadTab)
					.OnCanCloseTab(SDockTab::FCanCloseTab::CreateSP(Panel, &SPhysEditWorld::CanClose))
					[ Panel ];
			}))
			.SetDisplayName(FText::FromString(TEXT("PhysEditWorld")))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
			FactoryManagerTabName,
			FOnSpawnTab::CreateRaw(this, &FsimEditorModule::SpawnFactoryManagerTab))
			.SetDisplayName(NSLOCTEXT("FactoryManager", "TabTitle", "FactoryManager"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
			FactoryFreeFallGeneratorTabName,
			FOnSpawnTab::CreateRaw(this, &FsimEditorModule::SpawnFreeFallGeneratorTab))
			.SetDisplayName(NSLOCTEXT("FactoryFreeFall", "TabTitle", "FreeFall Generator"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
			FactoryNavMeshPathViewerTabName,
			FOnSpawnTab::CreateRaw(this, &FsimEditorModule::SpawnNavMeshPathViewerTab))
			.SetDisplayName(NSLOCTEXT("FactoryNavMeshPathViewer", "TabTitle", "NavMesh Path Viewer"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		FGlobalTabmanager::Get()->RegisterNomadTabSpawner(
			DataFactoryPipelineTerminalTabName,
			FOnSpawnTab::CreateRaw(this, &FsimEditorModule::SpawnPipelineTerminalTab))
			.SetDisplayName(NSLOCTEXT("DataFactoryPipeline", "TabTitle", "DataFactory Pipeline"))
			.SetMenuType(ETabSpawnerMenuType::Hidden);

		UToolMenus::RegisterStartupCallback(
			FSimpleMulticastDelegate::FDelegate::CreateRaw(this, &FsimEditorModule::RegisterDataFactoryToolMenu));

		AttachViewportOverlay();
	}

	virtual void ShutdownModule() override
	{
		DataFactoryPipelineEditorTick::Unregister();
		UToolMenus::UnRegisterStartupCallback(this);
		UToolMenus::UnregisterOwner(this);

		if (FModuleManager::Get().IsModuleLoaded("PropertyEditor"))
		{
			FPropertyEditorModule& PropertyEditorModule = FModuleManager::GetModuleChecked<FPropertyEditorModule>("PropertyEditor");
			PropertyEditorModule.UnregisterCustomPropertyTypeLayout(TEXT("ReplayEntry"));
			PropertyEditorModule.UnregisterCustomClassLayout(TEXT("FactoryManagerSettings"));
			PropertyEditorModule.UnregisterCustomClassLayout(TEXT("MoviePipelineReplaySequenceSetting"));
			PropertyEditorModule.UnregisterCustomClassLayout(TEXT("MoviePipelinePhysicsConfigSetting"));
			PropertyEditorModule.NotifyCustomizationModuleChanged();
		}

		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(QuickStartTab);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FactoryManagerTabName);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FactoryFreeFallGeneratorTabName);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(FactoryNavMeshPathViewerTabName);
		FGlobalTabmanager::Get()->UnregisterNomadTabSpawner(DataFactoryPipelineTerminalTabName);
		DetachViewportOverlay();
	}

private:
	void RegisterDataFactoryToolMenu()
	{
		FToolMenuOwnerScoped OwnerScoped(this);
		UToolMenus* ToolMenus = UToolMenus::Get();
		if (!ToolMenus)
		{
			return;
		}

		UToolMenu* Menu = ToolMenus->ExtendMenu(TEXT("LevelEditor.MainMenu.Window"));
		FToolMenuSection& Section = Menu->FindOrAddSection(TEXT("DataFactoryTools"));
		Section.AddMenuEntry(TEXT("OpenPhysEditWorld"),
			FText::FromString(TEXT("PhysEditWorld")),
			FText::FromString(TEXT("Record and replay the current player in a temporary play window.")),
			FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Play"),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				FGlobalTabmanager::Get()->TryInvokeTab(FTabId(QuickStartTab));
			})));

		Section.AddMenuEntry(
			TEXT("OpenFactoryManager"),
			NSLOCTEXT("FactoryManager", "ToolsMenuOpen", "FactoryManager"),
			NSLOCTEXT("FactoryManager", "ToolsMenuOpenTT", "Open the DataFactory level and replay manager."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				FGlobalTabmanager::Get()->TryInvokeTab(FTabId(FactoryManagerTabName));
			})));

		Section.AddMenuEntry(
			TEXT("OpenFactoryNavMeshPathViewer"),
			NSLOCTEXT("FactoryNavMeshPathViewer", "ToolsMenuOpen", "NavMesh Path Viewer"),
			NSLOCTEXT("FactoryNavMeshPathViewer", "ToolsMenuOpenTT", "Draw planned NavMesh routes for the current level."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				FGlobalTabmanager::Get()->TryInvokeTab(FTabId(FactoryNavMeshPathViewerTabName));
			})));

		Section.AddMenuEntry(
			TEXT("OpenFactoryFreeFallGenerator"),
			NSLOCTEXT("FactoryFreeFall", "ToolsMenuOpen", "FreeFall Generator"),
			NSLOCTEXT("FactoryFreeFall", "ToolsMenuOpenTT", "Generate synthetic free-fall replay CSV files for the current level."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				FGlobalTabmanager::Get()->TryInvokeTab(FTabId(FactoryFreeFallGeneratorTabName));
			})));

		Section.AddMenuEntry(
			TEXT("OpenDataFactoryPipelineTerminal"),
			NSLOCTEXT("DataFactoryPipeline", "ToolsMenuOpen", "DataFactory Pipeline"),
			NSLOCTEXT("DataFactoryPipeline", "ToolsMenuOpenTT", "Open pipeline job phases and progress."),
			FSlateIcon(),
			FUIAction(FExecuteAction::CreateLambda([]()
			{
				FGlobalTabmanager::Get()->TryInvokeTab(FTabId(DataFactoryPipelineTerminalTabName));
			})));
	}

	void AttachViewportOverlay()
	{
		if (ViewportOverlayWidget.IsValid())
		{
			return;
		}

		ViewportOverlayWidget =
			SNew(SBox)
			.HAlign(HAlign_Right)
			.VAlign(VAlign_Top)
			.Padding(FMargin(0.0f, 12.0f, 12.0f, 0.0f))
			[
				SNew(SBorder)
				.BorderImage(FAppStyle::GetBrush("EditorViewport.OverlayBrush"))
				.Padding(FMargin(10.0f, 6.0f))
				[
					SNew(STextBlock)
					.Text_Lambda([]()
					{
						return FText::FromString(FFactoryViewportStatus::GetOverlayText());
					})
				]
			];

		FLevelEditorModule& LevelEditorModule = FModuleManager::LoadModuleChecked<FLevelEditorModule>("LevelEditor");
		TSharedPtr<ILevelEditor> LevelEditor = LevelEditorModule.GetFirstLevelEditor();
		if (!LevelEditor.IsValid() || !ViewportOverlayWidget.IsValid())
		{
			return;
		}

		for (const TSharedPtr<SLevelViewport>& Viewport : LevelEditor->GetViewports())
		{
			if (Viewport.IsValid())
			{
				Viewport->AddOverlayWidget(ViewportOverlayWidget.ToSharedRef());
				AttachedViewports.Add(Viewport);
			}
		}
	}

	void DetachViewportOverlay()
	{
		if (!ViewportOverlayWidget.IsValid())
		{
			return;
		}

		for (const TWeakPtr<SLevelViewport>& ViewportWeak : AttachedViewports)
		{
			if (TSharedPtr<SLevelViewport> Viewport = ViewportWeak.Pin())
			{
				Viewport->RemoveOverlayWidget(ViewportOverlayWidget.ToSharedRef());
			}
		}

		AttachedViewports.Reset();
		ViewportOverlayWidget.Reset();
	}

	TSharedRef<SDockTab> SpawnFactoryManagerTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(SFactoryManagerPanel)
			];
	}

	TSharedRef<SDockTab> SpawnFreeFallGeneratorTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(SFactoryFreeFallGeneratorPanel)
			];
	}

	TSharedRef<SDockTab> SpawnNavMeshPathViewerTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			[
				SNew(SNavMeshPathViewerPanel)
			];
	}

	TSharedRef<SDockTab> SpawnPipelineTerminalTab(const FSpawnTabArgs& SpawnTabArgs)
	{
		// Only monitor the project's render queue while the operator has this tab open.
		DataFactoryPipelineEditorTick::Register();
		return SNew(SDockTab)
			.TabRole(ETabRole::NomadTab)
			.OnTabClosed(SDockTab::FOnTabClosedCallback::CreateLambda([](TSharedRef<SDockTab>)
			{
				DataFactoryPipelineEditorTick::Unregister();
			}))
			[
				SNew(SPipelineTerminalPanel)
			];
	}

	TSharedPtr<SWidget> ViewportOverlayWidget;
	TArray<TWeakPtr<SLevelViewport>> AttachedViewports;
};

IMPLEMENT_MODULE(FsimEditorModule, simEditor)
