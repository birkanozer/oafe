"""app/reachplan.js (the phone's reach filter: objects.bin loader, optics adapter, matrix, night scan, preset pick,
session plan, card fit) under node, on top of app/reach.js (the byte copy of pages/reach.js). The loader is checked
against firmware/iris/tools/reach_estimate.py's load() on a v2 objects.bin built by make_objects.py from its made-up
fixture rows. Skipped without node. Every object below is made up."""
import csv
import io
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
sys.path.insert(0, os.path.join(ROOT, "firmware", "iris", "tools"))
import reach_estimate as R  # noqa: E402
import make_objects  # noqa: E402

SIX = [[10, 2], [10, 4], [20, 2], [20, 4], [25, 2], [25, 4]]
OPTICS = {"tel": 700, "ap": 76, "pitch": 1.4, "lens": 3.6, "eyes": [[25, 50], [12.5, 0]], "barlows": [2],
          "presets": [{"e": 0, "b": -1, "pos": "eyepiece"}, {"e": 1, "b": 0, "pos": "eyepiece"},
                      {"e": -1, "b": 0, "pos": "eyepiece"}, {"e": 0, "b": -1, "pos": "finder", "ffl": 200}]}
LAT, LON = 40.0, 30.0
T0 = 1797804000000  # 2026-12-20 22:00 UTC: local solar midnight at LON, the Sun far down


def lst_deg(ms, lon=LON):
    jd = ms / 86400000 + 2440587.5
    return (280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon) % 360


def at_ha(ha, dec):
    """A made-up nebula at hour angle ha (deg, + = west) at T0."""
    return {"id": "HA%+d" % ha, "group": 1, "ra": (lst_deg(T0) - ha) % 360, "dec": dec, "mag": 9.0, "sb": 21.0}


