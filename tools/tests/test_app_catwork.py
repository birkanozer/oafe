"""app/catwork.js (the page's catalog builder, m29) under node against the scripts it mirrors: the same bytes as
firmware/iris/tools/make_catalog.py and make_objects.py from the same made-up rows, the stored parts (a build that failed goes
on from them), refused replies and the piece upload. The sources, IndexedDB and Iris are fakes. Skipped without node.
Every star and object below is made up."""
import gzip
import json
import os
import random
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "firmware" / "iris" / "tools"))
import make_catalog  # noqa: E402
import make_objects  # noqa: E402
import make_tycho_fixture as F  # noqa: E402

MAIN = ["TYC1", "TYC2", "TYC3", "RAmdeg", "DEmdeg", "pmRA", "pmDE", "BTmag", "VTmag"]
OBSERVED = MAIN[:3] + ["RA(ICRS)", "DE(ICRS)"] + MAIN[5:]
UNITS = "\t".join([" ", " ", " ", "deg", "deg", "mas/yr", "mas/yr", "mag", "mag"])


def star_lines():
    """The fixture's edge cases plus made-up stars: at least one in every range of TYC1 the page asks for."""
    rnd = random.Random(29)
    pm = lambda: None if rnd.random() < 0.1 else rnd.uniform(-300, 300)  # noqa: E731
    lines = list(F.MAIN)
    for k in range(3000):
        vt = None if k % 97 == 0 else rnd.uniform(3, 12.6)
        bt = None if vt is not None and k % 89 == 0 else (vt or 9) + rnd.uniform(-0.3, 1.9)
        lines.append(F.main_line(rnd.uniform(0, 359.9), rnd.uniform(-89.9, 89.9), pm(), pm(), bt, vt, tyc=1 + k * 9536 // 2999))
    return lines


def tsv(cols, rows):
    """A VizieR asu-tsv reply (comments, header, units, dashes, rows, an empty line)."""
    head = ["#", "#Table\tmade_up:", "#Column\t%s\t(I4)" % cols[0], "\t".join(cols), UNITS, "\t".join("-" * 4 for _ in cols)]
    return "\n".join(head + rows) + "\n\n"


def replies(main, suppl):
    """The reply of each of the page's requests (by its part's name), as VizieR selects the rows."""
    cut = lambda l, *spans: [l[a:b] for a, b in spans]  # noqa: E731
    ids, mags = ((0, 4), (5, 10), (11, 12)), ((41, 48), (49, 56), (110, 116), (123, 129))
    rows = {}
    for line in main:
        vt, at = line[123:129].strip(), []
        if vt and float(vt) <= 12:
            at.append("tyc%d" % ((int(line[0:4]) - 1) // 300))
        if not vt:
            at.append("tycblank")
        for k in at:
            rows.setdefault(k, []).append("\t".join(cut(line, *ids, (15, 27), (28, 40), *mags)))
        if line[13] == "X":
            rows.setdefault("tycx", []).append("\t".join(cut(line, *ids, (152, 164), (165, 177), *mags)))
    rows["suppl"] = ["\t".join(cut(l, *ids, (15, 27), (28, 40), (41, 48), (49, 56), (83, 89), (96, 102))) for l in suppl]
    return {k: tsv(MAIN if k not in ("tycx", "suppl") else OBSERVED, r) for k, r in rows.items()}


def script_files(d, main, suppl):
    for i in range(20):
        with gzip.open(d / ("tyc2.dat.%02d.gz" % i), "wt", encoding="ascii") as f:
            f.write("".join(main[i::20]))
    with gzip.open(d / "suppl_1.dat.gz", "wt", encoding="ascii") as f:
        f.write("".join(suppl))
    with mock.patch.object(sys, "argv", ["make_catalog.py", "--cache", str(d), "--out", str(d / "stars.bin")]), \
            mock.patch("builtins.print"):
        make_catalog.main()
    return (d / "stars.bin").read_bytes(), (d / "stars.ids").read_bytes()


def object_text():
    """The script's fixture rows plus 4000 made-up ones: quotes, bytes past ASCII, odd numbers, CRs, long names."""
    rnd = random.Random(7)
    pick = rnd.choice
    num = lambda: pick(["", "0", "-0", ".", ".5", "5.", "-1.25", "12.345", "12.3449", "99999999", "1234567.8", "1e3", "+3", "0x1F", "65535", "6553.55",  # noqa: E731
                        "%.2f" % rnd.uniform(-5, 400)])
    names = lambda: pick(["", "Test Nebula", '"A; b, ""c"""', '"open; quote', "Caf\xc3\xa9 \x7f\\", "x," * rnd.randint(1, 230), "y" * rnd.randint(200, 420)])  # noqa: E731
    out = list(make_objects.FIXTURE)
    for k in range(4000):
        ra = pick(["%02d:%02d:%05.2f" % (rnd.randrange(24), rnd.randrange(60), rnd.uniform(0, 59.98)), "1:2:3", "1:2", "+1:2:3", "23:59:59.999", "1:2:3:4", ""])
        dec = pick(["%+03d:%02d:%04.1f" % (rnd.randrange(-89, 90), rnd.randrange(60), rnd.uniform(0, 59.8)), "-00:00:01", "90:00:00.1", "1:60:00", "1:2:-3"])
        f = [pick(["NGC%04d", "IC%04d NED01", "Mel%03d", "%d", '"Q%d"', "Abcdefghijklmnopqrs%06d"]) % k, pick(make_objects.TYPES + ["g", ""]), ra, dec]
        f += ["Xyz"] + [num() for _ in range(9)] + [""] * 9 + [pick(["", "-1", "042", "111", "0", "7"]), "", "", "", "", names(), "note", "", "1"]
        out.append(";".join(f[:pick([32, 32, 32, 29, 14, 4])]) + pick(["", "", "", "\r"]))
    return "\n".join(out) + "\n"


DRIVER = r"""
import { readFileSync, writeFileSync } from "node:fs";
import * as W from "./catwork.js";
const C = JSON.parse(readFileSync("cases.json", "utf8")), OBJ = readFileSync("objects.csv"), out = {};
// ---- fakes: IndexedDB (one database, what the builder uses of it) and fetch ----
const later = (fn) => { const r = {}; setTimeout(() => { try { r.result = fn(); r.onsuccess?.(); } catch (e) { r.error = e; r.onerror?.(); } }); return r; };
const disk = { version: 0, parts: new Map(), refuse: false, full: false };
const os = { getAll: () => later(() => [...disk.parts.values()]), getAllKeys: () => later(() => [...disk.parts.keys()]),
  put: (v) => later(() => { if (!disk.full) disk.parts.set(v.k, structuredClone(v)); }), delete: (k) => later(() => { disk.parts.delete(k); }) };
globalThis.indexedDB = { open(name, version) {
  const r = later(() => {
    if (disk.refuse) throw new Error("refused");
    const db = { objectStoreNames: disk.version ? ["parts"] : [], deleteObjectStore: () => disk.parts.clear(), createObjectStore() {}, close() {},
      transaction: (_, mode) => { // it ends after its requests; a full phone fails only here
        const tx = { objectStore: () => os };
        setTimeout(() => {
          if (!disk.full || mode === "readonly") return tx.oncomplete();
          tx.error = new Error("quota");
          tx.onabort();
        }, 5);
        return tx;
      } };
    if (version !== disk.version) { r.result = db; r.onupgradeneeded(); disk.version = version; }
    return db;
  });
  return r;
} };
const LEAST = Object.fromEntries(Object.values(W.JOBS).flat().map((j) => [j.k, j.least])), ngc = W.JOBS.objects[0].parse;
for (const j of Object.values(W.JOBS).flat()) j.least = 1; // the made-up sources are small
for (const j of W.JOBS.objects) j.parse = (text) => W.parseObjects(text, OBJ.length);
const byUrl = new Map(Object.values(W.JOBS).flat().map((j) => [j.url, j.k]));
let asked = [], broken = {}; // broken: part -> what its reply is turned into, or how many tries fail first
const stars = { ...C.replies };
globalThis.fetch = async (url) => {
  const k = byUrl.get(url);
  asked.push(k);
  let text = stars[k] ?? OBJ;
  const b = broken[k];
  if (typeof b === "number" && b > 0) { broken[k]--; throw new TypeError("fetch failed"); }
  if (typeof b === "function") text = b(text);
  if (b === "500") return { ok: false, status: 500 };
  return { ok: true, arrayBuffer: async () => Uint8Array.from(Buffer.from(text, "latin1")).buffer };
};
const run = async (kind, min) => {
  asked = [];
  const said = [];
  try {
    const r = await W.build(kind, (m) => said.push(m), min, 0);
    return { r, count: r.count, asked: asked.length, said };
  } catch (e) {
    await new Promise((r) => setTimeout(r, 200)); // the other requests of a failed build end (the page ends the Worker)
    return { code: e.code, msg: e.message, asked: asked.length, said, kept: await W.keptParts(kind) };
  }
};
const brief = ({ r, said, ...x }) => ({ ...x, first: said[0], retries: said.filter((m) => m.retry).length, making: said.some((m) => m.making) });
const save = (r) => r.files.forEach((f) => writeFileSync(f.file + ".out", Buffer.from(f.buf)));

out.jobs = Object.fromEntries(Object.entries(W.JOBS).map(([k, l]) => [k, l.map((j) => j.url)]));
// a part whose header lost a column (the service drops one it does not know): the build stops, the rest is kept
broken = { suppl: (x) => x.replaceAll("\tBTmag", "") };
out.header = brief(await run("stars", 1));
broken = { suppl: 2 }; // back: two failed tries, then only the missing part is asked for
const whole = await run("stars", 1);
save(whole.r);
out.resumed = brief(whole);
out.keptAfter = await W.keptParts("stars");
await W.dropParts("stars");
out.dropped = await W.keptParts("stars");
broken = {};
disk.refuse = true; // private mode: nothing is kept, the build still ends
const bare = await run("stars", 1);
out.nostore = { ...brief(bare), same: Buffer.compare(Buffer.from(bare.r.files[0].buf), readFileSync("stars.out")) === 0 };
disk.refuse = false;
disk.full = true; // the write fails as its transaction ends: not kept, the build still ends
out.full = [(await run("stars", 1)).asked, await W.keptParts("stars")];
disk.full = false;
// a source that answers with a whole-looking but short part, or with far too many rows
const job = (k) => W.JOBS.stars.find((j) => j.k === k);
job("suppl").least = LEAST.suppl;
out.shortPart = brief(await run("stars", 1));
job("suppl").least = -2000;
out.longPart = brief(await run("stars", 1));
job("suppl").least = 1;
await run("stars", 1);
// stored parts that got damaged: only those are asked for again
disk.parts.get("tyc5").rec = disk.parts.get("tyc5").rec.slice(0, -3);
disk.parts.get("tyc6").rec = new ArrayBuffer(0);
disk.parts.get("tyc7").rec = "x";
const mended = await run("stars", 1);
out.damaged = [mended.asked, Buffer.compare(Buffer.from(mended.r.files[0].buf), readFileSync("stars.out"))];
await W.dropParts("stars");
out.few = brief(await run("stars"));
disk.parts.set("old", { k: "old", rec: new ArrayBuffer(16) });
disk.version = 99; // parts of another format version
out.version = brief(await run("stars", 1));
out.versionOld = disk.parts.has("old");
await W.dropParts("stars");
// refused replies, one try each
const one = (text) => { try { return W.JOBS.stars[0].parse(text).byteLength; } catch (e) { return e.code + " " + e.message; } };
const good = C.replies.tyc0, row = good.split("\n").at(-3), swap = (i, v) => good.replace(row, row.split("\t").map((x, k) => (k === i ? v : x)).join("\t"));
out.refused = { good: one(good) > 0, cut: one(good.slice(0, -40)), noend: one(good.slice(0, -1)), html: one("<html>sign in</html>"), more: one(good + "TYC1\n"),
  note: one(good + "#INFO\tcut\n"), blankEnd: one(good + "\n"), error: one(good.replace("#\n", "#\n#INFO\tError=made up\n")),
  range: one(swap(0, "301")), noVt: one(swap(8, "   ")), vtInBlank: (() => { try { return job("tycblank").parse(good).byteLength; } catch (e) { return e.code; } })(),
  none: one(good.slice(0, good.indexOf("\n", good.indexOf("\n----") + 1)) + "\n\n"), shape: one(good.replace(row, row + "\t1")), text: one(swap(3, "x")),
  ra: one(swap(3, "360.5")), dec: one(swap(4, "-91")), mag: one(swap(8, "-40")), id: one(swap(0, "1.5")), idBlank: one(swap(1, "  ")), big: one(swap(1, "99999")) };
broken = { suppl: "500" };
out.server = brief(await run("stars", 1));
await W.dropParts("stars");
// ---- objects ----
broken = {};
const objs = await run("objects", 1);
save(objs.r);
out.objects = brief(objs);
const first = disk.parts.get(W.JOBS.objects[0].k);
new Uint8Array(first.rec)[0] = 0; // a record without a length: the walk must end
out.objDamaged = [(await run("objects", 1)).asked, W.JOBS.objects.map((j) => LEAST[j.k])];
out.objPinned = (() => { try { ngc(OBJ.toString("latin1")); } catch (e) { return e.code; } })();
out.objHeader = (() => { try { W.parseObjects("Name;Type\nNGC1;G\n", 17); } catch (e) { return e.code; } })();
out.objCut = (() => { try { const s = OBJ.toString("latin1"); W.parseObjects(s.slice(0, s.lastIndexOf("\n", s.length - 2) + 1), s.length); } catch (e) { return e.code; } })();
// ---- the upload ----
const file = new Blob([readFileSync("stars.out")]), got = [];
let urls = [], fail = () => null, cutReply = () => false;
const post = async (url, o) => {
  urls.push(url);
  const f = fail(urls.length);
  if (f instanceof Error) throw f;
  if (f) return { ok: false, status: f[0], json: async () => f[1] };
  got.push(Buffer.from(await o.body.arrayBuffer()));
  return { ok: true, status: 200, json: async () => { if (cutReply()) throw new DOMException("aborted", "AbortError"); return { ok: true }; } };
};
const send = async (f, tick = () => {}, signal) => { urls = []; got.length = 0; fail = f; return W.sendFile("stars", file, 4096, post, tick, signal); };
out.cut = [await send((n) => (n === 3 ? new TypeError("lost") : null)), urls.length];
out.session = [await send(() => [409, { error: "session" }]), urls.length];
out.http = await send(() => [404, {}]);
// "busy" at the first piece is waited for, about 24 s; later in the file, or after a cancel, it ends
const timer = globalThis.setTimeout, busy = [409, { error: "busy" }];
globalThis.setTimeout = (f) => timer(f, 0);
out.busy = [await send((n) => (n < 4 ? busy : null)), Buffer.compare(Buffer.concat(got), readFileSync("stars.out")),
  await send(() => busy), urls.length, await send((n) => (n === 2 ? busy : null)), urls.length];
{
  const c = new AbortController();
  out.busyStopped = [await send(() => { c.abort(); return busy; }, undefined, c.signal), urls.length];
}
globalThis.setTimeout = timer;
// Cancel: inside piece 3 (the request is aborted), and inside the last piece (the file is in place: finished)
const pieces = Math.ceil(file.size / 4096), cancelAt = (k) => {
  const c = new AbortController();
  return send((n) => { if (n === k) c.abort(); return n === k && k < pieces ? new DOMException("aborted", "AbortError") : null; }, undefined, c.signal);
};
out.stopped = [await cancelAt(3), urls.length];
{ // and while the reply of piece 2 is read
  const c = new AbortController();
  cutReply = () => { if (urls.length === 2) c.abort(); return c.signal.aborted; };
  out.stoppedReply = [await send(() => null, undefined, c.signal), urls.length];
  cutReply = () => false;
}
out.stoppedLast = [await cancelAt(pieces), urls.length === pieces];
const ticks = [];
out.sent = [await send(() => null, (off) => { ticks.push(off); }), Buffer.compare(Buffer.concat(got), readFileSync("stars.out")), urls[0], urls[1], ticks.at(-1) === file.size];
console.log(JSON.stringify(out));
"""


@unittest.skipUnless(shutil.which("node"), "node not found")
class Catwork(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as t:
            d = Path(t)
            main = star_lines()
            cls.stars, cls.ids = script_files(d, main, F.SUPPL)
            csv = object_text().encode("latin-1")
            cls.objects = make_objects.build([csv, csv])  # the page's two source files, here twice the same
            (d / "objects.csv").write_bytes(csv)
            (d / "cases.json").write_text(json.dumps({"replies": replies(main, F.SUPPL)}))
            shutil.copy(ROOT / "app" / "catwork.js", d)
            (d / "package.json").write_text('{"type": "module"}')
            (d / "drive.mjs").write_text(DRIVER)
            r = subprocess.run(["node", "drive.mjs"], cwd=d, capture_output=True, text=True)
            if r.returncode:
                raise AssertionError(r.stderr[-3000:])
            cls.r = json.loads(r.stdout)
            cls.built = {k: (d / (k + ".out")).read_bytes() for k in ("stars", "ids", "objects")}

    def test_same_star_files_as_the_script(self):
        self.assertEqual(self.built["stars"], self.stars)
        self.assertEqual(self.built["ids"], self.ids)
        self.assertGreater(len(self.ids), 2000 * 4)

    def test_same_object_file_as_the_script(self):
        self.assertEqual(self.built["objects"], self.objects)
        self.assertGreater(self.r["objects"]["count"], 700)
        self.assertEqual((self.r["objHeader"], self.r["objCut"], self.r["objPinned"]), ("srcbad",) * 3)

    def test_every_source_is_asked_once(self):
        stars = self.r["jobs"]["stars"]
        self.assertEqual((len(stars), len(set(stars))), (35, 35))
        self.assertIn("&TYC1=9301..9537&VTmag=%3C%3D12&", stars[31])
        self.assertEqual([u for u in self.r["jobs"]["objects"]], make_objects.URLS)

    def test_a_failed_build_goes_on_from_the_stored_parts(self):
        h, w = self.r["header"], self.r["resumed"]
        self.assertEqual((h["code"], h["msg"], h["kept"], h["asked"]), ("srcbad", "header", 34, 34 + 5))
        self.assertEqual((w["first"]["done"], w["asked"], w["retries"], w["making"]), (34, 3, 2, True))
        self.assertEqual((self.r["keptAfter"], self.r["dropped"]), (35, 0))

    def test_no_storage_and_another_format(self):
        self.assertEqual((self.r["nostore"]["asked"], self.r["nostore"]["same"]), (35, True))
        self.assertEqual((self.r["version"]["asked"], self.r["versionOld"]), (35, False))

    def test_a_short_or_too_long_part_never_gets_in(self):
        for k in ("shortPart", "longPart"):
            self.assertEqual((self.r[k]["code"], self.r[k]["msg"][:5], self.r[k]["making"]), ("srcbad", "rows ", False), k)

    def test_damaged_stored_parts_are_downloaded_again(self):
        self.assertEqual(self.r["damaged"], [3, 0])
        self.assertEqual(self.r["objDamaged"], [1, [13000, 60]])
        self.assertEqual(self.r["full"], [35, 0])

    def test_too_few_stars_are_refused_and_dropped(self):
        self.assertEqual((self.r["few"]["code"], self.r["few"]["kept"]), ("srcfew", 0))

    def test_bad_replies_are_refused(self):
        r = dict(self.r["refused"])
        self.assertTrue(r.pop("good"))
        for k, v in r.items():
            self.assertTrue(str(v).startswith("srcbad"), (k, v))
        self.assertEqual(self.r["server"]["code"], "server")

    def test_upload(self):
        self.assertEqual(self.r["cut"], ["network", 3])
        self.assertEqual(self.r["session"], ["session", 1])
        self.assertEqual(self.r["http"], 404)
        self.assertEqual(self.r["busy"], [None, 0, "busy", 13, "busy", 2])
        self.assertEqual(self.r["busyStopped"], ["cancelled", 1])
        self.assertEqual(self.r["stopped"], ["cancelled", 3])
        self.assertEqual(self.r["stoppedReply"], ["cancelled", 2])
        self.assertEqual(self.r["stoppedLast"], [None, True])
        n = len(self.stars)
        self.assertEqual(self.r["sent"], [None, 0, "/api/catalog/upload?offset=0&total=%d&file=stars" % n,
                                          "/api/catalog/upload?offset=4096&total=%d&file=stars" % n, True])


if __name__ == "__main__":
    unittest.main()
