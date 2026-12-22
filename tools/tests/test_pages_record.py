"""pages/record.js (the measurement record, the matching rules, the view 3 normalisation, the target class) in node on
synthetic cards in the shape pages/fits.js returns. Needs node (skipped without). No real image is used."""
import json
import math
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = """import * as R from "./record.js";
const { op, args } = JSON.parse(process.argv[2]);
console.log(JSON.stringify(R[op](...args)));
"""

MEAS = dict(stars=40, fwhmPx=3.1, fwhmArcsec=9.4, undersampled=False, bg=12.5, noise=1.7, snr=8.0,
            limit=dict(adus=0.8, mag=14.2), reason=None)


def cards(**kv):
    return [{"key": k.replace("_", "-"), "value": v, "comment": ""} for k, v in kv.items() if v is not None]


def iris(**kv):
    base = dict(OBJECT="M42", EXPTIME=10, GAIN=4, STACKCNT=20, IMAGETYP="LIGHT", FOCALLEN=600, APTDIA=76,
                TELFOCAL=700, EYEPFL=12.5, BARLOW=1, CAMLENS=3.6, CAMPOS="eyepiece", PIXSCALE=2.5,
                INSTRUME="OAC OV5640", OACTEMP="t20", SKYMAG=20.4, SKYFLAG="moon", SKYZP=18.3,
                SKYMETH="oac-sky 1", SKYALT=37, SKYALTB=30, DATE_OBS="2026-11-29T21:03:04")
    base.update(kv)
    return cards(**base)


# The same star field (one noise draw) read at x1 and at x8 (every ADU x8): measure() -> recordOf() -> the values views
# 2 and 3 plot.
GAIN = r"""
import { measure } from "./measure.js";
import { recordOf, perGain, normLimit } from "./record.js";
let seed = 99;
const rnd = () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed);
  t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
const gauss = () => Math.sqrt(-2 * Math.log(1 - rnd())) * Math.cos(2 * Math.PI * rnd());
const w = 400, h = 300, base = new Float32Array(w * h);
for (let i = 0; i < base.length; i++) base[i] = 3 + 0.6 * gauss();
for (let j = 0; j < 5; j++) for (let i = 0; i < 7; i++) {
  const sx = 30 + 55 * i, sy = 30 + 58 * j, f = 60 + 10 * (j * 7 + i), s = 1.7;
  for (let y = sy - 8; y <= sy + 8; y++) for (let x = sx - 8; x <= sx + 8; x++)
    base[y * w + x] += f * Math.exp(-((x - sx) ** 2 + (y - sy) ** 2) / (2 * s * s)) / (2 * Math.PI * s * s);
}
const card = (key, value) => ({ key, value, comment: "" });
const out = [1, 8].map((g) => {
  const m = measure({ w, h, data: base.map((v) => v * g) }, { bayer: true, scale: 2.5, satLevel: 250, exp: 10 });
  const rec = recordOf([card("EXPTIME", 10), card("GAIN", g), card("STACKCNT", 4), card("APTDIA", 76), card("TELFOCAL", 700),
    card("EYEPFL", 12.5), card("CAMLENS", 3.6), card("CAMPOS", "eyepiece"), card("PIXSCALE", 2.5)], m, {}, "fits");
  return { adus: rec.meas.limitAdus, perGain: perGain(rec), norm: normLimit(rec), stars: m.stars };
});
console.log(JSON.stringify(out));
"""


