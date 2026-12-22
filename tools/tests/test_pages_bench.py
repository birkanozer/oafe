"""pages/bench.js (the Measures table rows, the three Benchmark views as SVG strings, the image database's index loader and the Gallery's filters) in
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
let { op, args, status, body } = JSON.parse(process.argv[2]);
globalThis.fetch = async () => {
  if (status === 0) throw new TypeError("offline");
  if (body.times) body = { format: body.format, entries: [...body.entries, ...Array(body.times).fill(body.fill)] }; // too long for argv
  const text = body.pad ? body.pad.padEnd(4000001) : typeof body === "string" ? body : JSON.stringify(body);
  if (body.endless) return new Response(new ReadableStream({ pull(c) { pulled += 1e6; c.enqueue(new Uint8Array(1e6)); }, cancel() { stopped = true; } }),
    { status, headers: body.length ? { "content-length": body.length } : {} });
  return new Response(text, { status });
};
let pulled = 0, stopped = false;
if (op === "gallery") args[2] = new Set(args[2]);
const f = op === "t" ? t : B[op];
let out;
try { out = await f(...args); } catch (e) { out = { error: e.message }; }
if (out instanceof ArrayBuffer) out = { bytes: out.byteLength };
console.log(JSON.stringify(body?.endless ? { ...out, pulled, stopped } : out));
"""


def rec(label="M42 2026-11-29", exp=10, gain=4, frames=20, cls="dso", kind="stack", lim=0.8, fwhm=9.4, snr=8.0, **rig):
    r = dict(aperture=76, telFocal=700, eyepFl=12.5, barlow=1, camLens=3.6, camPos="eyepiece", camera="OAC OV5640",
             scale=2.5)
    r.update(rig)
    return dict(meth="oac-measure 1", label=label, kind=kind, cls=cls, rig=r,
                cond=dict(sqm=20.4, sqmFlags=[], temp=20, latBand=50, altBand="30-40", moon=False, date="2026-11-29"),
                set=dict(exp=exp, gain=gain, frames=frames, total=exp * frames),
                meas=dict(stars=40, fwhmPx=3.1, fwhmArcsec=fwhm, undersampled=False, bg=12.5, noise=1.7, snr=snr,
                          limitAdus=lim, faintMag=None), typed=[])


RAW, SHA = "https://raw.githubusercontent.com/birkanozer/openastrocam-images/", "0123456789abcdef" * 2 + "01234567"
NAME = "example-user_M27_0.5x4_n30_20270112_ab12"


def entry(**kv):
    url = RAW + SHA + "/images/" + NAME
    return dict(dict(name="other", record=rec(), credit="Test Contributor", line="x", cla="1", fits=url + ".fits", jpg=url + ".jpg",
                     bytes=5, sha256="0"), **kv)


