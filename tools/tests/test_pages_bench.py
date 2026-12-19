"""pages/bench.js (the Measures table rows, the three Benchmark views as SVG strings, the repository index loader) in
node on synthetic records in the shape pages/record.js returns. Needs node (skipped without). The page wiring is
checked in a browser, not here."""
import json
import os
import re
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = """import * as B from "./bench.js";
import { t } from "./text.js";
const { op, args, fetchMode } = JSON.parse(process.argv[2]);
const bodies = { empty: [], one: [JSON.parse(process.argv[3] || "null")], mixed: [{ junk: 1 }, 5, null, JSON.parse(process.argv[3] || "null")],
  object: { meth: "oafe-measure 1" } };
globalThis.fetch = async () => {
  if (fetchMode === "throw") throw new Error("offline");
  if (fetchMode === "404") return { ok: false, json: async () => [] };
  if (fetchMode === "bad") return { ok: true, json: async () => { throw new SyntaxError("{bad"); } };
  return { ok: true, json: async () => bodies[fetchMode] };
};
const f = op === "t" ? t : B[op];
console.log(JSON.stringify(await f(...args)));
"""


def rec(label="M42 2026-11-29", exp=10, gain=4, frames=20, cls="dso", kind="stack", lim=0.8, fwhm=9.4, snr=8.0, **rig):
    r = dict(aperture=76, telFocal=700, eyepFl=12.5, barlow=1, camLens=3.6, camPos="eyepiece", camera="OAFE OV5640",
             scale=2.5)
    r.update(rig)
    return dict(meth="oafe-measure 1", label=label, kind=kind, cls=cls, rig=r,
                cond=dict(sqm=20.4, sqmFlags=[], temp=20, latBand=50, altBand="30-40", moon=False, date="2026-11-29"),
                set=dict(exp=exp, gain=gain, frames=frames, total=exp * frames),
                meas=dict(stars=40, fwhmPx=3.1, fwhmArcsec=fwhm, undersampled=False, bg=12.5, noise=1.7, snr=snr,
                          limitAdus=lim, faintMag=None), typed=[])


