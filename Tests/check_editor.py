"""Run via UnrealEditor-Cmd -run=pythonscript -script=... in a disposable project."""
import unreal

for module, names in {
    "sim": ["InputRecorderComponent", "InputReplayerComponent", "PhysicsSettingsController",
            "ReplayBatchController", "ReplayTrajectoryCaptureRunner"],
    "simEditor": ["FactoryManagerPythonLibrary", "FactoryManagerSettings"],
}.items():
    for name in names:
        path = f"/Script/{module}.{name}"
        if not unreal.load_class(None, path):
            raise RuntimeError(f"Class unavailable: {path}")
        unreal.log(f"PhysEditWorld verified {path}")

unreal.log("PhysEditWorld editor check passed")