DRIVER = r"""
import * as M from "./reach.js";
import * as P from "./reachplan.js";
import { readFileSync } from "node:fs";
const C = JSON.parse(readFileSync("cases.json", "utf8"));
const out = {};
const ad = (i, sky = 20.5) => P.opticsOf(C.optics, i, sky);
// adapter
const a0 = ad(0), a1 = ad(1), a2 = ad(2);
out.adapter = {
  afocal0: JSON.stringify(a0.o) === JSON.stringify(M.optics(a0.p, 25, 1, 50)),
  afocal1: JSON.stringify(a1.o) === JSON.stringify(M.optics(a1.p, 12.5, 2, 50)),
  p: { d: a0.p.d, fl: a0.p.fl, pixUm: a0.p.pixUm, camFl: a0.p.camFl, sky: a0.p.sky, noise: a0.p.noise, exp: a0.p.exp },
  prime: a2.o, finder: ad(3), none: ad(9), notel: P.opticsOf({ ...C.optics, tel: 0 }, 0, 20.5),
};
const rf = P.opticsOf({ ...C.optics, type: "refractor" }, 0, 20.5);
out.refractor = {
  type: rf.p.type, mirrorType: a0.p.type, light: rf.o.light === a0.o.light,
  frames: M.frames(rf.p, rf.o, 21, 10, 1), mirror: M.frames(a0.p, a0.o, 21, 10, 1),
  keys: [P.rigKey(C.optics, 20.5), P.rigKey({ ...C.optics, type: "mirror" }, 20.5), P.rigKey({ ...C.optics, type: "refractor" }, 20.5)],
};
const pairs = (l) => l.map(([exp, gain]) => ({ exp, gain }));
const neb = { id: "N1", group: M.NEB, ra: 10, dec: 40, mag: 9, sb: 21 };
const ocl = { id: "O1", group: M.OCL, ra: 10, dec: 40, mag: 6, sb: null };
out.pick = {
  equal: P.pickPreset(pairs(C.six), a0.p, a0.o, neb, 1),
  bright: P.pickPreset(pairs(C.six), a0.p, a0.o, { ...neb, sb: 17.5 }, 1),
  noX2: P.pickPreset(pairs([[10, 4], [20, 4]]), a0.p, a0.o, neb, 1),
  ocl: P.pickPreset(pairs(C.six), a0.p, a0.o, ocl, 1),
  oclNoX2: P.pickPreset(pairs([[20, 4], [10, 4]]), a0.p, a0.o, ocl, 1),
  noSb: P.pickPreset(pairs(C.six), a0.p, a0.o, { ...neb, sb: null }, 1),
  empty: P.pickPreset([], a0.p, a0.o, neb, 1),
};
// the frames each pair needs, to check the pick's n
out.need = C.six.map(([exp, gain]) => M.frames({ ...a0.p, exp, noise: P.PLAN.noise[gain] }, a0.o, 21, 10, 1));
P.PLAN.noise[4] = 3;
out.pick.lowX4 = P.pickPreset(pairs(C.six), a0.p, a0.o, neb, 1);
P.PLAN.noise[4] = 13;
// plans
const now = { lat: C.lat, lonEast: C.lon, t: C.t0 };
out.plan = {
  cap: P.planOf(neb, { exp: 25, gain: 2, n: 5000 }, null),
  min: P.planOf(neb, { exp: 25, gain: 2, n: 3 }, null),
  fast: P.planOf(neb, { exp: 2, gain: 2, n: 5000 }, null),
  mid: P.planOf(neb, { exp: 20, gain: 4, n: 120 }, null),
};
out.hint = Object.fromEntries(C.hint.map(([k, ob, pick]) => [k, P.planOf(ob, pick, now).hint]));
out.card = C.card.map(([frames, mb]) => P.fitsCard({ frames }, mb));
// matrix
const objs = [neb, ocl, { ...ocl, id: "O2", mag: 12, ra: 100 }, { ...neb, id: "N2", sb: 26, ra: 200, dec: -10 }];
const mx = P.matrix(objs, a0.p, a0.o);
out.matrix = objs.map((ob) => [mx.get(ob.id), P.reachable(mx.get(ob.id))]);
out.types = P.TYPES;
out.groupOf = P.GROUP_OF;
out.reachable = [P.reachable(null), P.reachable(undefined), P.reachable(999), P.reachable(1000)];
// night scan: the same as darkMinutes night by night, in awaited pieces
const res = await P.nightScan(objs, { lat: C.lat, lonEast: C.lon }, new Date(Date.UTC(2026, 11, 30)), 3, a0);
const direct = [0, 1, 2].map((i) => M.darkMinutes(objs, C.lat, C.lon, 2026, 12, 30 + i, a0.p.sky));
out.scan = {
  mins: res.map((r) => r.mins), want: objs.map((_, k) => direct.map((n) => n.mins[k])),
  moon: res.map((r) => r.moon), wantMoon: objs.map((_, k) => direct.map((n) => n.moon[k])),
  best: res.map((r) => r.best), wantBest: objs.map((ob, k) => M.bestNight(a0.p, a0.o, ob, k, direct)),
};
// the scan in pieces of one record: the same numbers, and another timer runs between the pieces (STOP stays live)
P.PLAN.scanChunk = 1;
let ticks = 0;
const iv = setInterval(() => ticks++, 0);
const res1 = await P.nightScan(objs, { lat: C.lat, lonEast: C.lon }, new Date(Date.UTC(2026, 11, 30)), 3, a0);
clearInterval(iv);
P.PLAN.scanChunk = 100;
out.chunked = { same: JSON.stringify(res1) === JSON.stringify(res), ticks, pieces: 3 * objs.length + objs.length };
// after midnight (02:00 local at lon 30, night of 2026-12-20) an evening object (RA 300, Dec +22.7: up ~20 min in the
// dark after dusk) has set: "gone", not a plan that fits; the same object from that afternoon is not "gone"
const eve = { id: "EVE", group: M.NEB, ra: 300, dec: 22.7, mag: 9, sb: 21 }, pk = { exp: 25, gain: 2, n: 20 };
out.gone = [Date.UTC(2026, 11, 21, 0, 0), Date.UTC(2026, 11, 20, 12, 0)].map((t) => P.planOf(eve, pk, { lat: 40, lonEast: 30, t }).hint);
out.marks = [P.haveOf([{ exp: 10, gain: 2 }, { exp: 25, gain: 2 }], "10", 25, 2), P.haveOf([{ exp: 10, gain: 2 }], "1", 10, 2),
  P.haveOf([{ exp: 10, gain: 2 }], "1", 20, 2), P.haveOf([{ exp: 10, gain: 2 }, { exp: 25, gain: 2 }], "1", 10, 2)];
// page helpers
out.helpers = {
  pairs: P.pairsOf(" 10x2, 25x4 ,bad,2.5x8,x2"), noPairs: P.pairsOf(undefined),
  keys: ["NGC 7000", "m42", "Sh2-155 (Cave)", "IC 1396 A long name here"].map(P.idKey),
  byKey: (() => { const k = P.byKey([{ id: "NGC 1976", m: 42 }, { id: "IC 434", m: 0 }]); return [...k.keys()]; })(),
  order: [
    { ob: { id: "hinted", mag: 3 }, plan: { shootS: 100, hint: "flip", capped: false } },
    { ob: { id: "capped", mag: 3 }, plan: { shootS: 50, hint: null, capped: true } },
    { ob: { id: "slow", mag: 9 }, plan: { shootS: 900, hint: null, capped: false } },
    { ob: { id: "faint", mag: null }, plan: { shootS: 250, hint: null, capped: false } },
    { ob: { id: "bright", mag: 4 }, plan: { shootS: 250, hint: null, capped: false } },
  ].sort(P.byFit).map((r) => r.ob.id),
};
// loader
if (C.files) {
  out.load = {};
  for (const [k, f] of Object.entries(C.files)) {
    const b = readFileSync(f), r = P.parseObjects(b.buffer.slice(b.byteOffset, b.byteOffset + b.length));
    out.load[k] = r.err ? { err: r.err } : { ver: r.ver, objs: r.objs };
  }
  out.load.notBuffer = P.parseObjects(null);
}
process.stdout.write(JSON.stringify(out));
"""


