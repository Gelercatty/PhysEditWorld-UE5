"""Offline regression tests for the Third Person example. Run with unittest."""
import csv
import runpy
import tempfile
import unittest
from pathlib import Path

example = runpy.run_path(str(Path(__file__).resolve().parents[1] / "Examples/ThirdPerson/replay.py"))


def samples():
    rows = []
    for i in range(180):
        flying = 45 <= i < 105
        rows.append(dict(sample_frame=i, replay_time_seconds=(i+1)/60, delta_seconds=1/60,
                         character_px=i, character_py=0, character_pz=25 if flying else 0,
                         character_vz=(75-i)*980/60 if flying else 0,
                         is_grounded="0" if flying else "1", applied_event_count=int(30 <= i < 71)))
    return rows


class ReplayTests(unittest.TestCase):
    def test_action_trace(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "actions.csv"
            example["write_actions"](path)
            with path.open(encoding="utf-8") as stream:
                actions = list(csv.DictReader(stream))
        self.assertEqual(len(actions), 42)
        self.assertEqual(actions[-1]["action_name"], "__replay_end__")
        self.assertEqual(float(actions[-1]["time_seconds"]), 3)
        jump = [a for a in actions if a["action_name"] == "IA_Jump"]
        self.assertEqual([int(a["frame_index"]) for a in jump], [45, 46, 47, 48])
        self.assertEqual(jump[-1]["value_x"], "0")

    def test_velocity(self):
        self.assertEqual(example["summarize"](samples(), -980)["measured_gravity_cm_s2"], -980)
        with self.assertRaisesRegex(ValueError, "acceleration"):
            example["summarize"](samples(), -490)

    def test_missing_step(self):
        with self.assertRaisesRegex(ValueError, "180"):
            example["summarize"](samples()[1:], -980)

    def test_shifted_clock(self):
        rows = samples()
        rows[0]["replay_time_seconds"] = 2/60
        with self.assertRaisesRegex(ValueError, "Out-of-step"):
            example["summarize"](rows, -980)

    def test_missing_input(self):
        rows = samples()
        rows[30]["applied_event_count"] = 0
        with self.assertRaisesRegex(ValueError, "41 events"):
            example["summarize"](rows, -980)
