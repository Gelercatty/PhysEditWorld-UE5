"""Play an Input Recorder CSV at normal gravity in the UE 5.7 Third Person map."""
import argparse
import csv
import hashlib
import json
import math
from pathlib import Path

from replay import FPS, HEADER, launch


def read_take(path):
    with path.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.reader(stream)
        initial = next(reader, [])
        if len(initial) != 13 or initial[0] != "player_initial_transform":
            raise ValueError("Expected a recorded start transform")
        if not all(math.isfinite(float(value)) for value in initial[1:]):
            raise ValueError("Non-finite start transform")
        if next(reader, []) != HEADER.split(","):
            raise ValueError("Unrecognized recorder header")
        rows = list(reader)
    if len(rows) < 2 or any(len(row) != 13 for row in rows) or rows[-1][2] != "__replay_end__":
        raise ValueError("Expected recorded actions and a final replay end marker")
    previous = 0
    for row in rows:
        timestamp = float(row[1])
        if not math.isfinite(timestamp) or timestamp < previous:
            raise ValueError("Invalid action timestamps")
        previous = timestamp
    if not previous or any(r[2] == "__replay_end__" or not r[3] for r in rows[:-1]):
        raise ValueError("Invalid action path or end marker")
    return previous, [f"{r[2]}:{r[4]}" for r in rows[:-1]]


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ("editor", "project", "csv", "out"):
        parser.add_argument("--" + name, required=True, type=Path)
    args = parser.parse_args()
    path = args.csv.resolve(strict=True)
    duration, expected = read_take(path)
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    rows = launch(args.editor.resolve(strict=True), args.project.resolve(strict=True),
                  path, out / "normal", -980, recorded_take=True)
    events = [event for row in rows for event in row["applied_actions"].split("|") if event]
    if events != expected:
        raise ValueError("Recorded and replayed action sequences differ")
    if not rows or abs(len(rows) - duration * FPS) > 1:
        raise ValueError("Unexpected capture length")
    log = (out / "normal/engine.log").read_text(encoding="utf-8-sig", errors="replace")
    errors = ("failed to load action asset", "no subsystem available", "failed to load mapping context")
    if any(error in log for error in errors):
        raise RuntimeError("Missing action or mapping context. Check normal/engine.log")
    report = dict(samples=len(rows), events=len(events), seconds=duration,
                  input_sha256=hashlib.sha256(path.read_bytes()).hexdigest())
    text = json.dumps(report, indent=2)
    (out / "take.json").write_text(text + "\n", encoding="utf-8")
    print(text)


if __name__ == "__main__":
    main()
