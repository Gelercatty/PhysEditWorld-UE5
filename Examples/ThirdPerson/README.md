# Matched jump in the Third Person template

This three-second example measures the character's motion at two gravity settings. It uses UE's game loop and Enhanced Input with rendering disabled. It produces trajectory CSVs, engine logs and a JSON comparison. No maps, character assets or rendered frames are bundled.

1. Create a UE 5.7 **Games → Third Person** Blueprint project with **Variant = None**. Keep the default map, GameMode, spawn point, player controller and input mappings.
2. [Build and enable the plugin](../../Plugins/PhysEditWorld/README.md). Close the editor.
3. From the repository root, run the script with Python 3.11. Choose a **new** output directory. The script refuses to reuse an existing directory.

```powershell
$ue = 'C:\Program Files\Epic Games\UE_5.7'
$editor = "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$project = 'C:\Projects\JumpTest\JumpTest.uproject'
& "$ue\Engine\Binaries\ThirdParty\Python3\Win64\python.exe" Examples/ThirdPerson/replay.py --editor $editor --project $project --out "$PWD\Saved\jump-01"
```

The script writes one `actions.csv` and launches two separate processes on `/Game/ThirdPerson/Lvl_ThirdPerson`. Each process gets a temporary command-line override for `DefaultGravityZ` (−980 or −490 cm/s²). The character moves forward from 0.50 to 1.10 s and taps jump at 0.75 s. Both runs dispatch 41 events over 180 fixed steps at 60 Hz. The plugin records the first sample after the first step.

Open `comparison.json` for the input digest, vertical rise above the pre-movement position, horizontal displacement and airborne samples. The script checks for the same starting pose and per-step action trace, movement, takeoff, landing and a higher, longer jump under half gravity. See `normal/trajectories/0000_jump.trajectory.csv` and its counterpart under `half/` for position, velocity, camera and input data. The two plans contain absolute local paths. Regenerate them when relocating the project.

If the run fails, inspect each folder's `engine.log`, `stdout.log` and `result.json`. Check that the plugin loads and the stock `/Game/Input/Actions/IA_Move` and `IA_Jump` assets still exist. The comparison assumes a stock character and a level without its own gravity override.

## Reference run

On UE 5.7.4 Win64 the stock character produced the measurements below. The script estimates vertical acceleration from successive airborne velocity samples and checks each interval against the requested gravity within 0.1 cm/s².

| Gravity | Acceleration (cm/s²) | Rise (cm) | Airborne steps | Horizontal displacement (cm) |
| --- | ---: | ---: | ---: | ---: |
| 1.0× | −980 | 127.53 | 61 | 317.38 |
| 0.5× | −490 | 255.10 | 122 | 317.38 |

These numbers describe the default character movement in this template. Other controllers and levels can change the trajectory.
