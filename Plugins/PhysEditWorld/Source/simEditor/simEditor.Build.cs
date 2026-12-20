using UnrealBuildTool;

public class simEditor : ModuleRules
{
	public simEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				"InputCore",
				"sim"
			});

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetTools",
				"AssetRegistry",
				"ApplicationCore",
				"CinematicCamera",
				"DesktopPlatform",
				"EditorFramework",
				"EnhancedInput",
				"EditorStyle",
				"LevelEditor",
				"Json",
				"LevelSequence",
				"MovieScene",
				"MovieSceneTracks",
				"MovieRenderPipelineCore",
				"MovieRenderPipelineEditor",
				"Projects",
				"PythonScriptPlugin",
				"PropertyEditor",
				"Sequencer",
				"ToolMenus",
				"UnrealEd"
			});
	}
}