@unittest.skipUnless(shutil.which("node"), "node not found: bench.js cannot run")
class BenchTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        for n in ("bench.js", "record.js", "labels.js", "reach.js", "text.js", "contrib.js", "fits.js", "measure.js", "imgcore.js"):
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

    def js(self, op, *args, status=200, body=""):
        r = subprocess.run(["node", "drive.mjs", json.dumps({"op": op, "args": args, "status": status, "body": body})],
                           cwd=self.tmp.name, check=True, capture_output=True, text=True, timeout=60)
        return json.loads(r.stdout)

    # ---- loadIndex: untrusted, a state for each failure, a bad entry left out ----

    def load(self, *entries):
        r = self.js("loadIndex", "x", body=dict(format="oac-index 1", entries=entries))
        self.assertEqual(r["state"], "ok")
        return r["entries"]

    def test_load_index_states(self):
        for state, status, body in (("closed", 404, ""), ("bad", 500, ""), ("offline", 0, ""), ("bad", 200, "{bad"), ("bad", 200, []),
                                    ("bad", 200, "null"), ("bad", 200, dict(format="oac-index 2", entries=[])),
                                    ("bad", 200, dict(format="oac-index 1", entries={})),
                                    ("big", 200, dict(pad='{"format":"oac-index 1","entries":[]}'))):
            self.assertEqual(self.js("loadIndex", "x", status=status, body=body), dict(state=state, entries=[], cut=False), (state, status))
        self.assertEqual(self.load(), [])

    def test_downloads_stop_at_the_cap(self):
        for op, arg, want, cap in (("loadIndex", "x", dict(state="big", entries=[], cut=False), 4e6), ("fetchFits", dict(fits="x"), dict(error="fits"), 6e6)):
            got = self.js(op, arg, body=dict(endless=1))
            self.assertLessEqual(got.pop("pulled"), cap + 3e6, op)
            self.assertEqual(got, dict(want, stopped=True), op)
            got = self.js(op, arg, body=dict(endless=1, length="7000000"))
            self.assertLessEqual(got.pop("pulled"), 1e6, op)  # refused by its header: nothing read
            self.assertEqual(got, dict(want, stopped=True), op)
        self.assertEqual(self.js("fetchFits", dict(fits="x"), body="abc"), dict(bytes=3))
        self.assertEqual(self.js("fetchFits", dict(fits="x"), status=404), dict(error="fits"))

    def test_load_index_uses_the_newest_2000(self):
        small = dict(entry(), record=dict(meth="oac-measure 1", rig={}, cond={}, set={}))
        got = self.js("loadIndex", "x", body=dict(format="oac-index 1", entries=[entry(record=5)], fill=small, times=2000))
        self.assertEqual((got["state"], len(got["entries"]), got["cut"]), ("ok", 1999, True))
        self.assertFalse(self.js("loadIndex", "x", body=dict(format="oac-index 1", entries=[], fill=small, times=2000))["cut"])

    def test_load_index_drops_bad_entries_only(self):
        good = entry()
        bad = [None, 5, [], {}, entry(record=None), entry(record=dict(rec(), meth="other")), entry(credit=None), entry(credit=" "),
               entry(credit="a\u202eb"), entry(credit="x" * 121)]
        self.assertEqual([e["name"] for e in self.load(*bad, good)], [NAME])
        got = self.load(good)[0]
        self.assertEqual(set(got), {"name", "record", "line", "fits", "jpg"})
        self.assertEqual(got["line"], "Photo: Test Contributor / OpenAstroCam Images (github.com/birkanozer/openastrocam-images), CC BY-NC 4.0")

    def test_load_index_urls(self):
        c = RAW + SHA + "/images/"
        for u in ("https://example.com/" + SHA + "/images/a", RAW + "main/images/a", c + "../../../../o/r/a", c + "..%2f..%2fa", c + "%2e%2e/a",
                  c + "a/b", c + "a\\b", c + "a?x", c + "a#x", c + "..", c + "a..b", c, RAW.replace("https", "http") + SHA + "/images/a",
                  RAW.replace("raw.", "raw.x@") + SHA + "/images/a", "javascript:alert(1)//" + c + "a", c + "a\n", " " + c + "a"):
            self.assertEqual(self.load(entry(fits=u + ".fits", jpg=u + ".jpg")), [], u)
        self.assertEqual(self.load(entry(jpg=c + "other.jpg"), entry(fits=c + NAME), entry(fits=None), entry(jpg=5)), [])

    def test_load_index_rebuilds_the_record(self):
        trap = {"toString": 1, "valueOf": 1}  # turning it into a text or a number throws
        r = rec(aperture=trap, camera=trap, barlow=None)
        r.update(label=trap, benchver=trap, limz="14", sqmz=20.6, extra="x")
        r["cond"].update(sqmFlags=["floor", trap], altBand=trap, date=trap, sqm="20")
        r["meas"].update(snr=trap)
        got = self.load(entry(record=r))[0]["record"]
        self.assertEqual((got["rig"]["aperture"], got["rig"]["camera"], got["rig"]["barlow"], got["label"], got["benchver"]), (None, None, 1, "", None))
        self.assertEqual((got["cond"]["sqmFlags"], got["cond"]["altBand"], got["cond"]["sqm"], got["meas"]["snr"]), (["floor"], None, None, None))
        self.assertEqual((got["limz"], got["sqmz"]), (None, 20.6))
        self.assertNotIn("extra", got)
        self.assertEqual({k: v for k, v in self.load(entry())[0]["record"].items() if v is not None}, {k: v for k, v in rec().items() if k != "typed"})

    # ---- the Gallery's filters ----

    def shown(self, me, *recs, off=(), tol=None, tests=False):
        got = self.js("gallery", me, [dict(name=str(i), record=r) for i, r in enumerate(recs)], off, tol or {}, tests)
        return [int(e["name"]) for e in got]

    def test_gallery_filters(self):
        def cond(**kv):
            r = rec()
            r["cond"].update(kv)
            return r
        others = dict(lat=cond(latBand=40), camera=rec(camera="X"), tel=rec(telFocal=1300), eye=rec(eyepFl=25), barlow=rec(barlow=2),
                      temp=cond(temp=0), sqm=cond(sqm=18.0))
        self.assertEqual(self.js("chipsOf", rec()), list(others))
        for id_, r in others.items():
            self.assertEqual(self.shown(rec(), rec(), r), [0], id_)
            self.assertEqual(self.shown(rec(), rec(), r, off=[id_]), [0, 1], id_)
        self.assertEqual(self.shown(rec(), cond(altBand="80-90"), rec(exp=1, gain=1)), [0, 1])  # no such filter
        for id_ in ("temp", "sqm"):  # not measured (notemp, no SKYMAG): out of that filter, in when it is off or has nothing to ask
            self.assertEqual(self.shown(rec(), cond(**{id_: None})), [], id_)
            self.assertEqual(self.shown(rec(), cond(**{id_: None}), off=[id_]), [0], id_)
            self.assertEqual(self.shown(cond(**{id_: None}), cond(**{id_: None}), rec()), [0, 1], id_)
        self.assertEqual(self.shown(rec(), cond(latBand=None)), [0])
        self.assertEqual(self.shown(rec(), rec(camLens=3.55335), rec(camLens=3.2), rec(camLens=None)), [0])  # Iris's "Use measured"
        self.assertEqual(self.shown(None, *others.values()), list(range(7)))
        me = rec(eyepFl=None, camPos=None, camera=None, camLens=None, barlow=None)  # the calculator's telescope: nothing else asked
        me["cond"].update(sqm=None, temp=None, latBand=None)
        self.assertEqual(self.js("chipsOf", me), ["tel"])
        self.assertEqual(self.shown(me, *others.values()), [0, 1, 3, 4, 5, 6])

    def test_gallery_standard_tests(self):
        v1, v2 = dict(rec(), benchver="oac-bench 1"), dict(rec(), benchver="oac-bench 2")
        self.assertEqual(self.shown(rec(), v1, rec()), [1])  # an ordinary image never matches a test
        self.assertEqual(self.shown(v1, v1, v2, rec()), [0])
        self.assertEqual(self.shown(v1, v2, rec(), off=self.js("chipsOf", v1)), [])  # no filter widens it
        self.assertEqual(self.shown(rec(), v1, rec(), tests=True), [0, 1])
        for view in ("view1", "view2", "view3"):
            self.assertEqual(self.js(view, [v1], [v1, v2, rec()], {})["count"], 1, view)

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

    def test_views_2_and_3_at_the_zenith_only_when_all_have_it(self):
        def m(mag, limz, **kv):
            r = dict(rec(**kv), limz=limz)
            r["meas"]["faintMag"] = mag
            return r
        lab = dict(yMag="MAG", yZen="ZEN")
        me, low, raw = m(14.0, 14.1), m(13.0, 14.1, exp=40), m(14.5, None, exp=30)
        v = self.js("view2", [me], [low], {}, lab)
        self.assertIn(">ZEN<", v["svg"])
        ys = re.findall(r'class="(?:pt|mine)" cx="[\d.-]+" cy="([\d.-]+)"', v["svg"])
        self.assertEqual(ys[0], ys[1])
        v = self.js("view2", [me], [low, raw], {}, lab)
        self.assertEqual(v["count"], 2)
        self.assertIn(">MAG<", v["svg"])
        names = lambda pool: re.findall(r'<g class="rig"><text[^>]*>([^<]*)<', self.js("view3", [me], pool, {})["svg"])
        a, b = m(14.0, 15.0, aperture=130), m(14.5, 14.6, aperture=60)
        self.assertTrue(names([a, b])[0].startswith("130 mm"))
        self.assertTrue(names([a, dict(b, limz=None)])[0].startswith("60 mm"))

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
