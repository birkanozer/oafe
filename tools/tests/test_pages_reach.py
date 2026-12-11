"""pages/reach.js (the Pages calculator's model) against firmware/link/tools/reach_estimate.py (the reference) on the
same made-up objects, rigs and sites; and tools/make_pages_ngc.py's rows. Needs node for the JS half (skipped without).
Every object below is made up (no OpenNGC row is copied)."""
import datetime as dt
import json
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


def python_case(p):
    saved = {k: getattr(R, k) for k in ("D", "TEL_FL", "CAM_FL", "PIX_UM", "W", "H", "LENS_PUPIL", "AFOV", "SKY",
                                         "CLEAR_CM2")}
    R.D, R.TEL_FL, R.CAM_FL, R.PIX_UM, R.W, R.H = p["d"], p["fl"], p["camFl"], p["pixUm"], p["w"], p["h"]
    R.LENS_PUPIL, R.AFOV, R.SKY, R.CLEAR_CM2 = p["pupil"], p["afov"], p["sky"], 42.0 * (p["d"] / 76.0) ** 2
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
        cases = [DEFAULT, OTHER]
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
