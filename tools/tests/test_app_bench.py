"""app/benchkit.js (the Camera page's Sky test card, m21: checks, the field, the times, the result body with its zenith
values) and pages/measure.js's airmass / toZenith (the m21 amendment) under node. Needs node (skipped without)."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = r"""
import * as K from "./benchkit.js";
import * as A from "./astro.js";
import { airmass, toZenith } from "./measure.js";
const out = {};
out.am = [airmass(90), airmass(30), toZenith(13, 90), toZenith(13, 30)];
const ok = { prime: true, clock: true, site: true, home: true, lat: 41, stars: true, scale: 2.5, idle: true };
const lv = (c) => Object.fromEntries(K.checks(c).map((x) => [x.k, x.lv]));
out.checks = {
  ok: lv(ok), readyOk: K.ready(K.checks(ok)),
  haze: lv({ ...ok, lat: 30 }), readyHaze: K.ready(K.checks({ ...ok, lat: 30 })),
  low: lv({ ...ok, lat: 19.9 }), south: lv({ ...ok, lat: -33 }), nolat: lv({ ...ok, lat: null }),
  watcher: K.ready(K.checks({ ...ok, prime: false })), busy: K.ready(K.checks({ ...ok, idle: false })),
  noopt: lv({ ...ok, scale: null }).bnRdOptics, nostars: K.ready(K.checks({ ...ok, stars: false })),
};
// The field precessed to 2026-12-20: still within a degree of J2000 near the pole, and not the J2000 values.
const jd = A.jdOf(new Date(Date.UTC(2026, 11, 20, 21)));
const p = K.fieldOfDate(jd);
out.field = { sep: A.separation(p.ra, p.dec, 190, 89), j2000: K.fieldOfDate(2451545.0) };
out.times = [K.minutesOf("short"), K.minutesOf("long"), K.REPEAT_MIN];
out.mid = [K.runMid("BENCH-NPS1_10s_x2_n10_20261220213000")?.toISOString(), K.runMid("BENCH-NPS1_25s_x4_n10_20261220213000-2")?.toISOString(),
  K.runMid("M42_10s_x2_n10_S0001"), K.runMid("")];
const site = { lat: 41, lonEast: 29 }, id = "BENCH-NPS1_10s_x2_n10_20261220213000";
out.alt = { exact: K.altOf(id, "exact", site), lat: K.altOf(id, "lat", site), fuzzy: K.altOf(id, "fuzzy", site),
  off: K.altOf(id, "off", site), nosite: K.altOf(id, "exact", null), noid: K.altOf("x", "exact", site) };
const meas = { stars: 42, fwhmPx: 3.14159265, fwhmArcsec: 7.123456789, bg: -1.5, noise: 2, snr: 33.3, limit: { adus: 0.0123456789, mag: 12.3456789 } };
const cards = [{ key: "SKYMAG", value: 20.41 }, { key: "SKYMETH", value: "oafe-sky 1" }];
out.res = { band: K.resultOf(meas, cards, 45), off: K.resultOf(meas, cards, null),
  nomag: K.resultOf({ ...meas, limit: { adus: 0.5, mag: null } }, [], 45), none: K.resultOf({ stars: 0, fwhmPx: null, fwhmArcsec: null, bg: NaN, noise: null, snr: null, limit: null }, null, 45) };
out.lim = [K.limitOf(out.res.band), K.limitOf(out.res.off), K.limitOf(out.res.nomag), K.limitOf(null)];
out.flags = [K.noMag(out.res.nomag), K.noMag(out.res.band), K.standard({ bench: { end: "tracking" } }), K.standard({ bench: { end: "ok" } })];
const it = (optics, campos, ver) => ({ optics, bench: { campos, ver } });
out.same = [K.sameRig(it("25 mm", "eyepiece"), it("25 mm", "eyepiece")), K.sameRig(it("25 mm", "eyepiece"), it("25 mm", "finder")),
  K.sameRig(it("25 mm", "eyepiece"), it("12.5 mm", "eyepiece")), K.sameRig(it("25 mm", "eyepiece", 1), it("25 mm", "eyepiece", 2)),
  K.sameRig(it("25 mm", "eyepiece", 1), it("25 mm", "eyepiece"))];
