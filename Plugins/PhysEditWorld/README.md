# PhysEditWorld Editor plugin

Version **0.1.0-rc.2** adds scene preparation, Enhanced Input recording, replay and trajectory capture to UE 5.7. Your project provides the level, character, input assets and any Movie Render Graphs. Start with an unmodified **Third Person** Blueprint project, **Variant = None**.

## First recording on Windows

1. Install the plugin using the build instructions below. If you already have a matching Win64 editor build, close UE and copy its **PhysEditWorld** folder to your project's **Plugins** directory. The descriptor belongs at `Plugins/PhysEditWorld/PhysEditWorld.uplugin`. Keep the engine's Plugins folder unchanged.
2. Open the default Third Person map, then choose **Window → PhysEditWorld**. If the entry is missing, enable **PhysEditWorld** in **Edit → Plugins** and restart.
3. Click **Record**. In the play window, move with **WASD** and jump with **Space**. Press **T** to save and return to the editor. **Esc** discards this attempt. You can also use **Stop and Save** in the panel.
4. Choose **Replay Latest** and leave the controls untouched. **Open Recordings** shows the CSV under `Saved/RecordedInputs/<level>/`. Refresh rescans the current level's recordings and skips generated free-fall files.

Quick Start uses a temporary single-player Play In Editor session. It detects the character and active Enhanced Input contexts at startup. It does not place actors in the editor or edit Blueprints. Use an unmodified map for the first test. Characters already configured for manual capture should use **Advanced Setup**. Quick Start requests a 60 Hz simulation step for this play window only. For measurements use the [fixed-step replay](#replay-a-saved-take).

## Build for the Windows editor

Install UE 5.7 with the Windows C++ toolchain and SDK. Close the editor. From the extracted source root, run PowerShell with the paths to your engine and project. The [build script](../../Tools/BuildPlugin.ps1) creates a fresh output directory and refuses to overwrite an existing project installation. Omit `-Project` to build without installing.

```powershell
$ue = 'C:\Program Files\Epic Games\UE_5.7'
$project = 'C:\Projects\JumpTest\JumpTest.uproject'
.\Tools\BuildPlugin.ps1 -Engine $ue -Project $project
```

Enable **PhysEditWorld** in **Edit → Plugins** and restart. For command-line use, add the following entry to the existing `Plugins` array of the `.uproject` file. Keep the other entries.

```json
{ "Name": "PhysEditWorld", "Enabled": true }
```

The plugin enables Enhanced Input, Movie Render Pipeline and editor Python. Its module names are `sim` and `simEditor` to preserve serialized class paths. A project that already defines either module must resolve the duplicate before installing. The build above targets the editor. Packaged games and Linux builds are unverified.

## Verify the installation

Run from the repository root using the same PowerShell variables. The first command checks seven reflected classes. Run the second only in a disposable Third Person project. It loads the template map and initializes the scene twice in memory to verify that the character and controllers are reused. It does not save the level.

```powershell
$editor = "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
foreach ($test in 'check_editor', 'check_third_person') {
    $script = (Resolve-Path ".\Tests\$test.py").Path
    & $editor $project -run=pythonscript "-script=$script" -NullRHI -Unattended -NoP4 -NoSound -NoSplash -stdout
    if ($LASTEXITCODE) { throw "$test failed" }
}
```

Run the [matched jump example](../../Examples/ThirdPerson/README.md) before modifying the level.

## Advanced setup

- **Window → FactoryManager** manages scene setup, physics presets, cameras and replay inputs. Use a copy of your map when preparing a capture. Select your own render preset and depth material for those outputs.
- **Window → NavMesh Path Viewer** inspects paths in a level with navigation data. **FreeFall Generator** can use a Player Start when the character spawns at runtime. Check the preview and set Max Samples before generating CSVs.
- **Window → DataFactory Pipeline** reads and writes status under `Saved/Dataset` while open. This panel only monitors jobs and writes snapshots. Use Movie Render Queue to control renders and an external runner to manage batches.

For manual recording, add **Input Recorder Component** to the playable character. Add your active mapping contexts, such as `IMC_Default`, to **Registered Mapping Contexts**. Place **Action Sequence Capture Controller** in the level. The controller uses the level name as the scene ID. In Play, press **R** to start and **T** to stop and save. Check `Saved/RecordedInputs/<scene-id>/` for the CSV. A Blueprint can also call `StartRecording` and `StopAndSave` on the component. Preserve the action asset paths when replaying in another project.

### Replay a saved take

Use the same Third Person project and template map. For a clean test, keep the recorded player and Enhanced Input asset paths unchanged and disable any custom gameplay automation. Give the script a new output directory.

```powershell
$python = "$ue\Engine\Binaries\ThirdParty\Python3\Win64\python.exe"
$take = Get-ChildItem "$(Split-Path $project)\Saved\RecordedInputs\Lvl_ThirdPerson\*.csv" | Sort-Object LastWriteTime -Descending | Select-Object -First 1
if (!$take) { throw "Record a take in Lvl_ThirdPerson first" }
& $python Examples/ThirdPerson/play_take.py --editor $editor --project $project --csv $take.FullName --out "$PWD\Saved\take-01"
```

The script uses the default map at 60 Hz with normal gravity. It passes `-PEWReplayBeforeInput` to apply recorded actions before the player controller processes each step, matching the Quick Start preview. Existing batch plans and the reference gravity comparison retain their original tick order. It checks action order, capture length and asset loading. Read `take.json` for the event count and `normal/trajectories/0000_jump.trajectory.csv` for the sampled character and camera. Use the matched jump example for a controlled gravity comparison. The replay checks run without graphics.

## Movie Render Graph integration

The source includes the multi-camera recording nodes. The standard Third Person project can record and replay input on its own. Rendering with these nodes requires a project-specific graph and rig.

- Set the render job’s `UserData` to a distinct absolute output directory. The graph bridge needs a replay controller to accept the CSV and write `raw_replay.csv`.
- The multi-camera path expects matching `FactoryRenderCamera` actors and character camera components. Supported names are `FW_Camera`, `BK_Camera`, `LF_Camera`, `RT_Camera`, `FP_Camera`, `TP_Camera`, `FL_Camera` and `FR_Camera`. A first-person view requires compatible skeletal bones.
- The metadata node writes camera diagnostics to `camera_adaptation.jsonl`. Occlusion and clearance affect pose scores. Broken bindings or an invalid first-person mesh can stop a job.

A render graph, production rig, batch scheduler and video encoder are outside this plugin package. End-to-end rendering requires separate validation.

## Source

The source derives from the PhysEditWorld project modules. Changes for this candidate include plugin registration, removal of project-specific asset defaults, tab-scoped pipeline monitoring, UE 5.7 filename handling and trajectory capture fixes. See [LICENSE](LICENSE) for the plugin source. Unreal Engine and template assets are supplied by the user's engine installation.