# Rows beyond make_objects.FIXTURE: a nebula and a globular without SurfBr (the loader derives it as load() does), one
# with both axes, one with the major axis only.
EXTRA = [
    make_objects.row("NGC0090", "Neb", "06:00:00.00", "+20:00:00.0", "8.00", "", "9.50", minax="4.00"),
    make_objects.row("NGC0091", "GCl", "16:40:00.00", "+36:30:00.0", "20.00", "6.10", "5.80", "013"),
    # a cluster with nebulosity (M 42, a nebula, is in FIXTURE), a nebula and a planetary as bright as a star
    make_objects.row("NGC0093", "Cl+N", "06:30:00.00", "+05:00:00.0", "10.00", "", "5.00"),
    make_objects.row("NGC0094", "RfN", "05:06:00.00", "+30:00:00.0", "2.00", "", "5.00"),
    make_objects.row("NGC0095", "PN", "05:06:00.00", "+31:00:00.0", "2.00", "", "5.00"),
]


def load_csv(lines):
    """The rows the builder keeps, as reach_estimate.load() reads them: every field present (a short row padded) and
    IC0098 left out (its out-of-range numbers are "none" to the builder, numbers to load())."""
    head = next(csv.reader([lines[0]], delimiter=";"))
    out = io.StringIO()
    w = csv.writer(out, delimiter=";", lineterminator="\n")
    w.writerow(head)
    for line in lines[1:]:
        if make_objects.parse_row(line.encode("latin-1").rstrip(b"\r")) is None or line.startswith("IC0098;"):
            continue
        r = next(csv.reader([line.rstrip("\r")], delimiter=";"))
        w.writerow(r + [""] * (len(head) - len(r)))
    return out.getvalue()


