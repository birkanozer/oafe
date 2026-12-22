"""app/loadchart.js (Adjust > Check's graph: profile bins, both directions, baseline, binding spots) under node.
Skipped without node. Profiles are made up."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DRIVER = """import { loadChart, profBins, loadText, refFor, isBaseRun } from "./loadchart.js";
const leg = (v) => v.toString(16).padStart(2, "0").repeat(32), gap = leg(60).slice(0, 20) + "ff" + leg(60).slice(22);
const run = (v) => ({ v: [v, v], prof: [leg(60), leg(61), leg(35), leg(36)] });
const base = (o) => ({ sg: [120, 122, 0, 0], prof: [leg(58), leg(58), leg(35), leg(35)], ...o });
const own = base({ prof: run(1).prof });
console.log(JSON.stringify({
  text: [loadText(84, 120), loadText(150, 120), loadText(120, 120), loadText(121.5, 0), loadText(null, 120)],
  ref: [refFor(run(2), base(), 0), refFor(run(5), base(), 0), refFor(run(6), base(), 0), refFor(run(1), base(), 1),
    refFor(run(1), own, 0), refFor(run(1), base({ prof: null }), 0), refFor(run(1), null, 0)],
  own: [isBaseRun(run(1), own, 0), isBaseRun(run(1), base(), 0)],
  bins: profBins("310,4," + gap), bad: profBins("zz"),
  full: loadChart([leg(60), leg(62)], [leg(58), leg(58)], 110.1, [0.5, 9]),
  noBase: loadChart([leg(60), null], null, 125.0, []),
  gap: loadChart([gap, null], null, 110.1, []),
  none: loadChart([leg(255), leg(255)], [leg(58), leg(58)], 110.1, []),
  noFpd: loadChart([leg(60), leg(60)], null, null, []),
}));
"""


@unittest.skipUnless(shutil.which("node"), "node not found")
class LoadChart(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        d = tempfile.mkdtemp()
        cls.tmp = d
        shutil.copy(os.path.join(ROOT, "app", "loadchart.js"), d)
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

    def test_percent_and_what_applies(self):
        self.assertEqual(self.out["text"], ["+30\u00a0%", "\u221225\u00a0%", "\u00b10\u00a0%", "121.5", "-"])
        applies, none5, none6, no_rows, itself, no_prof, no_base = self.out["ref"]
        self.assertEqual(applies["sg"], [120, 122])
        self.assertEqual((none5, none6, no_rows, itself, no_base), (None, None, None, None, None))
        self.assertEqual(no_prof, {"sg": [120, 122], "prof": None})  # means only: no dashed line
        self.assertEqual(self.out["own"], [True, False])

    def test_bins(self):
        b = self.out["bins"]
        self.assertEqual((len(b), b[0], b[10]), (32, 120, None))
        self.assertIsNone(self.out["bad"])

    def test_both_directions_baseline_and_spots(self):
        svg = self.out["full"]
        self.assertEqual(svg.count("<path"), 4)
        self.assertEqual(svg.count("mcBase"), 2)
        self.assertEqual(svg.count('class="mcSpot"'), 1)  # 9 deg is past the 2.3 deg leg
        self.assertIn(">2.3°</text>", svg)
        out, back = [p.split('d="M')[1].split(" ")[0] for p in svg.split("<path")[1:] if "mcBase" not in p]
        self.assertLess(float(out), float(back))  # the - leg starts at the far end

    def test_partial_and_empty(self):
        self.assertEqual(self.out["noBase"].count("<path"), 1)
        self.assertEqual(self.out["gap"].split('<path class="mcF"')[1].count("M"), 2)
        self.assertEqual(self.out["none"], "")
        self.assertEqual(self.out["noFpd"], "")


if __name__ == "__main__":
    unittest.main()