@unittest.skipUnless(shutil.which("node"), "node not found: record.js cannot run")
class RecordTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        for n in ("record.js", "labels.js", "reach.js", "measure.js", "imgcore.js"):
            shutil.copy(os.path.join(ROOT, "pages", n), cls.tmp.name)
        with open(os.path.join(cls.tmp.name, "package.json"), "w") as f:
            f.write('{"type":"module"}')
        with open(os.path.join(cls.tmp.name, "drive.mjs"), "w") as f:
            f.write(DRIVER)
        with open(os.path.join(cls.tmp.name, "gain.mjs"), "w") as f:
            f.write(GAIN)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def js(self, op, *args):
        r = subprocess.run(["node", "drive.mjs", json.dumps({"op": op, "args": args})], cwd=self.tmp.name, check=True,
                           capture_output=True, text=True, timeout=60)
        return json.loads(r.stdout)

    def rec(self, meas=MEAS, typed=None, kind="fits", **kv):
        return self.js("recordOf", iris(**kv), meas, typed or {}, kind)

    def match(self, a, b, view=1, tol=None):
        return self.js("match", a, b, view, tol or {})

    # ---- the record ----

    def test_record_fields(self):
        r = self.rec()
        self.assertEqual(r["meth"], "oac-measure 1")
        self.assertEqual(r["kind"], "stack")
        self.assertEqual(r["cls"], "dso")
        self.assertEqual(r["rig"], dict(aperture=76, telFocal=700, eyepFl=12.5, barlow=1, camLens=3.6, camPos="eyepiece",
                                        camera="OAC OV5640", scale=2.5))
        self.assertEqual(r["set"], dict(exp=10, gain=4, frames=20, total=200))
        self.assertEqual(r["cond"], dict(sqm=20.4, sqmFlags=["moon"], temp=20, latBand=None, altBand="30-40", moon=True,
                                         date="2026-11-29"))
        self.assertEqual(r["meas"]["stars"], 40)
        self.assertEqual(r["meas"]["faintMag"], 14.2)
        self.assertEqual(r["meas"]["limitAdus"], 0.8)
        self.assertEqual(r["typed"], [])
        self.assertNotIn("21:03", json.dumps(r))
        self.assertEqual(r["label"], "M42 2026-11-29")  # target + date, no file name

    def test_sky_test_version(self):
        self.assertIsNone(self.rec()["benchver"])
        self.assertEqual(self.rec(BENCHVER="oac-bench 1")["benchver"], "oac-bench 1")
        # a JPEG's UserComment carries it as a field of the same name
        j = self.js("recordOf", [{"key": "BENCHVER", "value": "oac-bench 1"}], None, {}, "jpeg")
        self.assertEqual(j["benchver"], "oac-bench 1")
        a, b = self.rec(BENCHVER="oac-bench 1"), self.rec(BENCHVER="oac-bench 1")
        for view in (1, 2, 3):
            self.assertTrue(self.match(a, b, view)["ok"], view)
            self.assertFalse(self.match(a, self.rec(BENCHVER="oac-bench 2"), view)["ok"], view)
            self.assertFalse(self.match(a, self.rec(), view)["ok"], view)  # a test never beside an ordinary image
            self.assertFalse(self.match(self.rec(), a, view)["ok"], view)
        self.assertTrue(self.match(self.rec(), self.rec())["ok"])  # not tests: unaffected

    def test_zenith_values(self):
        k = lambda alt: 0.25 * (1 / (math.sin(math.radians(alt)) + 0.50572 * (alt + 6.07995) ** -1.6364) - 1)
        r = self.rec(SKYALT=37, SKYALTB=None)  # from the band's middle, never the exact altitude
        self.assertAlmostEqual(r["limz"], 14.2 + k(35), places=9)
        self.assertAlmostEqual(r["sqmz"], 20.4 + k(35), places=9)
        self.assertEqual(self.rec(SKYALT=None, SKYALTB=30)["limz"], r["limz"])
        for none in (self.rec(SKYALT=None, SKYALTB=None), self.rec(SKYALT=None, SKYALTB=-10)):
            self.assertEqual((none["limz"], none["sqmz"]), (None, None))
        self.assertIsNone(self.rec(None)["limz"])
        # the sky at the zenith when both have it: 20.4 and 19.6 as measured, 20.68 and 20.27 at the zenith
        a, b = self.rec(SKYFLAG=None), self.rec(SKYFLAG=None, SKYMAG=19.6, SKYALT=15, SKYALTB=10)
        self.assertGreater(b["sqmz"], 20.2)
        self.assertTrue(self.match(a, b, 2, dict(alt=30))["ok"])
        self.assertFalse(self.match(a, dict(b, sqmz=None), 2, dict(alt=30))["ok"])

    def test_magnitude_only_with_zero_point(self):
        self.assertIsNone(self.rec(SKYZP=None)["meas"]["faintMag"])
        self.assertIsNone(self.rec(SKYMETH="other 2")["meas"]["faintMag"])
        self.assertEqual(self.rec(SKYZP=None)["meas"]["limitAdus"], 0.8)

    def test_kinds_and_no_measure(self):
        self.assertEqual(self.rec(STACKCNT=None)["kind"], "frame")
        self.assertEqual(self.rec(STACKCNT=None)["set"]["frames"], 1)
        j = self.js("recordOf", [{"key": "ExposureTime", "value": 6}, {"key": "ISOSpeedRatings", "value": 200},
                                 {"key": "DateTimeOriginal", "value": "2026:11:29 21:03:04"},
                                 {"key": "APTDIA", "value": 76}], None, {}, "jpeg")
        self.assertEqual((j["kind"], j["meas"], j["set"]["exp"], j["set"]["gain"], j["cond"]["date"]),
                         ("jpeg", None, 6, 2, "2026-11-29"))
        self.assertEqual(self.rec(None)["meas"], None)
        # a measure that found no stars: nulls, never NaN or a missing key
        m = self.rec(dict(MEAS, stars=0, fwhmPx=None, limit=None, reason="nostars"))["meas"]
        self.assertEqual((m["stars"], m["faintMag"], m["limitAdus"]), (0, None, None))

    def test_altitude_band_and_notemp(self):
        self.assertEqual(self.rec(SKYALT=37, SKYALTB=None)["cond"]["altBand"], "30-40")
        self.assertEqual(self.rec(SKYALT=None, SKYALTB=60)["cond"]["altBand"], "60-70")
        self.assertIsNone(self.rec(SKYALT=None, SKYALTB=None)["cond"]["altBand"])
        c = self.rec(OACTEMP="notemp", SKYMAG=None, SKYFLAG=None)["cond"]
        self.assertEqual((c["temp"], c["sqm"], c["sqmFlags"], c["moon"]), (None, None, [], False))
        self.assertEqual(self.rec(OACTEMP="t-5")["cond"]["temp"], -5)

    def test_site_never_in_record(self):
        site = dict(SITELAT=41.5037, SITELONG=-5.2517, GPSLatitude=41.5037, LAT_OBS=41.5037, LONG_OBS=-5.2517,
                    OBSGEO_B=41.5037, GPSLongitude=-5.2517)
        r = self.rec(**site)
        dump = json.dumps(r).lower()
        for bad in ("sitelat", "sitelong", "gps", "lat-obs", "long-obs", "obsgeo", "41.5037", "5.2517"):
            self.assertNotIn(bad, dump)
        self.assertEqual(r["cond"]["latBand"], None)
        # a site value hiding in a free-text key's value does not get through either
        r2 = self.rec(OBJECT="M42 SITELAT=41.5037")
        self.assertNotIn("41.5037", json.dumps(r2))

    def test_typed_values(self):
        no = iris(APTDIA=None, TELFOCAL=None, EYEPFL=None, BARLOW=None, CAMLENS=None, CAMPOS=None, INSTRUME=None)
        r = self.js("recordOf", no, MEAS, dict(aperture=76, telFocal=700, lat=41.5037, cls="planet"), "fits")
        self.assertEqual(r["rig"]["aperture"], 76)
        self.assertEqual(sorted(r["typed"]), ["aperture", "lat", "telFocal"])
        self.assertEqual(r["cls"], "planet")
        self.assertEqual(r["cond"]["latBand"], 40)  # rounded to 5 degrees, never the typed value
        self.assertNotIn("41.5037", json.dumps(r))
        # a card in the file wins over a typed value and is not listed as typed
        r = self.js("recordOf", iris(), MEAS, dict(aperture=102), "fits")
        self.assertEqual((r["rig"]["aperture"], r["typed"]), (76, []))

    # ---- matching ----

    def test_rig_must_be_equal(self):
        a = self.rec()
        self.assertEqual(self.match(a, self.rec()), dict(ok=True, unknown=["lat"]))  # no latitude typed yet
        for k, v in (("EYEPFL", 25), ("APTDIA", 102), ("TELFOCAL", 600), ("BARLOW", 2), ("CAMLENS", 4), ("CAMPOS", "prime"),
                     ("INSTRUME", "OAC X")):
            self.assertFalse(self.match(a, self.rec(**{k: v}))["ok"], k)
        self.assertFalse(self.match(a, self.rec(EYEPFL=None))["ok"])  # one has a value, the other none

    def test_zero_is_none_at_prime_focus(self):
        # m26: Iris writes EYEPFL = 0 and CAMLENS = 0 at prime focus; a file from before has no card: the same rig
        new, old = self.rec(EYEPFL=0, CAMLENS=0, CAMPOS="prime"), self.rec(EYEPFL=None, CAMLENS=None, CAMPOS="prime")
        self.assertEqual((new["rig"]["eyepFl"], new["rig"]["camLens"]), (None, None))
        self.assertTrue(self.match(new, old)["ok"])
        self.assertFalse(self.match(new, self.rec(CAMPOS="prime"))["ok"])  # an eyepiece rig is another one

    def test_object_field_is_no_target(self):
        r = self.rec(OBJECT="FIELD")
        self.assertEqual((r["label"], r["cls"]), ("2026-11-29", "stars"))
        self.assertEqual(self.rec(OBJECT="FIELD ")["cls"], "stars")
        self.assertEqual(self.rec(OBJECT="FIELDS")["label"], "FIELDS 2026-11-29")

    def test_sky_tolerance(self):
        a, b = self.rec(SKYMAG=20.4, SKYFLAG=None), self.rec(SKYMAG=20.8, SKYFLAG=None)
        self.assertTrue(self.match(a, b, 1, dict(sqm=0.5))["ok"])
        self.assertFalse(self.match(a, b, 1, dict(sqm=0.3))["ok"])
        self.assertTrue(self.match(a, b)["ok"])  # default 0.5

    def test_unknown_conditions_match_with_question_mark(self):
        a, b = self.rec(), self.rec(SKYMAG=None, SKYFLAG=None, OACTEMP="notemp", SKYALT=None, SKYALTB=None)
        self.assertEqual(self.match(a, b), dict(ok=True, unknown=["sqm", "temp", "lat", "alt"]))
        self.assertEqual(self.match(b, a)["unknown"], ["sqm", "temp", "lat", "alt"])
        only = self.rec(SKYMAG=None, SKYFLAG=None)
        self.assertEqual(self.match(a, only)["unknown"], ["sqm", "lat"])

    def test_floor_sky_matches_only_darker_or_equal(self):
        f = self.rec(SKYMAG=20.0, SKYFLAG="floor")
        self.assertTrue(self.match(f, self.rec(SKYMAG=20.5, SKYFLAG=None))["ok"])
        self.assertTrue(self.match(self.rec(SKYMAG=20.5, SKYFLAG=None), f)["ok"])
        self.assertTrue(self.match(f, self.rec(SKYMAG=22.0, SKYFLAG=None))["ok"])  # darker than the bound: fine
        self.assertFalse(self.match(f, self.rec(SKYMAG=19.6, SKYFLAG=None))["ok"])
        self.assertFalse(self.match(self.rec(SKYMAG=19.6, SKYFLAG=None), f)["ok"])

    def test_temperature(self):
        t = lambda c: self.rec(OACTEMP="t%d" % c)
        self.assertTrue(self.match(t(5), t(10))["ok"])
        self.assertTrue(self.match(t(0), t(5))["ok"])
        self.assertFalse(self.match(t(0), t(10))["ok"])
        self.assertFalse(self.match(t(5), t(15))["ok"])
        self.assertTrue(self.match(t(5), t(15), 1, dict(temp=10))["ok"])

    def test_latitude_and_altitude(self):
        typed = lambda lat, **kv: self.js("recordOf", iris(**kv), MEAS, dict(lat=lat), "fits")
        self.assertTrue(self.match(typed(40), typed(44))["ok"])
        self.assertFalse(self.match(typed(40), typed(50))["ok"])
        self.assertFalse(self.match(self.rec(SKYALT=37, SKYALTB=None), self.rec(SKYALT=None, SKYALTB=60))["ok"])
        self.assertTrue(self.match(self.rec(SKYALT=37, SKYALTB=None), self.rec(SKYALT=None, SKYALTB=40))["ok"])
        # view 3 asks for sky and temperature only
        self.assertTrue(self.match(typed(40), typed(70), 3)["ok"])

    def test_view1_needs_same_settings(self):
        a = self.rec()
        self.assertFalse(self.match(a, self.rec(EXPTIME=20))["ok"])
        self.assertFalse(self.match(a, self.rec(GAIN=2))["ok"])
        self.assertTrue(self.match(a, self.rec(EXPTIME=20), 2)["ok"])
        self.assertFalse(self.match(a, self.rec(STACKCNT=None))["ok"])  # a frame beside a stack
        self.assertTrue(self.match(a, self.rec(STACKCNT=40))["ok"])
        self.assertFalse(self.match(a, self.rec(STACKCNT=41))["ok"])
        self.assertTrue(self.match(a, self.rec(STACKCNT=10))["ok"])
        self.assertFalse(self.match(a, self.js("recordOf", iris(OBJECT="Jupiter"), MEAS, {}, "fits"))["ok"])  # class
        self.assertTrue(self.match(a, self.js("recordOf", iris(OBJECT="Jupiter"), MEAS, {}, "fits"), 2)["ok"])

    def test_view3_ignores_the_rig(self):
        a, b = self.rec(), self.rec(APTDIA=102, EYEPFL=25, CAMPOS="prime", EXPTIME=3, GAIN=1, STACKCNT=3)
        self.assertFalse(self.match(a, b, 1)["ok"])
        self.assertFalse(self.match(a, b, 2)["ok"])
        self.assertTrue(self.match(a, b, 3)["ok"])
        self.assertFalse(self.match(a, self.rec(APTDIA=102, SKYMAG=22.5, SKYFLAG=None), 3)["ok"])  # the sky still counts

    # ---- normalisation and target class ----

    def test_norm_limit(self):
        # eyepiece rig, d=76, fl=700, e=12.5 -> mag 56, exit pupil 1.357 mm; camera pupil 1.4: q=1.03 -> light 1
        a = self.rec()  # GAIN = 4: the limit in ADU/s is taken over the gain
        area = math.pi / 4 * 76 ** 2
        self.assertAlmostEqual(self.js("normLimit", a), 0.8 / 4 * math.sqrt(200) / area, places=9)
        self.assertIsNone(self.js("normLimit", self.rec(CAMPOS="finder")))  # reach.js's light assumes a Newtonian
        # a long eyepiece's exit pupil (25 mm: 2.7 mm) overfills the camera lens (1.4 mm): light < 1, the normalised
        # limit rises
        dim = self.rec(EYEPFL=25)
        q = 1.4 / (76 / (700 / 25))
        self.assertAlmostEqual(self.js("normLimit", dim), 0.8 / 4 * math.sqrt(200) / (min(1, q * q) * area), places=9)
        self.assertGreater(self.js("normLimit", dim), self.js("normLimit", a))
        self.assertIsNone(self.js("normLimit", self.rec(None)))
        self.assertIsNone(self.js("normLimit", self.rec(APTDIA=None)))
        self.assertIsNone(self.js("normLimit", self.rec(dict(MEAS, limit=None))))
        # in magnitudes: the limit for 1 s of total exposure, no area (SKYZP holds the rig's light)
        self.assertAlmostEqual(self.js("normLimit", a, True), 14.2 - 1.25 * math.log10(200), places=9)
        self.assertIsNone(self.js("normLimit", self.rec(SKYZP=None), True))

    def test_per_gain(self):
        self.assertAlmostEqual(self.js("perGain", self.rec(GAIN=8)), 0.1, places=9)
        self.assertAlmostEqual(self.js("perGain", self.rec(GAIN=None)), 0.8, places=9)  # no GAIN: x1
        self.assertIsNone(self.js("perGain", self.rec(None)))

    def test_same_field_at_x1_and_x8(self):
        r = subprocess.run(["node", "gain.mjs"], cwd=self.tmp.name, check=True, capture_output=True, text=True, timeout=60)
        x1, x8 = json.loads(r.stdout)
        self.assertGreater(x1["stars"], 10)
        self.assertGreater(x8["adus"], 6 * x1["adus"])  # ADU/s alone would call x8 about 8x worse
        for k in ("perGain", "norm"):
            self.assertLess(abs(x8[k] / x1[k] - 1), 0.05, k)

    def test_typed_scale_gives_fwhm_in_arcsec(self):
        r = self.js("recordOf", iris(PIXSCALE=None), dict(MEAS, fwhmArcsec=None), dict(scale=2), "fits")
        self.assertEqual((r["rig"]["scale"], r["meas"]["fwhmArcsec"], r["typed"]), (2, 6.2, ["scale"]))
        self.assertIsNone(self.js("recordOf", iris(PIXSCALE=None), dict(MEAS, fwhmArcsec=None), {}, "fits")["meas"]["fwhmArcsec"])

    def test_view3_scale_band(self):
        a = self.rec()
        self.assertTrue(self.match(a, self.rec(PIXSCALE=3.1), 3, dict(scale=0.25))["ok"])
        self.assertFalse(self.match(a, self.rec(PIXSCALE=3.2), 3, dict(scale=0.25))["ok"])
        self.assertTrue(self.match(a, self.rec(PIXSCALE=3.2), 3)["ok"])  # no band asked (magnitudes)
        self.assertEqual(self.match(a, self.rec(PIXSCALE=None), 3, dict(scale=0.25))["unknown"], ["scale"])

    def test_old_file_with_the_form_matches_an_m18_file(self):
        # a pre-m18 Iris stack: no optics cards (only FOCALLEN, PIXSCALE), no INSTRUME; the user fills the form, the
        # Barlow left empty
        old = iris(APTDIA=None, TELFOCAL=None, EYEPFL=None, BARLOW=None, CAMLENS=None, CAMPOS=None, INSTRUME=None)
        typed = dict(aperture=76, telFocal=700, eyepFl=12.5, camLens=3.6, camPos="eyepiece", camera="OAC OV5640")
        r = self.js("recordOf", old, MEAS, typed, "fits")
        self.assertEqual(r["rig"], self.rec()["rig"])
        self.assertEqual(self.match(r, self.rec())["ok"], True)
        self.assertEqual(self.match(self.rec(), r)["ok"], True)
        self.assertNotIn("barlow", r["typed"])

    def test_target_class(self):
        for name, cls in (("", "stars"), ("  ", "stars"), (None, "stars"), ("M42", "dso"), ("NGC 7000", "dso"),
                          ("Jupiter", "planet"), ("saturn", "planet"), ("Moon", "moon"), ("moon", "moon"),
                          ("Vega", "dso")):
            self.assertEqual(self.js("targetClass", name), cls, name)


if __name__ == "__main__":
    unittest.main()