@unittest.skipUnless(shutil.which("node"), "node not found")
class ReachPlan(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp()
        d = cls.tmp
        for f in ("reach.js", "reachplan.js"):
            shutil.copy(os.path.join(ROOT, "app", f), os.path.join(d, f))
        with open(os.path.join(d, "package.json"), "w") as f:
            f.write('{"type":"module"}')
        with open(os.path.join(d, "drive.mjs"), "w") as f:
            f.write(DRIVER)
        cls.files, cls.rows = cls.objects_files(d)
        hint = [
            # 40 min before transit, high: a 3 h run crosses the meridian
            ["flip", at_ha(-10, 40), {"exp": 25, "gain": 2, "n": 5000}],
            # past the meridian, high, a short run: nothing to say
            ["none", at_ha(20, 40), {"exp": 25, "gain": 2, "n": 20}],
            # past the meridian, sinking under 30 deg in ~40 min: a 3 h run outlasts its dark minutes
            ["long", at_ha(40, 0), {"exp": 25, "gain": 2, "n": 5000}],
            # the same, a 10-frame run fits
            ["shortOk", at_ha(40, 0), {"exp": 25, "gain": 2, "n": 5}],
        ]
        cases = {"optics": OPTICS, "six": SIX, "lat": LAT, "lon": LON, "t0": T0, "hint": hint,
                 "card": [[432, 100000], [432, 42 + 100 * 2.4 + 0.5], [432, 10], [432, 42 + 432 * 2.4 + 0.5]],
                 "files": cls.files}
        with open(os.path.join(d, "cases.json"), "w") as f:
            json.dump(cases, f)
        run = subprocess.run(["node", "drive.mjs"], cwd=d, capture_output=True, text=True, timeout=120)
        if run.returncode:
            raise AssertionError(run.stderr)
        cls.out = json.loads(run.stdout)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    @classmethod
    def objects_files(cls, d):
        """v2 objects.bin from make_objects.py's fixture rows (+ EXTRA), a v1 header and the malformed files, and the
        folder with load()'s CSV; (None, None) while make_objects.py writes v1 (before t02)."""
        lines = make_objects.FIXTURE + EXTRA
        good = make_objects.build([("\n".join(lines) + "\n").encode("latin-1")])
        if struct.unpack_from("<I", good, 8)[0] != 2:
            return None, None
        files = {"v2": good}
        ver = lambda v: good[:8] + struct.pack("<I", v) + good[12:]  # noqa: E731
        files["v1"] = ver(1)
        files["v3"] = ver(3)
        files["short"] = good[:30]
        files["magic"] = b"OACNOBJ2" + good[8:]
        files["truncated"] = good[:-5]  # the header's byte count no longer matches
        files["oversized"] = good + b"\0" * 7
        big = bytearray(good + b"\0" * 7)
        struct.pack_into("<I", big, 16, len(big))  # bytes past the last record, the header says so
        files["trailing"] = bytes(big)
        lie = bytearray(good)
        struct.pack_into("<I", lie, 12, struct.unpack_from("<I", good, 12)[0] + 1)  # a record more than the file holds
        files["countPastEnd"] = bytes(lie)
        tiny = bytearray(good)
        tiny[40] = 18  # first record: fewer bytes than its fixed part + id + NUL
        files["recordTiny"] = bytes(tiny)
        long_ = bytearray(good)
        long_[40] = 255  # first record claims its neighbours' bytes
        files["recordLong"] = bytes(long_)
        nonul = bytearray(good)
        for i in range(40 + 19, 40 + nonul[40]):
            if nonul[i] == 0:
                nonul[i] = 0x41  # the id's NUL gone: the id runs to the record's end without a terminator
        files["noNul"] = bytes(nonul)
        badtype = bytearray(good)
        badtype[40 + 17] = 99
        files["badType"] = bytes(badtype)
        paths = {}
        for k, v in files.items():
            paths[k] = os.path.join(d, k + ".bin")
            with open(paths[k], "wb") as f:
                f.write(v)
        text = load_csv(lines)
        with open(os.path.join(d, "NGC.csv"), "w", encoding="utf-8") as f:
            f.write(text)
        with open(os.path.join(d, "addendum.csv"), "w", encoding="utf-8") as f:
            f.write(text.split("\n", 1)[0] + "\n")
        return paths, d

    # ---- adapter ----
    def test_adapter_afocal_is_optics(self):
        a = self.out["adapter"]
        self.assertTrue(a["afocal0"])
        self.assertTrue(a["afocal1"])  # afov 0 (not known): 50 deg
        self.assertEqual(a["p"], {"d": 76, "fl": 700, "pixUm": 1.4, "camFl": 3.6, "sky": 20.5, "noise": 13, "exp": 26})

    def test_adapter_prime(self):
        o = self.out["adapter"]["prime"]
        scale = 206.265 * 1.4 / (700 * 2)
        self.assertAlmostEqual(o["scale"], scale, places=9)
        self.assertEqual(o["light"], 1)
        self.assertAlmostEqual(o["fw"], 2556 * scale / 60, places=9)
        self.assertAlmostEqual(o["fh"], 1920 * scale / 60, places=9)

    def test_refractor_reaches_the_result_and_the_cache_key(self):
        r = self.out["refractor"]
        self.assertEqual((r["type"], r.get("mirrorType")), ("refractor", None))
        self.assertTrue(r["light"])  # same optics otherwise: only the clear area differs
        self.assertLess(r["frames"], r["mirror"])  # full area 45.4 cm2 against the kit's 42
        self.assertEqual(len(set(r["keys"][1:])), 2)  # the type changes the rig key (a mirror is not a refractor)

    def test_adapter_refusals(self):
        a = self.out["adapter"]
        self.assertEqual(a["finder"], {"finder": True})
        self.assertIsNone(a["none"])
        self.assertIsNone(a["notel"])

    # ---- preset pick (Review Focus 4) ----
    def test_pick_longest_x2_with_equal_noise(self):
        p = self.out["pick"]["equal"]
        self.assertEqual((p["exp"], p["gain"]), (25, 2))
        self.assertEqual(p["n"], self.out["need"][SIX.index([25, 2])])
        p = self.out["pick"]["bright"]  # a few frames at any exposure: still the longest
        self.assertEqual((p["exp"], p["gain"]), (25, 2))
        self.assertLess(p["n"], 10)

    def test_pick_lower_x4_noise_wins(self):
        p = self.out["pick"]["lowX4"]
        self.assertEqual(p["gain"], 4)
        self.assertEqual(p["exp"], 25)

    def test_pick_no_x2_uses_longest(self):
        p = self.out["pick"]["noX2"]
        self.assertEqual((p["exp"], p["gain"]), (20, 4))

    def test_pick_open_cluster(self):
        self.assertEqual(self.out["pick"]["ocl"], {"exp": 10, "gain": 2, "n": 10})
        self.assertEqual(self.out["pick"]["oclNoX2"], {"exp": 10, "gain": 4, "n": 10})

    def test_pick_nothing(self):
        self.assertIsNone(self.out["pick"]["noSb"])
        self.assertIsNone(self.out["pick"]["empty"])

    # ---- plan (Review Focus 5) ----
    def test_plan_cap_3h(self):
        p = self.out["plan"]["cap"]
        self.assertEqual(p["frames"], 432)
        self.assertTrue(p["capped"])
        self.assertEqual(p["shootS"], 10800)
        self.assertEqual(p["totalS"], 10800 + 432 * 5 + 50 + 70)
        self.assertAlmostEqual(p["mb"], 432 * 2.4)
        self.assertAlmostEqual(p["snr"], 10 * math.sqrt(432 / 5000))
        self.assertEqual((p["exp"], p["gain"]), (25, 2))
        self.assertIsNone(p["hint"])  # no site

    def test_plan_minimum_10(self):
        p = self.out["plan"]["min"]
        self.assertEqual(p["frames"], 10)
        self.assertFalse(p["capped"])
        self.assertEqual(p["shootS"], 250)

    def test_plan_short_frames(self):
        p = self.out["plan"]["fast"]  # 2 s frames take 4.7 s each; Iris's 999 frames come before 3 h
        self.assertEqual(p["frames"], 999)
        self.assertTrue(p["capped"])
        self.assertAlmostEqual(p["shootS"], 999 * 4.7)
        p = self.out["plan"]["mid"]
        self.assertEqual((p["frames"], p["capped"], p["shootS"]), (120, False, 2400))
        self.assertAlmostEqual(p["snr"], 10)

    def test_hint(self):
        self.assertEqual(self.out["hint"], {"flip": "flip", "none": None, "long": "long", "shortOk": None})

    def test_fits_card(self):
        self.assertEqual(self.out["card"], [{"frames": 432, "shortened": False}, {"frames": 100, "shortened": True},
                                            {"frames": 0, "shortened": True}, {"frames": 432, "shortened": False}])

    # ---- matrix and night scan ----
    def test_matrix(self):
        m = self.out["matrix"]
        self.assertTrue(m[0][1])
        self.assertEqual(m[1], [1, True])  # a bright open cluster: one frame
        self.assertEqual(m[2], [None, False])  # too faint for its stars
        self.assertFalse(m[3][1])  # sb 26: more than 999 frames
        self.assertEqual(self.out["reachable"], [False, False, True, False])

    def test_types_match_core(self):
        with open(os.path.join(ROOT, "firmware", "iris", "src", "core", "Objects.cpp"), encoding="utf-8") as f:
            src = f.read()
        body = re.search(r"kTypes\[\] = \{(.*?)\};", src, re.S).group(1)
        self.assertEqual(self.out["types"], re.findall(r'"([^"]*)"', body))
        groups = list(R.GROUPS)
        self.assertEqual({t: groups[g] for t, g in self.out["groupOf"].items()},
                         {t: g for g, ts in R.GROUPS.items() for t in ts})

    def test_night_scan_yields_in_pieces(self):
        c = self.out["chunked"]
        self.assertTrue(c["same"])
        self.assertGreaterEqual(c["ticks"], c["pieces"] // 2)  # a 0 ms timer fired between the pieces

    def test_hint_gone_after_midnight(self):
        after, afternoon = self.out["gone"]
        self.assertEqual(after, "gone")
        self.assertNotEqual(afternoon, "gone")

    def test_dark_marks(self):
        # false, true, not in the list, marks not for this list
        self.assertEqual(self.out["marks"], [False, True, None, None])

    def test_page_helpers(self):
        h = self.out["helpers"]
        self.assertEqual(h["pairs"], [{"exp": 10, "gain": 2}, {"exp": 25, "gain": 4}, {"exp": 2.5, "gain": 8}])
        self.assertEqual(h["noPairs"], [])
        self.assertEqual(h["keys"], ["NGC7000", "M42", "SH2-155CAVE", "IC1396ALONGNAMEH"])
        self.assertEqual(h["byKey"], ["NGC1976", "M42", "IC434"])
        # fits first by shooting time (ties: the brighter, no mag last), then hinted and capped ones
        self.assertEqual(h["order"][:3], ["bright", "faint", "slow"])
        self.assertEqual(sorted(h["order"][3:]), ["capped", "hinted"])

    def test_night_scan(self):
        s = self.out["scan"]
        self.assertEqual(s["mins"], s["want"])
        self.assertEqual(s["moon"], s["wantMoon"])
        self.assertEqual(s["best"], s["wantBest"])

    # ---- loader (Review Focus 1) ----
    def need_files(self):
        if not self.files:
            self.skipTest("make_objects.py has no v2 fixture text yet (t02)")

    def test_load_matches_reach_estimate(self):
        self.need_files()
        got = self.out["load"]["v2"]
        self.assertEqual(got["ver"], 2)
        ic98 = [g for g in got["objs"] if g["id"] == "IC 98"]  # left out of load()'s rows (load_csv)
        self.assertEqual([(g["mag"], g["maj"], g["min"], g["sb"]) for g in ic98], [(None, None, None, None)])
        got["objs"].remove(ic98[0])
        want = R.load(self.rows)
        self.assertEqual(len(got["objs"]), len(want))
        self.assertGreater(len(want), 8)
        self.assertNotIn("NGC0050", [w["name"] for w in want])  # the Dup
        groups = list(R.GROUPS)
        for g, w in zip(got["objs"], want):
            with self.subTest(id=g["id"]):
                self.assertEqual(g["id"], make_objects.display(w["name"].encode()).decode())
                self.assertEqual(groups[g["group"]], w["group"])
                self.assertAlmostEqual(g["ra"], w["ra"], delta=3e-5)  # 0.01 s of time
                self.assertAlmostEqual(g["dec"], w["dec"], delta=3e-5)  # 0.1 arcsec
                self.assertEqual(g["m"], int(w["m"] or 0))
                for k in ("mag", "sb"):
                    if w[k] is None:
                        self.assertIsNone(g[k], k)
                    else:
                        self.assertAlmostEqual(g[k], w[k], delta=0.01, msg=k)
                if w["a"]:
                    self.assertAlmostEqual(g["maj"], w["a"], delta=0.051)  # 0.1 arcmin
        kind = {g["id"]: (g["group"], g["sb"] is None) for g in got["objs"]}
        self.assertEqual([kind["NGC %d" % n] for n in (42, 93, 94, 95)], [(1, True), (3, False), (1, True), (1, False)])

    def test_load_v1(self):
        self.need_files()
        self.assertEqual(self.out["load"]["v1"], {"ver": 1, "objs": []})

    def test_load_malformed(self):
        self.need_files()
        ld = self.out["load"]
        for k in ("v3", "short", "magic", "truncated", "oversized", "trailing", "countPastEnd", "recordTiny", "recordLong", "noNul", "badType",
                  "notBuffer"):
            with self.subTest(k):
                self.assertIn("err", ld[k])
                self.assertEqual(set(ld[k]), {"err"})


if __name__ == "__main__":
    unittest.main()
