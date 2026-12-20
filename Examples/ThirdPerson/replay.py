"""Run a fixed-step movement and jump in a stock Third Person (None) project."""
import argparse
import csv
import hashlib
import json
import math
import subprocess
from pathlib import Path

MAP = "/Game/ThirdPerson/Lvl_ThirdPerson"
FPS = 60
HEADER = ("frame_index,time_seconds,action_name,action_asset_path,trigger_event,"
          "value_type,value_x,value_y,value_z,key_names,context_paths,"
          "context_priorities,apply_contexts_on_replay")


def write_actions(path):
    """Let GameMode choose the spawn. Hold forward briefly and tap jump."""
    with path.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(HEADER.split(","))
        for i in range(30, 67):
            for action, start, end in [("IA_Move", 30, 66), ("IA_Jump", 45, 48)]:
                if start <= i <= end:
                    pressed = int(i < end)
                    jump = action == "IA_Jump"
                    writer.writerow([i, f"{i/FPS:.6f}", action,
                                     f"/Game/Input/Actions/{action}.{action}",
                                     1 if i == start else 3 if pressed else 4,
                                     0 if jump else 2, pressed if jump else 0,
                                     0 if jump else pressed, 0, "", "", "", 0])
        writer.writerow([180, "3.000000", "__replay_end__", "", 4, 0, 0, 0, 0, "", "", "", 0])


def launch(editor, project, actions, folder, gravity, *, recorded_take=False):
    folder.mkdir()
    plan = dict(version=1, run_id="third_person", worker_id=folder.name, level_path=MAP,
                output_dir=str(folder), fixed_fps=FPS, exit_when_done=True,
                sequences=[dict(sequence_id="jump", csv_path=str(actions))])
    manifest = folder / "plan.json"
    manifest.write_text(json.dumps(plan, indent=2), encoding="utf-8")
    command = [str(editor), str(project), MAP, "-game", f"-ReplayTrajectoryPlan={manifest}",
               f"-ini:Engine:[/Script/Engine.PhysicsSettings]:DefaultGravityZ={gravity:.1f}",
               "-NullRHI", "-Unattended", "-NoSound", "-NoSplash", "-NoP4", "-Benchmark",
               "-UseFixedTimeStep", f"-FPS={FPS}", f"-abslog={folder / 'engine.log'}", "-stdout"]
    if recorded_take:
        command.append("-PEWReplayBeforeInput")
    with (folder / "stdout.log").open("wb") as log:
        subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=300, check=True)
    result = json.loads((folder / "result.json").read_text(encoding="utf-8-sig"))
    if result["state"] != "completed" or result["results"][0]["status"] != "completed":
        raise RuntimeError(f"Capture failed in {folder}")
    with (folder / "trajectories/0000_jump.trajectory.csv").open(encoding="utf-8-sig") as stream:
        return list(csv.DictReader(stream))


def summarize(rows, gravity):
    if len(rows) != 180 or any(abs(float(r["delta_seconds"]) - 1/FPS) > 1e-6 for r in rows):
        raise ValueError("Expected 180 samples at 60 Hz")
    for index, row in enumerate(rows):
        if int(row["sample_frame"]) != index or abs(float(row["replay_time_seconds"]) - (index+1)/FPS) > 1e-5:
            raise ValueError(f"Out-of-step capture at sample {index}")
    if sum(int(r["applied_event_count"]) for r in rows) != 41:
        raise ValueError("The replay did not consume all 41 events")
    start = rows[29]
    height = max(float(r["character_pz"]) for r in rows[45:]) - float(start["character_pz"])
    travel = math.hypot(*(float(rows[-1][key]) - float(start[key])
                          for key in ("character_px", "character_py")))
    airborne = [r for r in rows[45:] if r["is_grounded"] == "0"]
    if not (start["is_grounded"] == rows[-1]["is_grounded"] == "1"
            and travel > 20 and height > 10 and len(airborne) > 5):
        raise ValueError("Expected a grounded start, movement, jump and landing")
    # Exclude the two contacts. Consecutive airborne samples should obey dv/dt = g.
    acceleration = [(float(b["character_vz"]) - float(a["character_vz"])) * FPS
                    for a, b in zip(airborne, airborne[1:])]
    if any(not math.isclose(value, gravity, abs_tol=0.1) for value in acceleration):
        raise ValueError(f"Unexpected airborne acceleration, expected {gravity} cm/s^2")
    return dict(samples=len(rows), measured_gravity_cm_s2=round(sum(acceleration)/len(acceleration), 2),
                rise_cm=round(height, 2), travel_cm=round(travel, 2),
                airborne_frames=len(airborne))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ("editor", "project", "out"):
        parser.add_argument(f"--{arg}", required=True, type=Path)
    args = parser.parse_args()
    editor, project = args.editor.resolve(strict=True), args.project.resolve(strict=True)
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    actions = out / "actions.csv"
    write_actions(actions)
    settings = {"normal": -980, "half": -490}
    runs = {name: launch(editor, project, actions, out / name, gravity)
            for name, gravity in settings.items()}
    summary = {name: summarize(rows, settings[name]) for name, rows in runs.items()}
    for key in ("character_px", "character_py", "character_pz", "character_yaw"):
        if abs(float(runs["normal"][29][key]) - float(runs["half"][29][key])) > 0.5:
            raise ValueError(f"Different start pose in {key}")
    for a, b in zip(runs["normal"], runs["half"]):
        for key in ("source_frame_index", "applied_actions", "move_x", "move_y", "jump"):
            if a[key] != b[key]:
                raise ValueError(f"Input mismatch in {key}")
    if not all(summary["half"][k] > summary["normal"][k] for k in ("rise_cm", "airborne_frames")):
        raise ValueError("No increase in jump height and airtime at half gravity")
    summary["input_sha256"] = hashlib.sha256(actions.read_bytes()).hexdigest()
    report = json.dumps(summary, indent=2)
    (out / "comparison.json").write_text(report + "\n", encoding="utf-8")
    print(report)


if __name__ == "__main__":
    main()
