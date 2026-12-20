"""Recorder format checks without Unreal Engine."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "Examples" / "ThirdPerson"))
from play_take import read_take
from replay import HEADER


class TakeTests(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.path = Path(tmp.name) / "recording.csv"
        self.rows = ["player_initial_transform,0,0,90,0,0,0,1,1,1,0,0,0", HEADER,
                     "0,0.5,IA_Move,/Game/Input/Actions/IA_Move.IA_Move,1,2,0,1,0,W,,,0",
                     "1,0.5,IA_Move,/Game/Input/Actions/IA_Move.IA_Move,3,2,0,1,0,W,,,0",
                     "2,3,__replay_end__,,4,0,0,0,0,,,,0"]

    def read(self):
        self.path.write_text("\n".join(self.rows), encoding="utf-8-sig")
        return read_take(self.path)

    def test_simultaneous_actions(self):
        self.assertEqual(self.read(), (3, ["IA_Move:1", "IA_Move:3"]))

    def test_missing_end_marker(self):
        self.rows.pop()
        with self.assertRaisesRegex(ValueError, "marker"):
            self.read()

    def test_backwards_timestamp(self):
        self.rows[3] = self.rows[3].replace("0.5", "0.4")
        with self.assertRaisesRegex(ValueError, "timestamp"):
            self.read()

    def test_nonfinite_transform(self):
        self.rows[0] = self.rows[0].replace("90", "NaN")
        with self.assertRaisesRegex(ValueError, "transform"):
            self.read()
