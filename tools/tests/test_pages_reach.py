"""pages/reach.js (the Pages calculator's model) against firmware/link/tools/reach_estimate.py (the reference) on the
same made-up objects, rigs, sites and Moon geometries; reach.js's page-only helpers (lists, the eyepiece x Barlow
table, the stored rig, the session planner); and tools/make_pages_ngc.py's rows. Needs node for the JS half (skipped
without). Every object below is made up (no OpenNGC row is copied)."""
import datetime as dt
import json
import math
import os
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "firmware", "link", "tools"))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import reach_estimate as R  # noqa: E402
import make_pages_ngc  # noqa: E402

G = list(R.GROUPS)
# [name, m, common, group, ra, dec, a, mag, sb]: bright and faint galaxies (one only by its core, one too faint even
# there, one too faint to try the core), nebulae (bright, faint, no surface brightness), a globular, open clusters
# (bright, too faint, no magnitude), far south and circumpolar positions.
ROWS = [
    ["NGC 1", "", "", 0, 10.5, 41.2, 3.0, 9.1, 21.0],
    ["NGC 2", "31", "Made-up Galaxy", 0, 150.2, 69.1, 11.0, 8.4, 22.6],
    ["NGC 3", "", "", 0, 200.0, 47.0, 5.0, 12.5, 23.8],
    ["NGC 4", "", "", 0, 300.0, -20.0, 1.0, 13.0, 25.5],
    ["NGC 5", "57", "Made-up Ring", 1, 283.4, 33.0, 1.4, 8.8, 17.5],
    ["NGC 6", "", "", 1, 84.1, -5.4, 60.0, 4.0, 21.9],
    ["NGC 7", "", "", 1, 30.0, 10.0, None, None, None],
    ["NGC 8", "13", "", 2, 250.4, 36.5, 20.0, 5.8, 20.3],
    ["NGC 9", "45", "", 3, 56.8, 24.1, 110.0, 1.6, None],
    ["NGC 10", "", "", 3, 120.0, -60.0, 5.0, 11.5, None],
    ["NGC 11", "", "", 3, 330.0, 50.0, 5.0, None, None],
    ["NGC 12", "", "", 1, 270.0, -80.0, 4.0, 9.0, 20.0],
    ["NGC 13", "", "", 0, 15.0, 85.0, 2.0, 11.0, 22.0],
]
DEFAULT = dict(d=76, fl=700, eyepieces=[25, 12.5, 8], barlows=[1, 2, 3, 0.5], camFl=3.6, pixUm=1.4, w=2556, h=1920,
               pupil=1.4, afov=50, sky=20.5)
OTHER = dict(d=102, fl=600, eyepieces=[20, 6], barlows=[1, 2.5], camFl=4.0, pixUm=2.0, w=1600, h=1200, pupil=2.0,
             afov=62, sky=19.3)
# Another camera profile (tp, noise, exp, bin as the page passes them): the camera numbers reach the model the same way.
CAMERA = dict(OTHER, tp=0.4, noise=3.0, exp=60, bin=1, sky=21.5)
# lat, lon, y, m, d: the first is also scanned over the year (counts); the rest compare the night's minutes.
SITES = [[40, 30, 2026, 12, 7], [-33.9, 18.4, 2026, 6, 21], [51.5, -0.13, 2027, 3, 20], [35, -120.5, 2026, 12, 30],
         [64.8, -147.7, 2026, 6, 21]]

DRIVER = r"""
import * as M from "./reach.mjs";
let s = ""; process.stdin.on("data", (c) => (s += c)).on("end", () => {
  const out = JSON.parse(s).map(({ p, rows, sites }) => {
    const objs = rows.map(M.obj);
    const nights = sites.map(([la, lo, y, m, d]) => { const r = M.darkMinutes(objs, la, lo, y, m, d); return Array.from(r.mins); });
    const [la, lo, y, m, d] = sites[0];
    const best = new Array(objs.length).fill(0);
    for (let k = 0; k < 365; k += 7) M.darkMinutes(objs, la, lo, y, m, d + k).mins.forEach((v, i) => (best[i] = Math.max(best[i], v)));
    const combos = [];
    for (const e of p.eyepieces) for (const bl of p.barlows) {
      const o = M.optics(p, e, bl);
      const pre = objs.map((ob) => { const sb = M.presetSb(p, o, ob); return sb == null ? null : M.SNR.map((x) => M.frames(p, o, sb, x)); });
      const c = M.count(p, o, objs, nights[0], best);
      combos.push({ o: [o.fw, o.fh, o.light, o.scale], need: objs.map((ob) => M.neededFrames(p, o, ob)), pre, cnt: c.cnt, mes: c.mes });
    }
    return { nights, best, combos };
  });
  process.stdout.write(JSON.stringify(out));
});
"""


