"""pages/imgcore.js (the compare page's image core: units, orientation, debayer, statistics, stretch, probe) on
synthetic, seeded images. Needs node (skipped without). No real image is used."""
import json
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = r"""
import * as C from "./imgcore.mjs";
const out = {};
let seed = 12345;
const rnd = () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed);
  t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
const gauss = (mean, sd) => mean + sd * Math.sqrt(-2 * Math.log(1 - rnd())) * Math.cos(2 * Math.PI * rnd());
const link = (bitpix) => [{ key: "SWCREATE", value: "OAFE Link 0.22.0" }, { key: "BITPIX", value: bitpix }];
const plain = [{ key: "BITPIX", value: -32 }];
const img = (w, h, data, planes) => ({ w, h, data: Float32Array.from(data), ...(planes ? { planes } : {}) });
const sorted = (a) => Float32Array.from(a).sort();

// units
out.units = {
  frame: C.unitOf(link(16)), stack: C.unitOf(link(-32)), foreign: C.unitOf([{ key: "BITPIX", value: 16 }]),
  foreign32: C.unitOf([{ key: "SWCREATE", value: "Other 1.0" }, { key: "BITPIX", value: -32 }]),
  frameAdu: C.prepare(img(1, 1, [25600]), link(16), { bayer: "auto" }).data[0],
  stackAdu: C.prepare(img(1, 1, [0.4]), link(-32), { bayer: "auto" }).data[0],
  foreignVal: C.prepare(img(1, 1, [25600]), [{ key: "BITPIX", value: 16 }], { bayer: "auto" }).data[0],
  bottomUp: [C.bottomUp([]), C.bottomUp([{ key: "ROWORDER", value: "TOP-DOWN" }]), C.bottomUp([{ key: "ROWORDER", value: "BOTTOM-UP" }])],
};

// debayer in each order: R 10, G 20, B 30
const RGB = { R: 10, G: 20, B: 30 };
const mosaic = (p, w, h) => { const d = []; for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) d.push(RGB[p[(y & 1) * 2 + (x & 1)]]); return d; };
out.debayer = {};
for (const p of ["RGGB", "BGGR", "GRBG", "GBRG"]) {
  const cards = [...plain, { key: "BAYERPAT", value: p }, { key: "ROWORDER", value: "TOP-DOWN" }];
  const r = C.prepare(img(4, 4, mosaic(p, 4, 4)), cards, { bayer: "auto" });
  out.debayer[p] = { ch: r.ch, w: r.w, h: r.h, data: Array.from(r.data) };
}
{
  const cards = [...plain, { key: "BAYERPAT", value: "GRBG" }, { key: "ROWORDER", value: "TOP-DOWN" }];
  const wrong = C.prepare(img(4, 4, mosaic("GRBG", 4, 4)), cards, { bayer: "RGGB" });
  const mono = C.prepare(img(4, 4, mosaic("GRBG", 4, 4)), cards, { bayer: "mono" });
  const none = C.prepare(img(4, 4, mosaic("GRBG", 4, 4)), plain, { bayer: "auto" });
  out.override = { wrong: Array.from(wrong.data), monoCh: mono.ch, monoData: Array.from(mono.data), noneCh: none.ch };
}

// the same GRBG mosaic stored bottom-up (no ROWORDER): pattern read from the file's row 0, output top row = file's last row
{
  const cards = [...plain, { key: "BAYERPAT", value: "GRBG" }];
  const d = mosaic("GRBG", 4, 4);
  const rowsFile = [0, 1, 2, 3].map((y) => 100 * y);
  const colour = C.prepare(img(4, 4, d.map((v, i) => v + rowsFile[i >> 2])), cards, { bayer: "auto" });
  const mono = C.prepare(img(4, 4, d.map((v, i) => v + rowsFile[i >> 2])), cards, { bayer: "mono" });
  const noFlip = C.prepare(img(4, 4, d.map((v, i) => v + rowsFile[i >> 2])), cards, { bayer: "mono", flip: false });
  const rgb = C.prepare(img(2, 2, [1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12], 3), cards, { bayer: "auto" });
  out.rowOrder = { colour: Array.from(colour.data), monoTop: Array.from(mono.data.slice(0, 4)), noFlipTop: Array.from(noFlip.data.slice(0, 4)),
    rgbCh: rgb.ch, rgb: Array.from(rgb.data) };
}

// Gaussian image: statistics and stretch
{
  const n = 1000 * 1000, d = new Float32Array(n);
  for (let i = 0; i < n; i++) d[i] = gauss(100, 5);
  const p = C.prepare({ w: 1000, h: 1000, data: d }, plain, { bayer: "auto" });
  const st = C.stats(p), s = C.autoStretch(st);
  out.gauss = { st, s, xm: (st.median - s.black) / (s.white - s.black), mtf: C.mtf(s.mid, (st.median - s.black) / (s.white - s.black)),
    mtfEnds: [C.mtf(0.3, 0), C.mtf(0.3, 1), C.mtf(0.5, 0.7)] };
  const m = 200 * 200, rgb = new Float32Array(3 * m);
  for (let c = 0; c < 3; c++) for (let i = 0; i < m; i++) rgb[c * m + i] = gauss(50 + 50 * c, 5);
  const q = C.prepare({ w: 200, h: 200, data: rgb, planes: 3 }, plain, { bayer: "auto" });
  const sq = C.stats(q);
  out.rgbStats = { ch: q.ch, median: sq.median, linked: C.autoStretch(sq) };
  out.weights = [C.weight({ planes: 3, w: 1, h: 1 }, plain), C.weight({ w: 1, h: 1 }, [...plain, { key: "BAYERPAT", value: "GRBG" }]), C.weight({ w: 1, h: 1 }, plain), C.weight({ w: 1, h: 1 }, plain, "RGGB")];
}

// NaN and Inf pixels: statistics skip them, the probe shows null
{
  const n = 1000 * 1000, d = new Float32Array(n), fin = [];
  for (let i = 0; i < n; i++) d[i] = gauss(100, 5);
  for (let i = 0; i < n; i++) if (rnd() < 0.1) d[i] = i % 3 ? NaN : Infinity;
  for (let i = 0; i < n; i++) if (Number.isFinite(d[i])) fin.push(d[i]);
  const f = sorted(fin), med = f.length % 2 ? f[f.length >> 1] : (f[f.length / 2 - 1] + f[f.length / 2]) / 2;
  const p = C.prepare({ w: 1000, h: 1000, data: d }, plain, { bayer: "auto" });
  const st = C.stats(p), s = C.autoStretch(st);
  const bad = d.findIndex((v) => Number.isNaN(v)), bx = bad % 1000, by = bad / 1000 | 0;
  const rgba = C.toRGBA(p, s, { x: 0, y: 0, w: 1000, h: 1000 }, 1);
  // p's rows are flipped (no ROWORDER), so the pixel (bx, by) of the file is at row 999 - by
  const pr = C.probe(p, bx, 999 - by);
  out.nan = { med, stMed: st.median, mad: st.mad, min: st.min, max: st.max, fmin: f[0], fmax: f[f.length - 1],
    probe: pr.value, s, rgbaBad: rgba[((999 - by) * 1000 + bx) * 4], rgbaLen: rgba.length };
}

// 150 000 finite pixels (a ramp) among NaN: the stride shrinks until all of them are read (the exact median)
{
  const d = new Float32Array(1000 * 1000).fill(NaN);
  for (let i = 0; i < 150000; i++) d[i] = i;
  const st = C.stats(C.prepare({ w: 1000, h: 1000, data: d }, plain, { bayer: "auto" }));
  out.ramp = { median: st.median, max: st.max };
}

// flat image
{
  const p = C.prepare(img(100, 100, new Array(10000).fill(7)), plain, { bayer: "auto" });
  const st = C.stats(p), s = C.autoStretch(st);
  const a = C.toRGBA(p, s, { x: 0, y: 0, w: 100, h: 100 }, 1);
  const vals = new Set(); for (let i = 0; i < a.length; i++) if (i % 4 < 3) vals.add(a[i]);
  out.flat = { st, s, vals: Array.from(vals), alpha: a[3], len: a.length };
}

// probe ring: background 50, a bright 3x3 star at the probe point
{
  const w = 64, d = new Array(w * w).fill(50);
  for (let y = 31; y <= 33; y++) for (let x = 31; x <= 33; x++) d[y * w + x] = 900;
  const p = C.prepare(img(w, w, d), [...plain, { key: "ROWORDER", value: "TOP-DOWN" }], { bayer: "auto" });
  out.ring = { centre: C.probe(p, 32, 32), edge: C.probe(p, 1, 1), corner: C.probe(p, 0, 63) };
}

// toRGBA: nearest at scale >= 1, box average below 1, a crop
{
  const d = []; for (let i = 0; i < 16; i++) d.push(i);
  const p = C.prepare(img(4, 4, d), [...plain, { key: "ROWORDER", value: "TOP-DOWN" }], { bayer: "auto" });
  const s = { black: 0, mid: 0.5, white: 15 };
  const g = (a, w, x, y) => a[(y * w + x) * 4];
  const full = C.toRGBA(p, s, { x: 0, y: 0, w: 4, h: 4 }, 1);
  const up = C.toRGBA(p, s, { x: 1, y: 1, w: 2, h: 2 }, 2);
  const down = C.toRGBA(p, s, { x: 0, y: 0, w: 4, h: 4 }, 0.5);
  out.scale = { full5: g(full, 4, 1, 1), fullLen: full.length, upLen: up.length, up: [g(up, 4, 0, 0), g(up, 4, 1, 1), g(up, 4, 2, 0), g(up, 4, 3, 3)],
    downLen: down.length, down: [g(down, 2, 0, 0), g(down, 2, 1, 1)] };
}

// speed: a 1280x948 colour mosaic, debayer + stats + one full-frame toRGBA
{
  const w = 1280, h = 948, d = new Float32Array(w * h);
  for (let i = 0; i < d.length; i++) d[i] = gauss(30 * 256, 600);
  const cards = [...link(16), { key: "BAYERPAT", value: "GRBG" }, { key: "ROWORDER", value: "TOP-DOWN" }];
  const t0 = performance.now();
  const p = C.prepare({ w, h, data: d }, cards, { bayer: "auto" });
  const st = C.stats(p), s = C.autoStretch(st);
  const a = C.toRGBA(p, s, { x: 0, y: 0, w, h }, 1);
  out.speed = { ms: performance.now() - t0, ch: p.ch, len: a.length };
}
process.stdout.write(JSON.stringify(out));
"""


