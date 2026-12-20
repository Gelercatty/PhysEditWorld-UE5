"""Unreal Editor commandlet test for a disposable stock UE 5.7 Third Person project."""
import unreal

level = "/Game/ThirdPerson/Lvl_ThirdPerson"
subsystem = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
if not subsystem.load_level(level):
    raise RuntimeError(f"Cannot load {level}")

factory = unreal.FactoryManagerPythonLibrary
if factory.get_current_level_package_path() != level:
    raise RuntimeError("Unexpected editor world")
request = unreal.FactoryHeadlessSceneRequest()
request.set_editor_property("character_class_path",
                            "/Game/ThirdPerson/Blueprints/BP_ThirdPersonCharacter.BP_ThirdPersonCharacter_C")
paths = []
for _ in range(2):
    result = factory.initialize_current_level(request)
    if not result.get_editor_property("success"):
        raise RuntimeError(result.get_editor_property("message"))
    paths.append(tuple(result.get_editor_property(field) for field in
                       ("character_object_path", "replay_controller_object_path",
                        "physics_controller_object_path")))
if not all(paths[0]) or paths[0] != paths[1]:
    raise RuntimeError(f"Scene setup did not reuse the same actors: {paths}")
unreal.log(f"PhysEditWorld scene setup passed: {paths[0]}")
# Do not save the modified level. The trajectory test starts from the template.