// A failed test (no FITS) is noted and the older ones are still measured; an abort ends the run there.
const done = [], steps = [];
const one = async (x) => { if (x === "b") throw new Error("gone"); if (x === "d") throw Object.assign(new Error("x"), { name: "AbortError" }); done.push(x); };
const f1 = await K.measureEach(["a", "b", "c"], one, (e) => e.name === "AbortError", (i, n) => steps.push(i + "/" + n));
const f2 = await K.measureEach(["d", "e"], one, (e) => e.name === "AbortError");
out.each = { done, steps, f1: f1.map((f) => [f.it, f.err.message]), f2: f2.map((f) => f.it) };
console.log(JSON.stringify(out));
"""


@unittest.skipUnless(shutil.which("node"), "node not found: benchkit.js cannot run")
class BenchKit(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as d:
            for n in ("benchkit.js", "astro.js", "measure.js", "imgcore.js"):
                shutil.copy(os.path.join(ROOT, "app", n), d)
            with open(os.path.join(d, "package.json"), "w") as f:
                f.write('{"type":"module"}')
            with open(os.path.join(d, "drv.js"), "w") as f:
                f.write(DRIVER)
            cls.o = json.loads(subprocess.run(["node", "drv.js"], cwd=d, check=True, capture_output=True, text=True).stdout)

    def test_airmass(self):
        am90, am30, z90, z30 = self.o["am"]
        self.assertAlmostEqual(am90, 1, delta=1e-3)
        self.assertAlmostEqual(am30, 1.995, delta=2e-3)
        self.assertAlmostEqual(z90, 13, delta=1e-3)
        self.assertAlmostEqual(z30, 13.249, delta=1e-3)

    def test_checks(self):
        c = self.o["checks"]
        self.assertEqual(set(c["ok"].values()), {"ok"})
        self.assertTrue(c["readyOk"])
        self.assertEqual(c["haze"]["bnRdHaze"], "warn")
        self.assertTrue(c["readyHaze"])  # a warning, not a refusal
        self.assertEqual(c["low"]["bnRdLowLat"], "no")
        self.assertEqual(c["south"]["bnRdSouth"], "no")
        self.assertEqual(c["nolat"]["bnRdNorth"], "no")
        self.assertFalse(c["watcher"])
        self.assertFalse(c["busy"])
        self.assertEqual(c["noopt"], "no")
        self.assertFalse(c["nostars"])

    def test_field(self):
        f = self.o["field"]
        self.assertGreater(f["sep"], 0.05)  # precessed: not sent as J2000
        self.assertLess(f["sep"], 1)
        self.assertAlmostEqual(f["j2000"]["ra"], 190, places=6)
        self.assertAlmostEqual(f["j2000"]["dec"], 89, places=6)

    def test_times(self):
        self.assertEqual(self.o["times"], [6, 38, 4.5])
        self.assertEqual(self.o["mid"], ["2026-12-20T21:30:50.000Z", "2026-12-20T21:32:05.000Z", None, None])

    def test_altitude_follows_the_location_mode(self):
        a = self.o["alt"]
        self.assertAlmostEqual(a["exact"], 41, delta=1.1)  # the field's altitude is the latitude +-1 deg
        self.assertEqual(a["lat"], 45)  # the 10 degree band's middle
        self.assertEqual(a["fuzzy"], 45)
        self.assertIsNone(a["off"])
        self.assertIsNone(a["nosite"])
        self.assertIsNone(a["noid"])

    def test_result(self):
        r = self.o["res"]
        b = r["band"]
        self.assertEqual(list(b), ["stars", "fwhm", "fwhmpx", "bg", "noise", "snr", "lim", "limmag", "sqm", "limz", "sqmz", "am"])
        self.assertEqual((b["stars"], b["fwhm"], b["fwhmpx"], b["bg"], b["lim"], b["limmag"], b["sqm"]),
                         (42, 7.12346, 3.14159, -1.5, 0.0123457, 12.3457, 20.41))
        self.assertEqual(b["am"], 1.41)
        self.assertAlmostEqual(b["limz"], 12.3457 + 0.25 * 0.41, delta=2e-3)
        self.assertAlmostEqual(b["sqmz"], 20.41 + 0.25 * 0.41, delta=2e-3)
        off = r["off"]
        self.assertEqual((off["limz"], off["sqmz"], off["am"]), (None, None, None))
        self.assertEqual(off["limmag"], 12.3457)
        self.assertEqual((r["nomag"]["limmag"], r["nomag"]["limz"], r["nomag"]["sqm"], r["nomag"]["lim"]), (None, None, None, 0.5))
        self.assertEqual(r["none"], {"stars": 0, "fwhm": None, "fwhmpx": None, "bg": None, "noise": None, "snr": None, "lim": None,
                                     "limmag": None, "sqm": None, "limz": None, "sqmz": None, "am": 1.41})
        self.assertLess(len(json.dumps({"result": {"night": "2026-12-20", "id": "BENCH-NPS1_10s_x2_n10_20261220213000",
                                                   "meas": b}}, separators=(",", ":"))), 512)  # the Link's body cap

    def test_limit_and_flags(self):
        band, off, nomag, none = self.o["lim"]
        self.assertTrue(band["zenith"])
        self.assertEqual(off, {"mag": 12.3457, "zenith": False})
        self.assertIsNone(nomag)
        self.assertIsNone(none)
        self.assertEqual(self.o["flags"], [True, False, False, True])
        self.assertEqual(self.o["same"], [True, False, False, False, True])  # another test version never compares

    def test_measure_each_goes_on_past_a_failure(self):
        e = self.o["each"]
        self.assertEqual(e["done"], ["a", "c"])  # "b" failed (its FITS is gone): "c" is still measured
        self.assertEqual(e["f1"], [["b", "gone"]])
        self.assertEqual(e["steps"], ["0/3", "1/3", "2/3"])
        self.assertEqual(e["f2"], ["d"])  # an abort (STOP, page change) ends the run: "e" waits


if __name__ == "__main__":
    unittest.main()
