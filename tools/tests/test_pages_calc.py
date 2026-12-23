"""pages/tonight.js (what the calculator page works out by itself): the setup picked at first, the object list, its three
orders and its agreement with the model's fits() under the night's Moon, the start time of a session; and pages/rig.js's
current() on a missing, old or broken stored rig. Every object is made up. Needs node (skipped without)."""
import os
import shutil
import subprocess
import tempfile
import unittest

PAGES = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "pages")

DRIVER = r"""
import assert from "node:assert/strict";
import * as M from "./reach.js";
import { at, bestSetup, judge, KINDS, list, reached, start } from "./tonight.js";
import * as Rig from "./rig.js";

const objs = [
  ["NGC 1", "", "", M.GAL, 95, 40, 3, 9.1, 21],
  ["NGC 2", "31", "Made-up Galaxy", M.GAL, 95, 60, 11, 8.4, 22.6],
  ["NGC 3", "57", "Made-up Ring", M.NEB, 100, 33, 1.4, 8.8, 17.5],
  ["NGC 4", "", "", M.NEB, 70, 10, 5, 9.5, 20.5],
  ["NGC 5", "", "", M.NEB, 80, 20, 5, null, null],
  ["NGC 6", "45", "", M.OCL, 56, 24, 110, 1.6, null],
  ["NGC 7", "", "", M.OCL, 120, 30, 5, 10.5, null],
  ["NGC 8", "", "", M.OCL, 120, 30, 5, 12.5, null],
  ["NGC 9", "", "", M.NEB, 95, -80, 5, 5, 17],
  ["NGC 10", "", "", M.NEB, 95, 41, 5, 9, 30],
].map(M.obj);
const p = M.DEFAULTS, site = { lat: 40, lon: 30, y: 2026, m: 12, d: 24 }; // a full Moon
const night = M.darkMinutes(objs, 40, 30, 2026, 12, 24, p.sky), o = M.optics(p, 12.5, 1, 50);
const names = (rows) => rows.map((r) => r.ob.name.slice(4)).join(" ");

// the list is what fits() says, its time the one that fits (the same Moon factor), then the nebulae worth trying
const easy = list(p, o, objs, night, "", "easy").filter((r) => !r.tryIt);
assert.deepEqual(easy.map((r) => r.k).sort(), objs.map((ob, k) => k).filter((k) => M.fits(p, o, objs[k], M.neededFrames(p, o, objs[k]), night, k)));
assert.ok(easy.length >= 5 && easy.every((r) => r.ok && r.n * M.expOf(p) / 60 <= r.up));
assert.ok(easy.some((r) => r.n > M.neededFrames(p, o, r.ob)), "the Moon is in the list's time");
for (let i = 1; i < easy.length; i++) {
  const [a, b] = [easy[i - 1], easy[i]];
  assert.ok(a.n < b.n || (a.n === b.n && a.ob.mag <= b.ob.mag), "least time, then brightest");
}
assert.equal(names(easy).slice(0, 3), "6 7", "one frame each: the brighter cluster first");
const mags = list(p, o, objs, night, "", "mag").filter((r) => !r.tryIt).map((r) => r.ob.mag);
assert.deepEqual(mags, [...mags].sort((a, b) => a - b));
const ups = list(p, o, objs, night, "", "up").filter((r) => !r.tryIt).map((r) => r.up);
assert.deepEqual(ups, [...ups].sort((a, b) => b - a));
assert.ok(ups[0] > ups.at(-1));

// worth trying: a nebula up in the dark that is out of reach (NGC 10, 11) or has no brightness (5), not one in reach that is up too briefly (12):
// last in every order, the brightest first and no magnitude last; the reached ones keep the order. Never a galaxy, a
// cluster or a nebula that is not up, and never in the counts
objs.push(...[["NGC 11", "", "", M.NEB, 95, 42, 5, 7, 28], ["NGC 12", "", "", M.NEB, 95, -18, 5, 8, 20.5], ["NGC 13", "", "", M.GAL, 95, 42, 5, 13, 30]].map(M.obj));
const wide = M.darkMinutes(objs, 40, 30, 2026, 12, 24, p.sky), nd = M.neededFrames(p, o, objs[11], wide.moon[11]);
assert.ok(nd <= M.K.maxFrames && nd * M.expOf(p) / 60 > wide.mins[11], "the fixture's premise: NGC 12 is longer than it is up, " + nd);
for (const order of ["easy", "mag", "up"]) {
  const rows = list(p, o, objs, wide, "", order);
  assert.equal(names(rows), names(list(p, o, objs.slice(0, 10), night, "", order).filter((r) => !r.tryIt)) + " 11 10 5", order);
  assert.equal(names(list(p, o, objs, wide, "", order, "neb").slice(-3)), "11 10 5");
  assert.ok(!list(p, o, objs, wide, "", order, "gal").some((r) => r.tryIt));
}
assert.equal(reached({ cnt: M.count(p, o, objs, wide, []) }), easy.length);
assert.equal(names(list(p, o, objs, wide, "ngc 1", "mag").slice(-2)), "11 10");
// not up: its time stays when it is in reach (NGC 9), else worth trying as well; without a site by the frames alone
assert.equal(judge(p, o, objs[8], wide, 8).tryIt, false);
assert.equal(judge(p, o, M.obj(["", "", "", M.NEB, 95, -80, 5, 5, 28]), wide, 8).tryIt, true);
assert.deepEqual([2, 4, 9, 11, 12].map((k) => judge(p, o, objs[k], null, k).tryIt), [false, true, true, false, false]);
objs.length = 10;

// a search finds what does not fit too, after what does; without a site only a search lists, without the Moon
const all = list(p, o, objs, night, "ngc", "easy");
assert.equal(all.length, objs.length);
assert.deepEqual(all.map((r) => r.ok), [...all.map((r) => r.ok)].sort((a, b) => b - a));
assert.equal(all.find((r) => r.ob.name === "NGC 9").up, 0);
assert.equal(names(list(p, o, objs, night, "M 31", "easy")), "2");
assert.equal(names(list(p, o, objs, night, "made-up RING", "easy")), "3");
assert.deepEqual(list(p, o, objs, null, "", "easy"), []);
const [dark] = list(p, o, objs, null, "m57", "up");
assert.deepEqual([dark.ok, dark.n], [true, M.neededFrames(p, o, objs[2])]);

// the type buttons: each its groups, together everything, in the same order, for the night and for a search; their counts are
// the list's lengths
const one = { cnt: M.count(p, o, objs, night, []) }, of = (kind, q = "") => list(p, o, objs, night, q, "easy", kind);
for (const kind in KINDS) {
  const got = of(kind).filter((r) => !r.tryIt);
  assert.equal(reached(one, kind), got.length, kind);
  assert.deepEqual(got.map((r) => r.k), easy.filter((r) => KINDS[kind].includes(r.ob.group)).map((r) => r.k));
}
assert.deepEqual([...KINDS.neb, ...KINDS.gal, ...KINDS.clu].sort(), [...KINDS.all].sort());
assert.deepEqual([of("neb", "m57").length, of("gal", "m57").length, of("clu", "m45").length], [1, 0, 1]);

// the first setup is the one that reaches the most objects, the first of equals
const cnt = (...n) => ({ cnt: { cnt: n.map((x) => [x, 99 - x]) } });
assert.equal(bestSetup([cnt(1, 2, 0, 0), cnt(0, 4, 1, 0), cnt(5, 0, 0, 0), cnt(0, 0, 0, 2)]), 1);
assert.equal(bestSetup([cnt(0, 0, 0, 0), cnt(0, 0, 0, 0)]), 0);

// the start: a quarter hour, high enough and dark, and the quarter before is not; the session marks no first frame
for (const [s, k] of [[site, 3], [site, 0], [{ ...site, lat: -34, lon: 151 }, 3], [{ ...site, lat: 35, lon: -120 }, 2]]) {
  const ob = objs[k], t0 = start(s, ob, 0), low = (t) => { const q = M.skyAt(20, ob.ra, ob.dec, s.lat, s.lon, t / 864e5 + 2440587.5); return q.alt < 30 || q.sunAlt > -18; };
  assert.equal(t0 % 900000, 0);
  assert.ok(!low(t0) && low(t0 - 900000));
  assert.notEqual(M.session(p, o, ob, 20, s.lat, s.lon, t0, 20, 1).fr[0].why, "low");
  // through the start field and back, wherever this device is
  assert.equal(at(s, new Date(t0).getHours(), new Date(t0).getMinutes()), t0);
}
assert.equal(start(site, objs[8], 0), null, "never up");
// up twice that night, briefly at dusk and for hours before dawn: where the frames fit, else the longer time
const twice = M.obj(["", "", "", M.GAL, 258, 72, 3, 11, 22]), hour = 3600e3;
const [dusk, dawn] = [start(site, twice, 0), start(site, twice, hour)];
assert.ok(dawn - dusk > 5 * hour, "the fixture's premise: two stretches");
assert.equal(start(site, twice, 10 * 60000), dusk);
assert.equal(start(site, twice, 20 * hour), dawn, "nothing holds it: the longest");
const marks = (t0) => M.session(p, o, twice, 22, 40, 30, t0, 26, 138).fr.filter((f) => f.why === "low" || f.why === "sun").length;
assert.ok(marks(dusk) > 60 && marks(dawn) === 0, "an hour of frames: " + marks(dusk) + ", " + marks(dawn));
// up for a few minutes only: still a start, since the list may hold it (darkMinutes looks every 10 minutes)
const low = Array.from({ length: 60 }, (_, i) => M.obj(["", "", "", M.NEB, 95, -19.5 - i / 100, 5, 5, 17]));
const lowNight = M.darkMinutes(low, 40, 30, 2026, 12, 24, 20.5);
assert.ok(low.some((ob, k) => lowNight.mins[k] === 10));
low.forEach((ob, k) => { if (lowNight.mins[k]) assert.ok(start(site, ob, 0), "up " + lowNight.mins[k] + " min"); });
assert.equal(start({ ...site, lat: 65, m: 6, d: 21 }, objs[1], 0), null, "never dark");

// the stored rig: none, broken, the oldest form, today's
let kept = null;
globalThis.localStorage = { getItem: () => kept };
const rig = (v) => { kept = typeof v === "string" ? v : JSON.stringify(v); return Rig.current(); };
assert.deepEqual(rig(null), M.DEFAULTS);
assert.deepEqual(rig("{"), M.DEFAULTS);
const bad = rig({ d: -5, sky: "", type: "x", cam: "y", eyepieces: [null, { f: 900, afov: 50 }], barlows: [2, 99, "a"] });
assert.deepEqual([bad.d, bad.sky, bad.type, bad.cam, bad.eyepieces, bad.barlows], [76, 20.5, "mirror", "ov5640", M.DEFAULTS.eyepieces, [2]]);
const old = rig({ d: "130", eyepieces: "10", barlows: "1 2.5" });
assert.deepEqual([old.d, old.eyepieces, old.barlows], [130, [{ f: 10, afov: 52, assumed: true }], [2.5]]);
assert.match(Rig.summary(old), /130.*10 mm.*2\.5×.*Bortle 5/);
"""


@unittest.skipUnless(shutil.which("node"), "node not found: the page's code cannot run")
class CalcTest(unittest.TestCase):
    def test_list_setup_start_and_stored_rig(self):
        with tempfile.TemporaryDirectory() as tmp:
            os.mkdir(os.path.join(tmp, "lang"))
            for f in ("reach.js", "tonight.js", "rig.js", "text.js", "lang/en.js"):
                shutil.copy(os.path.join(PAGES, f), os.path.join(tmp, f))
            with open(os.path.join(tmp, "package.json"), "w") as f:
                f.write('{"type":"module"}')
            with open(os.path.join(tmp, "drive.js"), "w") as f:
                f.write(DRIVER)
            for tz in ("UTC", "Asia/Tokyo", "America/Los_Angeles"):
                r = subprocess.run(["node", "drive.js"], cwd=tmp, capture_output=True, text=True, timeout=60, env=dict(os.environ, TZ=tz))
                self.assertEqual(r.returncode, 0, tz + "\n" + r.stderr[-2000:])


if __name__ == "__main__":
    unittest.main()