CAMERA_KEYS = {"tp": "THROUGHPUT", "noise": "NOISE_E", "exp": "EXP", "bin": "BIN"}


def python_case(p):
    saved = {k: getattr(R, k) for k in ("D", "TEL_FL", "CAM_FL", "PIX_UM", "W", "H", "LENS_PUPIL", "AFOV", "SKY",
                                         "CLEAR_CM2", *CAMERA_KEYS.values())}
    R.D, R.TEL_FL, R.CAM_FL, R.PIX_UM, R.W, R.H = p["d"], p["fl"], p["camFl"], p["pixUm"], p["w"], p["h"]
    R.LENS_PUPIL, R.AFOV, R.SKY, R.CLEAR_CM2 = p["pupil"], p["afov"], p["sky"], 42.0 * (p["d"] / 76.0) ** 2
    for k, g in CAMERA_KEYS.items():
        if k in p:
            setattr(R, g, p[k])
    try:
        objs = [dict(name=r[0], m=r[1], common=r[2], group=G[r[3]], ra=r[4], dec=r[5], a=r[6], mag=r[7], sb=r[8])
                for r in ROWS]
        nights = [R.dark_minutes(objs, la, lo, dt.date(y, m, d)) for la, lo, y, m, d in SITES]
        la, lo, y, m, d = SITES[0]
        best = [0] * len(objs)
        for k in range(0, 365, 7):
            best = list(map(max, best, R.dark_minutes(objs, la, lo, dt.date(y, m, d) + dt.timedelta(days=k))))
        combos = []
        for e in p["eyepieces"]:
            for bl in p["barlows"]:
                o = R.optics(e, bl)
                pre = []
                for ob in objs:
                    if ob["group"] == "Open clusters" or ob["sb"] is None:
                        pre.append(None)
                        continue
                    sb = ob["sb"]
                    if ob["group"] == "Galaxies" and R.frames(o, sb, 10) > R.MAX_FRAMES and (ob["mag"] or 99) <= R.CORE_MAG:
                        sb -= R.CORE_GAIN
                    pre.append([R.frames(o, sb, s) for s in (5, 10, 20)])
                cnt, mes = R.count(o, objs, nights[0], best)
                combos.append(dict(o=[o["fw"], o["fh"], o["light"], o["scale"]],
                                   need=[R.needed_frames(o, ob) for ob in objs], pre=pre,
                                   cnt=[cnt[g] for g in G], mes=mes))
        return dict(nights=nights, best=best, combos=combos)
    finally:
        for k, v in saved.items():
            setattr(R, k, v)


@unittest.skipUnless(shutil.which("node"), "node not found: the JS half of the cross-check cannot run")
class CrossCheck(unittest.TestCase):
    def test_same_numbers(self):
        cases = [DEFAULT, OTHER, CAMERA]
        with tempfile.TemporaryDirectory() as d:
            shutil.copy(os.path.join(ROOT, "pages", "reach.js"), os.path.join(d, "reach.mjs"))
            with open(os.path.join(d, "drive.mjs"), "w") as f:
                f.write(DRIVER)
            js = json.loads(subprocess.run(["node", "drive.mjs"], cwd=d, check=True, capture_output=True, text=True,
                                           input=json.dumps([dict(p=p, rows=ROWS, sites=SITES) for p in cases])).stdout)
        for p, j in zip(cases, js):
            py = python_case(p)
            self.assertEqual(py["nights"], j["nights"])
            self.assertEqual(py["best"], j["best"])
            self.assertEqual(len(py["combos"]), len(j["combos"]))
            for a, b in zip(py["combos"], j["combos"]):
                for x, y in zip(a["o"], b["o"]):
                    self.assertAlmostEqual(x, y, places=9)
                for k in ("need", "pre", "cnt", "mes"):
                    self.assertEqual(a[k], b[k], k)
        # the fixture reaches every branch: something counted tonight, the core fallback, over the frame limit
        py = python_case(DEFAULT)
        self.assertTrue(any(sum(c[0] for c in x["cnt"]) for x in py["combos"]))
        self.assertTrue(any(v and v > R.MAX_FRAMES for x in py["combos"] for v in x["need"]))
        self.assertTrue(any(0 < v < 24 * 60 for v in py["nights"][0]) and 0 in py["nights"][1])


