"""Small contract checks that do not require a compiler or GPU."""
import json
import struct
import subprocess
import tempfile
import unittest
from pathlib import Path
from types import SimpleNamespace
from unittest.mock import patch

import fixtures
import run


class BenchTests(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.path = self.root / "pairs.json"
        self.data = fixtures.generate(self.path, "pairs", 3, None)
        self.result = {k: self.data[k] for k in ("case", "rows", "digest")}
        self.result["samples_ns"] = [15, 5, 10]
        self.args = SimpleNamespace(timeout=2, warmups=1, rounds=3)

    def test_pairs_layout_and_reproduction(self):
        other = fixtures.generate(self.root / "copy", "pairs", 3, None)
        self.assertEqual(self.data["sha256"], other["sha256"])
        self.assertEqual(self.data["digest"], other["digest"])
        self.assertEqual(self.data["bytes"], 1 + 3 * 24)
        for row, (encoded, expected) in zip(json.loads(self.path.read_bytes()), fixtures.records("pairs", 3)):
            self.assertEqual(row, json.loads(encoded))
            self.assertEqual(struct.pack("<dd", *row), expected)

    def test_jsonl_escapes_and_width(self):
        for case in fixtures.LINES:
            path = self.root / case
            fixtures.generate(path, case, 10, None)
            rows = [json.loads(line) for line in path.read_bytes().splitlines()]
            self.assertEqual(len(rows), 10)
            if case == "logs":
                self.assertEqual(rows[2]["message"], "a\tb\nc")
            if case == "market":
                self.assertEqual(rows[1]["ts_ns"], 1770000000000000139)
            if case == "ml":
                self.assertNotEqual(len(rows[0]["tokens"]), len(rows[1]["tokens"]))

    def test_reject_wrong_geojson(self):
        with self.assertRaisesRegex(ValueError, "unexpected canada"):
            fixtures.generate(self.root / "geo", "geojson", 1, self.path)

    def test_summary_and_wrong_outputs(self):
        stats = run.validate(self.result, self.data, 3)
        self.assertEqual((stats["median_ms"], stats["mad_ms"], stats["p95_ms"]), (10e-6, 5e-6, 15e-6))
        for change in (dict(rows=2), dict(digest="wrong"), dict(samples_ns=[10]),
                       dict(samples_ns=[True, 1, 2]), dict(stages_ns={"kernel": [1, 2, -1]})):
            with self.subTest(change=change), self.assertRaises(ValueError):
                run.validate({**self.result, **change}, self.data, 3)

    def test_bad_suffix_control_and_restore(self):
        original = self.path.read_bytes()
        def fake(cmd, **kwargs):
            if cmd[-2:] == ["0", "1"]:
                self.assertEqual(self.path.read_bytes(), original[:-1] + b"!")
                return subprocess.CompletedProcess(cmd, 0)
            return subprocess.CompletedProcess(cmd, 0, json.dumps(self.result), "")
        with patch("run.subprocess.run", side_effect=fake):
            with self.assertRaisesRegex(ValueError, "malformed-input"):
                run.measure("dummy", self.data, 0, self.args)
        self.assertEqual(self.path.read_bytes(), original)

    def test_unsupported_is_visible(self):
        declined = subprocess.CompletedProcess([], 77, "", "wrong layout")
        with patch("run.subprocess.run", return_value=declined):
            self.assertEqual(run.measure("dummy", self.data, 0, self.args),
                             {"status": "unsupported", "reason": "wrong layout"})
            with self.assertRaises(ValueError):
                run.measure("dummy", self.data, 1, self.args)


if __name__ == "__main__":
    unittest.main()
