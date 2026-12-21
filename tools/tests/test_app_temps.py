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
const NOON = Date.UTC(2026, 11, 21, 12, 0, 0) / 1000, NIGHT = Date.UTC(2026, 11, 21, 2, 0, 0) / 1000;
out.full = tempChart({ step: 60, now: NOON, chip: [40, 41.5, 43, null], cam: [null, 10, null, 11.2] }, "en", "now");
out.chipOnly = tempChart({ step: 60, now: NOON, chip: [30, null, 30], cam: [null, null, null] }, "en", "now");
out.none = tempChart({ step: 60, now: NOON, chip: [], cam: [] }, "en", "now");
out.noClock = tempChart({ step: 60, now: 0, chip: [], cam: [] }, "en", "now");
const run = (now) => tempChart({ step: 60, now, chip: Array.from({ length: 360 }, (_, i) => 30 + i % 7), cam: [] }, "en", "now");
out.day = run(NOON);
out.midnight = run(NIGHT);  // the 6 h window starts the evening before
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
        run = subprocess.run(["node", "drive.mjs"], cwd=d, capture_output=True, text=True, timeout=60, env={**os.environ, "TZ": "UTC"})
        if run.returncode:
            raise AssertionError(run.stderr)
        cls.out = json.loads(run.stdout)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def test_two_lines_with_a_gap(self):
        c = self.out["full"]
        self.assertEqual([s["key"] for s in c["stats"]], ["chip", "cam"])
        self.assertEqual(c["stats"][0], {"key": "chip", "now": 43, "min": 40, "max": 43})  # a null newest slot (the minute in progress): the slot before
        self.assertEqual(c["stats"][1]["now"], 11.2)
        self.assertEqual(c["svg"].count("<path"), 2)
        cam = [p for p in c["svg"].split("<path")[1:] if 'class="tc2"' in p][0]
        self.assertEqual(cam.count("M"), 2)  # the null between 10 and 11.2 breaks the line
        self.assertIn(">now</text>", c["svg"])

    def test_no_camera_gap_in_the_chip(self):
        c = self.out["chipOnly"]
        self.assertEqual([s["key"] for s in c["stats"]], ["chip"])
        self.assertNotIn("tc2", c["svg"])
        self.assertEqual(c["svg"].split("<path")[1].count("M"), 2)  # 30, null, 30: a lone dot each

    def test_empty_or_no_clock_is_null(self):
        self.assertIsNone(self.out["none"])
        self.assertIsNone(self.out["noClock"])

    def test_labels_by_time_and_the_date_only_across_midnight(self):
        day = self.out["day"]["svg"]
        self.assertRegex(day, r">06:01( AM)?</text>")  # 360 one-minute slots ending at 12:00
        self.assertNotIn("Dec", day)
        night = self.out["midnight"]["svg"]
        self.assertRegex(night, r">Dec 20|20 Dec")  # the first label is the evening before
        self.assertIn(">now</text>", night)


if __name__ == "__main__":
    unittest.main()