# Moon geometries: [sky, ra, dec, lat, lon, UTC]: full Moon (2026-12-24) near and far from the target, new Moon
# (2026-12-09), a quarter, the Moon down, the target low, far south.
MOON = [[20.5, 95.0, 20.0, 40, 30, "2026-12-24T00:00:00"], [20.5, 250.0, -10.0, 40, 30, "2026-12-24T00:00:00"],
        [21.5, 300.0, 30.0, 40, 30, "2026-12-09T18:00:00"], [19.0, 30.0, 10.0, 51.5, -0.13, "2027-01-16T21:00:00"],
        [20.5, 10.0, 41.0, 40, 30, "2026-12-24T12:00:00"], [20.0, 120.0, 60.0, 35, -120.5, "2026-12-26T08:00:00"],
        [21.0, 84.0, -60.0, -33.9, 18.4, "2026-12-24T22:00:00"]]
MOON_DRIVER = r"""
import * as M from "./reach.mjs";
let s = ""; process.stdin.on("data", (c) => (s += c)).on("end", () => {
  const { moon, p } = JSON.parse(s);
  const o = M.optics(p, 12.5, 1);
  process.stdout.write(JSON.stringify(moon.map(([sky, ra, dec, la, lo, iso]) => {
    const jd = Date.parse(iso + "Z") / 86400000 + 2440587.5, q = M.skyAt(sky, ra, dec, la, lo, jd);
    return { radec: M.moonRadec(jd), sky: q, snr: M.snr1({ ...p, sky }, o, 21.0, 20, q.moon) };
  })));
});
"""


def node(driver, payload):
    with tempfile.TemporaryDirectory() as d:
        shutil.copy(os.path.join(ROOT, "pages", "reach.js"), os.path.join(d, "reach.mjs"))
        with open(os.path.join(d, "drive.mjs"), "w") as f:
            f.write(driver)
        return json.loads(subprocess.run(["node", "drive.mjs"], cwd=d, check=True, capture_output=True, text=True,
                                         input=json.dumps(payload)).stdout)