@unittest.skipUnless(shutil.which("node"), "node not found: the imgcore tests cannot run")
class ImgCore(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with tempfile.TemporaryDirectory() as d:
            shutil.copy(os.path.join(ROOT, "pages", "imgcore.js"), os.path.join(d, "imgcore.mjs"))
            with open(os.path.join(d, "drive.mjs"), "w") as f:
                f.write(DRIVER)
            cls.j = json.loads(subprocess.run(["node", "drive.mjs"], cwd=d, check=True, capture_output=True,
                                              text=True).stdout)

    def test_units(self):
        u = self.j["units"]
        self.assertEqual(u["frame"], {"unit": "adu", "scale": 1 / 256, "cls": "adu"})
        self.assertEqual(u["stack"], {"unit": "adu", "scale": 255, "cls": "adu"})
        self.assertEqual(u["foreign"], {"unit": "data", "scale": 1, "cls": "bitpix16"})
        self.assertEqual(u["foreign32"], {"unit": "data", "scale": 1, "cls": "bitpix-32"})
        self.assertAlmostEqual(u["frameAdu"], 100, places=4)
        self.assertAlmostEqual(u["stackAdu"], 102, places=3)
        self.assertEqual(u["foreignVal"], 25600)
        self.assertEqual(u["bottomUp"], [True, False, True])

    def test_debayer_orders(self):
        for p, r in self.j["debayer"].items():
            self.assertEqual((r["ch"], r["w"], r["h"]), (3, 4, 4), p)
            n = 16
            for c, want in enumerate((10, 20, 30)):
                for i in range(n):
                    y, x = divmod(i, 4)
                    tol = 1e-4 if 1 <= x <= 2 and 1 <= y <= 2 else 1
                    self.assertAlmostEqual(r["data"][c * n + i], want, delta=tol, msg=f"{p} c{c} ({x},{y})")

    def test_bayer_override_and_mono(self):
        o = self.j["override"]
        self.assertEqual(o["monoCh"], 1)
        self.assertEqual(o["noneCh"], 1)
        self.assertEqual(len(o["wrong"]), 48)
        self.assertNotEqual(o["wrong"][5], 10)  # RGGB read of a GRBG mosaic puts a wrong colour in the red plane
        self.assertEqual(o["monoData"][:4], [20, 10, 20, 10])

    def test_rowsorder(self):
        r = self.j["rowOrder"]
        # GRBG read from the file's row 0, a row gradient of 100 per file row: an interior pixel keeps its colour and
        # its file row, shown flipped (output row 3 - y)
        for c, want in enumerate((10, 20, 30)):
            for y in (1, 2):
                for x in (1, 2):
                    self.assertAlmostEqual(r["colour"][c * 16 + (3 - y) * 4 + x], want + 100 * y, delta=1e-3)
        # the output's top row is the file's last row (row 3: B G B G + 300), a flip: false keeps the file's row 0
        self.assertEqual(r["monoTop"], [330, 320, 330, 320])
        self.assertEqual(r["noFlipTop"], [20, 10, 20, 10])
        self.assertEqual(r["rgbCh"], 3)
        self.assertEqual(r["rgb"], [3, 4, 1, 2, 7, 8, 5, 6, 11, 12, 9, 10])  # planes as they are, rows flipped

    def test_stats_and_stretch(self):
        g = self.j["gauss"]
        st = g["st"]
        self.assertAlmostEqual(st["median"], 100, delta=0.2)
        self.assertAlmostEqual(1.4826 * st["mad"], 5, delta=0.2)
        self.assertAlmostEqual(g["mtf"], 0.25, delta=0.01)
        self.assertEqual(g["mtfEnds"][:2], [0, 1])
        self.assertAlmostEqual(g["mtfEnds"][2], 0.7, places=9)  # mid 0.5 is the identity
        s = g["s"]
        self.assertAlmostEqual(s["black"], 100 - 2.8 * 5, delta=0.8)
        self.assertGreater(s["white"], 112)
        self.assertLessEqual(s["white"], st["max"])
        rg = self.j["rgbStats"]
        self.assertEqual(rg["ch"], 3)
        self.assertAlmostEqual(rg["median"], 100, delta=0.5)  # luminance = mean of the channels
        self.assertIsInstance(rg["linked"]["black"], (int, float))
        self.assertAlmostEqual(rg["linked"]["black"], 100 - 14 / 3 ** 0.5, delta=1.5)  # the mean of 3 channels has sigma / sqrt(3)
        self.assertEqual(self.j["weights"], [3, 2, 1, 2])  # RGB cube, mosaic by its card, mono, mosaic by the choice

    def test_nan_pixels(self):
        n = self.j["nan"]
        self.assertAlmostEqual(n["stMed"], n["med"], delta=n["med"] * 0.005)
        # min and max are over every finite sample
        self.assertGreaterEqual(n["min"], n["fmin"])
        self.assertLessEqual(n["max"], n["fmax"])
        self.assertLess(n["min"] - n["fmin"], 6)
        self.assertLess(n["fmax"] - n["max"], 6)
        self.assertAlmostEqual(1.4826 * n["mad"], 5, delta=0.3)
        self.assertEqual(n["probe"], [None])
        self.assertEqual(n["rgbaLen"], 1000 * 1000 * 4)
        self.assertEqual(self.j["ramp"]["median"], 74999.5)  # fewer than 100 000 finite samples at a stride: all are read
        self.assertEqual(self.j["ramp"]["max"], 149999)
        self.assertEqual(n["rgbaBad"], 0)  # a NaN pixel draws black

    def test_flat_image(self):
        f = self.j["flat"]
        self.assertEqual(f["s"], {"black": 6.5, "mid": 0.5, "white": 7.5})
        self.assertEqual(f["len"], 100 * 100 * 4)
        self.assertEqual(f["alpha"], 255)
        self.assertEqual(len(f["vals"]), 1)
        self.assertIn(f["vals"][0], (127, 128))

    def test_probe_ring(self):
        r = self.j["ring"]
        self.assertEqual(r["centre"], {"value": [900], "bg": 50, "noise": 0})
        self.assertEqual(r["edge"]["bg"], 50)  # the ring keeps in-image pixels only
        self.assertEqual(r["edge"]["noise"], 0)
        self.assertEqual(r["corner"]["value"], [50])

    def test_to_rgba_scaling(self):
        s = self.j["scale"]
        self.assertEqual(s["fullLen"], 4 * 4 * 4)
        self.assertEqual(s["upLen"], 4 * 4 * 4)  # a 2x2 crop at scale 2
        # mid 0.5 is the identity: a source value v maps to v / 15 * 255 (nearest neighbour: each source pixel is 2x2)
        self.assertEqual(s["full5"], 85)
        self.assertEqual(s["up"], [85, 85, 102, 170])
        self.assertEqual(s["downLen"], 2 * 2 * 4)
        self.assertAlmostEqual(s["down"][0], 2.5 / 15 * 255, delta=1)  # the box average of 0, 1, 4, 5
        self.assertAlmostEqual(s["down"][1], 12.5 / 15 * 255, delta=1)

    def test_speed(self):
        s = self.j["speed"]
        self.assertEqual((s["ch"], s["len"]), (3, 1280 * 948 * 4))
        self.assertLess(s["ms"], 5000, f"{s['ms']:.0f} ms")  # a smoke bound; ~400 ms on a desktop


if __name__ == "__main__":
    unittest.main()