@unittest.skipUnless(shutil.which("node"), "node not found: bench.js cannot run")
class BenchTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        for n in ("bench.js", "record.js", "labels.js", "reach.js", "text.js"):
            shutil.copy(os.path.join(ROOT, "pages", n), cls.tmp.name)
        os.makedirs(os.path.join(cls.tmp.name, "lang"))
        shutil.copy(os.path.join(ROOT, "pages", "lang", "en.js"), os.path.join(cls.tmp.name, "lang"))
        with open(os.path.join(cls.tmp.name, "package.json"), "w") as f:
            f.write('{"type":"module"}')
        with open(os.path.join(cls.tmp.name, "drive.mjs"), "w") as f:
            f.write(DRIVER)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def js(self, op, *args, fetch_mode="", extra=""):
        r = subprocess.run(["node", "drive.mjs", json.dumps({"op": op, "args": args, "fetchMode": fetch_mode}), extra],
                           cwd=self.tmp.name, check=True, capture_output=True, text=True, timeout=60)
        return json.loads(r.stdout)

    # ---- loadIndex: anything but a list of records gives [] ----

    def test_load_index_failures_give_empty(self):
        for mode in ("404", "empty", "bad", "throw", "object"):
            self.assertEqual(self.js("loadIndex", "bench/index.json", fetch_mode=mode), [], mode)

    def test_load_index_keeps_valid_records_only(self):
        one = json.dumps(rec())
        self.assertEqual(len(self.js("loadIndex", "x", fetch_mode="one", extra=one)), 1)
        got = self.js("loadIndex", "x", fetch_mode="mixed", extra=one)
        self.assertEqual([r["label"] for r in got], ["M42 2026-11-29"])
        self.assertEqual(got[0]["cond"]["sqmFlags"], [])

    # ---- view 1: my rig, same settings ----

    def test_view1_two_matches_draw_points_only(self):
        v = self.js("view1", [rec()], [rec(lim=0.7), rec(lim=0.9)], {})
        self.assertEqual((v["count"], v["own"], v["empty"]), (2, 0, False))
        self.assertIn('class="pt"', v["svg"])
        self.assertIn('class="mine"', v["svg"])
        self.assertNotIn('class="med"', v["svg"])

    def test_view1_three_matches_draw_median_and_spread(self):
        v = self.js("view1", [rec(), rec(label="mine 2", lim=0.75)], [rec(lim=0.7), rec(lim=0.9), rec(lim=0.6)], {})
        self.assertEqual((v["count"], v["own"]), (4, 1))  # the second own image counts as a match, the first is the subject
        self.assertIn('class="med"', v["svg"])
        self.assertIn('class="spread"', v["svg"])

    def test_view1_excludes_other_rigs_and_settings(self):
        pool = [rec(eyepFl=25), rec(exp=5), rec(), rec(cls="stars")]
        v = self.js("view1", [rec()], pool, {})
        self.assertEqual(v["count"], 1)
        self.assertEqual(len(v["list"]), 1)

    def test_view1_no_nan_with_missing_measures(self):
        bad = rec()
        bad["meas"] = None
        v = self.js("view1", [rec()], [bad, rec(lim=None, snr=None)], {})
        self.assertEqual(v["count"], 2)
        self.assertNotIn("NaN", v["svg"])
        self.assertNotIn("undefined", v["svg"])

    def test_unknown_conditions_are_listed(self):
        other = rec()
        other["cond"]["sqm"] = None
        v = self.js("view1", [rec()], [other], {})
        self.assertEqual(v["list"][0]["unknown"], ["sqm"])

    # ---- view 2: my rig, any settings ----

    def test_view2_plots_limit_against_total_with_sqrt_line(self):
        pool = [rec(exp=5, gain=8, lim=1.1), rec(exp=30, frames=40, lim=0.4), rec(eyepFl=25)]
        v = self.js("view2", [rec()], pool, {})
        self.assertEqual(v["count"], 2)
        self.assertEqual(v["svg"].count('class="pt"'), 2)
        self.assertEqual(v["svg"].count('class="mine"'), 1)
        self.assertIn('class="ref"', v["svg"])

    def test_view2_divides_by_gain(self):
        # x8 with 8x the ADU/s is the same limit: it plots at my image's height
        v = self.js("view2", [rec()], [rec(gain=8, lim=1.6), rec(exp=30, lim=0.8)], {}, dict(y="ADU", yMag="MAG"))
        ys = [float(x) for x in re.findall(r'class="(?:pt|mine)" cx="[\d.-]+" cy="([\d.-]+)"', v["svg"])]
        self.assertEqual(len(ys), 3)
        self.assertEqual(ys[0], ys[2])  # the x8 point and mine
        self.assertIn(">ADU<", v["svg"])

    def test_view2_and_3_in_magnitudes(self):
        def m(mag, **kv):
            r = rec(**kv)
            r["meas"]["faintMag"] = mag
            return r
        v = self.js("view2", [m(14.0)], [m(14.5, exp=40), rec(exp=20)], {}, dict(y="ADU", yMag="MAG"))
        self.assertEqual(v["count"], 1)  # the match without a magnitude is not drawn
        self.assertIn(">MAG<", v["svg"])
        v = self.js("view3", [m(14.0)], [m(15.0, aperture=130, scale=5.0), m(13.0, aperture=60)], {})
        self.assertEqual(v["count"], 2)  # no scale band in magnitudes
        names = re.findall(r'<g class="rig"><text[^>]*>([^<]*)<', v["svg"])
        self.assertTrue(names[0].startswith("130 mm"), names)  # the faintest limit first

    # ---- view 3: any rig ----

    def test_view3_scale_band_without_magnitudes(self):
        v = self.js("view3", [rec()], [rec(aperture=130, scale=3.0), rec(aperture=130, scale=3.5), rec(aperture=130, scale=None)], {})
        self.assertEqual(v["count"], 2)
        self.assertEqual([x["unknown"] for x in v["list"]], [[], ["scale"]])

    def test_view3_groups_by_rig(self):
        pool = [rec(aperture=130, telFocal=650, lim=0.5), rec(aperture=130, telFocal=650, lim=0.6),
                rec(aperture=200, telFocal=1200, eyepFl=25, lim=0.3), rec(lim=0.8)]
        v = self.js("view3", [rec()], pool, {})
        self.assertEqual(v["count"], 4)
        self.assertEqual(v["svg"].count('class="rig"'), 3)  # 130/650, 200/1200 and mine (the 76/700 one is merged with mine)
        self.assertEqual(v["svg"].count('class="mine"'), 1)

    def test_view3_ignores_the_rig_but_not_the_sky(self):
        far = rec(aperture=130)
        far["cond"]["sqm"] = 18.0
        v = self.js("view3", [rec()], [far], {})
        self.assertEqual((v["count"], v["empty"]), (0, True))

    def test_svg_never_carries_foreign_text(self):
        evil = rec(aperture="<x onload=1>", camLens="<b>")
        v = self.js("view3", [rec()], [evil], {})
        self.assertNotIn("<x", v["svg"])
        self.assertNotIn("<b>", v["svg"])

    # ---- empty, count text, Measures table ----

    def test_empty_pool_is_empty(self):
        for name in ("view1", "view2", "view3"):
            v = self.js(name, [rec()], [], {})
            self.assertEqual((v["count"], v["own"], v["empty"], v["svg"]), (0, 0, True, ""), name)
            v = self.js(name, [], [rec()], {})
            self.assertTrue(v["empty"], name)

    def test_count_text(self):
        self.assertEqual(self.js("t", "cmpBenchCount", 12, 3), "12 match, 3 from this device")

    def test_measures_table_marks_differing_rows(self):
        a, b = rec(), rec(fwhm=11.0)
        rows = {r["key"]: r for r in self.js("measuresTable", [a, b])}
        self.assertTrue(rows["cmpMFwhmArcsec"]["differs"])
        self.assertFalse(rows["cmpMStars"]["differs"])
        self.assertEqual(rows["cmpMFwhmArcsec"]["values"], ["9.4", "11"])
        self.assertNotIn("cmpMLimitMag", rows)  # no SKYZP anywhere: ADU/s only

    def test_measures_table_jpeg_and_magnitude(self):
        a, j = rec(), rec(kind="jpeg")
        a["meas"]["faintMag"] = 14.25
        j["meas"] = None
        rows = {r["key"]: r for r in self.js("measuresTable", [a, j])}
        self.assertEqual(rows["cmpMLimitMag"]["values"], ["14.3", "-"])
        self.assertEqual(rows["cmpMStars"]["values"], ["40", "-"])
        self.assertFalse(rows["cmpMStars"]["differs"])  # a missing value is no difference, as in the header table

    def test_measures_table_undersampled_and_whole_counts(self):
        a, b = rec(), rec()
        a["meas"].update(stars=1234, fwhmPx=1.8, undersampled=True)
        rows = {r["key"]: r for r in self.js("measuresTable", [a, b], "under")}
        self.assertEqual(rows["cmpMStars"]["values"], ["1234", "40"])
        self.assertEqual(rows["cmpMFwhmPx"]["values"], ["1.8 (under)", "3.1"])


if __name__ == "__main__":
    unittest.main()