@unittest.skipUnless(shutil.which("node"), "node not found: the JS half of the cross-check cannot run")
class Moon(unittest.TestCase):
    def test_same_numbers(self):
        js = node(MOON_DRIVER, dict(moon=MOON, p=DEFAULT))
        o = R.optics(12.5, 1.0)
        for (sky, ra, dec, la, lo, iso), j in zip(MOON, js):
            jd = dt.datetime.fromisoformat(iso).replace(tzinfo=dt.timezone.utc).timestamp() / 86400 + 2440587.5
            for x, y in zip(R.moon_radec(jd), j["radec"]):
                self.assertAlmostEqual(x, y, places=9)
            q = R.sky_at(sky, ra, dec, la, lo, jd)
            for k, v in q.items():
                self.assertAlmostEqual(v, j["sky"][k], places=9, msg=k)
            saved = R.SKY
            R.SKY = sky
            try:
                self.assertAlmostEqual(R.snr_one(o, 21.0, 20, q["moon"]), j["snr"], places=9)
            finally:
                R.SKY = saved
        q = [R.sky_at(sky, ra, dec, la, lo, dt.datetime.fromisoformat(t).replace(tzinfo=dt.timezone.utc).timestamp()
                      / 86400 + 2440587.5) for sky, ra, dec, la, lo, t in MOON]
        self.assertGreater(q[0]["illum"], 0.98)  # full
        self.assertLess(q[2]["illum"], 0.02)  # new
        self.assertGreater(q[0]["moon"], q[1]["moon"])  # near the full Moon brighter than far from it
        self.assertEqual(q[4]["moon"], 1)  # the Moon down: no change at all
        self.assertTrue(any(x["moon"] > 1 for x in q[1:]))

    def test_shape(self):
        f = R.moon_factor
        self.assertEqual(f(20.5, -1, 0, 60, 45), 1)
        self.assertEqual(f(20.5, 45, 0, 60, -1), 1)
        self.assertGreater(f(20.5, 45, 0, 60, 45), f(20.5, 45, 90, 60, 45))  # full > quarter
        self.assertGreater(f(20.5, 45, 90, 60, 45), f(20.5, 45, 170, 60, 45))  # quarter > nearly new
        self.assertGreater(f(20.5, 45, 0, 20, 45), f(20.5, 45, 0, 90, 45))  # near > far
        self.assertGreater(f(20.5, 60, 0, 60, 20), f(20.5, 60, 0, 60, 70))  # a low target looks through more air
        self.assertGreater(f(21.5, 45, 0, 60, 45), f(19.0, 45, 0, 60, 45))  # it matters more under a dark sky
        mag = 21.0 - 2.5 * math.log10(f(21.0, 90, 0, 90, 90))  # full Moon high, target 90 deg away: about 18.5-19
        self.assertTrue(18.3 < mag < 19.3, mag)
        o = R.optics(12.5, 1.0)
        self.assertEqual(R.snr_one(o, 21.0, R.EXP), R.snr_one(o, 21.0, R.EXP, 1))
        self.assertLess(R.snr_one(o, 21.0, R.EXP, 4.0), R.snr_one(o, 21.0, R.EXP))


HELPERS_DRIVER = r"""
import * as M from "./reach.mjs";
const p = { ...M.DEFAULTS };
const tab = (eyes, bars) => M.combos({ ...p, eyepieces: eyes, barlows: bars }).map((c) => [c.eye.f, c.eye.afov, c.o.b, +c.o.fw.toFixed(6)]);
const E1 = [{ f: 25, afov: 50 }], E3 = [{ f: 25, afov: 50 }, { f: 12.5, afov: 50 }, { f: 8, afov: 50 }];
const DUP = [{ f: 10, afov: 52, name: "Plossl" }, { f: 10, afov: 82 }];
const lists = ["", "2", "1", "2,", "2;", "2, 3", "1,5", "2x", "3× 0.5", "2 2 1", "0.5", "7", "a", "1 2 3 4 5 6 7 8 9"];
const sess = (n, t0) => { const r = M.session(p, M.optics(p, 12.5, 1), { ra: 95, dec: 20 }, 21, 40, 30, t0, 20, n); return { n: r.fr.length, stack: r.stack, kept: r.kept, sq: Math.sqrt(r.fr.reduce((s, f) => s + f.snr * f.snr, 0)), why: r.fr.map((f) => f.why), moon: r.fr.map((f) => f.moon), snr: r.fr.map((f) => f.snr), dark: r.fr.map((f) => f.dark) }; };
process.stdout.write(JSON.stringify({
  lists: lists.map((s) => M.parseList(s, 0.2, 6)),
  sets: [[], [2], [1], [2, 2, 1, 0.5]].map(M.barlowSet),
  tabs: { e1b0: tab(E1, []), e1b1: tab(E1, [2]), e1none: tab(E1, [1]), e3b3: tab(E3, [2, 3, 0.5]), dup: tab(DUP, [2]) },
  mig: [M.migrate({ eyepieces: "25 12.5 8", afov: "50", barlows: "1 2 3 0.5", camFl: "3.6", pupil: "1.4", pixUm: "1.4", w: "2556", h: "1920", sky: "20.5" }),
        M.migrate({ eyepieces: "10", barlows: "2", camFl: "4", pupil: "2", pixUm: "2", w: "1600", h: "1200" }),
        M.migrate({ eyepieces: [{ f: 9, afov: 66 }], barlows: [2], cam: "ov5640" }), M.migrate(null)],
  full: sess(30, Date.parse("2026-12-24T00:00:00Z")), day: sess(5, Date.parse("2026-12-24T12:00:00Z")),
}));
"""


