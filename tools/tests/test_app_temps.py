"""app/tempchart.js (the Temperatures card's chart: SVG string, now/min/max, gaps, clock or uptime labels) under node.
Skipped without node. Samples are made up."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DRIVER = """import { tempChart } from "./tempchart.js";
const out = {};
out.full = tempChart({ step: 10, now: 1766300000, chip: [40, 41.5, 43, 42], cam: [null, 10, null, 11.2] }, "en", "now");
out.chipOnly = tempChart({ step: 10, now: 0, chip: [30, 30, 30], cam: [null, null, null] }, "en", "now");
out.none = tempChart({ step: 10, now: 0, chip: [], cam: [] }, "en", "now");
out.long = tempChart({ step: 60, now: 0, chip: Array.from({ length: 360 }, (_, i) => 30 + i % 7), cam: [] }, "en", "now");
console.log(JSON.stringify(out));
"""


@unittest.skipUnless(shutil.which("node"), "node not found")
class TempChart(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        d = tempfile.mkdtemp()
        cls.tmp = d
        shutil.copy(os.path.join(ROOT, "app", "tempchart.js"), d)
        with open(os.path.join(d, "package.json"), "w") as f:
            f.write('{"type":"module"}')
        with open(os.path.join(d, "drive.mjs"), "w") as f:
            f.write(DRIVER)
        run = subprocess.run(["node", "drive.mjs"], cwd=d, capture_output=True, text=True, timeout=60)
        if run.returncode:
            raise AssertionError(run.stderr)
        cls.out = json.loads(run.stdout)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def test_two_lines_with_a_gap(self):
        c = self.out["full"]
        self.assertEqual([s["key"] for s in c["stats"]], ["chip", "cam"])
        self.assertEqual(c["stats"][0], {"key": "chip", "now": 42, "min": 40, "max": 43})
        self.assertEqual(c["stats"][1]["now"], 11.2)  # the last sample's reading
        self.assertEqual(c["svg"].count("<path"), 2)
        cam = [p for p in c["svg"].split("<path")[1:] if 'class="tc2"' in p][0]
        self.assertEqual(cam.count("M"), 2)  # the null between 10 and 11.2 breaks the line
        self.assertIn(">now</text>", c["svg"])

    def test_no_camera_no_clock(self):
        c = self.out["chipOnly"]
        self.assertEqual([s["key"] for s in c["stats"]], ["chip"])
        self.assertNotIn("tc2", c["svg"])
        self.assertIn(">-20s</text>", c["svg"])  # no clock: uptime labels

    def test_empty_is_null(self):
        self.assertIsNone(self.out["none"])

    def test_six_hours(self):
        self.assertIn(">-6h</text>", self.out["long"]["svg"])


if __name__ == "__main__":
    unittest.main()