@unittest.skipUnless(shutil.which("node"), "node not found: the JS half of the cross-check cannot run")
class PageHelpers(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.j = node(HELPERS_DRIVER, None)

    def test_lists(self):
        self.assertEqual(self.j["lists"], [[], [2], [1], [2], [2], [2, 3], [1.5], [2], [3, 0.5], [2, 2, 1], [0.5],
                                           None, None, None])

    def test_barlow_column(self):
        # "none" always first (as on the Link), each other factor once: one Barlow gives none + it, not it alone
        self.assertEqual(self.j["sets"], [[1], [1, 2], [1], [1, 2, 0.5]])

    def test_table(self):
        t = self.j["tabs"]
        self.assertEqual([r[2] for r in t["e1b0"]], [1])
        self.assertEqual([r[2] for r in t["e1b1"]], [1, 2])
        self.assertEqual(t["e1none"], t["e1b0"])
        self.assertEqual([(r[0], r[2]) for r in t["e3b3"]],
                         [(e, b) for e in (25, 12.5, 8) for b in (1, 2, 3, 0.5)])
        # two 10 mm eyepieces with different fields: four rows, the wider eyepiece the wider field (circle-limited)
        self.assertEqual([(r[0], r[1], r[2]) for r in t["dup"]], [(10, 52, 1), (10, 52, 2), (10, 82, 1), (10, 82, 2)])
        self.assertLess(t["dup"][1][3], t["dup"][3][3])

    def test_migrate(self):
        a, b, c, d = self.j["mig"]
        self.assertEqual(a["eyepieces"], [{"f": 25, "afov": 50, "assumed": True}, {"f": 12.5, "afov": 50, "assumed": True},
                                          {"f": 8, "afov": 50, "assumed": True}])
        self.assertEqual(a["barlows"], [2, 3, 0.5])
        self.assertEqual(a["cam"], "ov5640")
        self.assertEqual((a["noise"], a["tp"], a["exp"], a["bin"]), (13, 0.25, 26, 2))
        self.assertNotIn("afov", a)
        self.assertEqual(b["eyepieces"], [{"f": 10, "afov": 52, "assumed": True}])  # no stored field: 52, assumed
        self.assertEqual((b["barlows"], b["cam"]), ([2], "custom"))
        self.assertEqual(c["eyepieces"], [{"f": 9, "afov": 66}])  # today's form stays
        self.assertEqual(d, {})

    def test_session(self):
        f = self.j["full"]
        self.assertEqual(f["n"], 30)
        self.assertAlmostEqual(f["stack"], f["sq"], places=9)
        self.assertLessEqual(f["kept"], f["stack"])
        self.assertTrue(all(m > 1 for m in f["moon"]))  # full Moon up, near the target
        self.assertTrue(all(s < d for s, d in zip(f["snr"], f["dark"])))
        self.assertTrue(all(w == "sun" for w in self.j["day"]["why"]) or all(w == "low" for w in self.j["day"]["why"]))


class Limits(unittest.TestCase):
    def test_exp_and_count_are_the_links(self):
        hpp = open(os.path.join(ROOT, "firmware", "link", "src", "core", "Session.hpp"), encoding="utf-8").read()
        js = open(os.path.join(ROOT, "pages", "reach.js"), encoding="utf-8").read()
        link = float(re.search(r"kSessionExpMax\s*=\s*([0-9.]+)", hpp).group(1))
        self.assertEqual(float(re.search(r"\bexp:\s*([0-9.]+)", js).group(1)), link)
        self.assertEqual(R.EXP, link)
        count = int(re.search(r"kSessionCountMax\s*=\s*(\d+)", hpp).group(1))
        self.assertEqual(int(re.search(r"maxFrames:\s*(\d+)", js).group(1)), count)
        self.assertEqual(R.MAX_FRAMES, count)


class Rows(unittest.TestCase):
    def test_rows(self):
        objs = [dict(name="NGC0007", m="31", common="Made-up", group="Nebulae", ra=10.123456, dec=-5.0, a=None,
                     mag=None, sb=21.0049)]
        self.assertEqual(make_pages_ngc.rows(objs), [["NGC 7", "31", "Made-up", 1, 10.123456, -5.0, None, None, 21.0049]])


if __name__ == "__main__":
    unittest.main()
