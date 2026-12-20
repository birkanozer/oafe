"""pages/measure.js (the compare page's star measures: stars, FWHM, background, noise, limit at SNR 5) on synthetic,
seeded images, its parity with the Link's photometry (firmware/link/src/core/Photometry.cpp) and the Worker's `measure`
call. Needs node (skipped without). No real image is used."""
import json
import math
import os
import shutil
import subprocess
import tempfile
import unittest

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))

DRIVER = r"""
import { measure, luminance, photometry } from "./measure.js";
const out = {};
let seed = 12345;
const rnd = () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed);
  t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
const gauss = () => Math.sqrt(-2 * Math.log(1 - rnd())) * Math.cos(2 * Math.PI * rnd());
// Every number in a result must be finite (JSON would turn NaN into null and hide it).
const bad = (o) => JSON.stringify(o, (k, v) => (typeof v === "number" && !Number.isFinite(v) ? "BAD" : v)).includes("BAD");

// A w x h mosaic (or mono image) of stored pixels: sky `bgp` per pixel times the CFA colour weight, Gaussian stars
// (FWHM in stored pixels, total flux = the luminance sum, pixel-integrated), Gaussian noise `sd` per pixel, clipped.
function image({ w, h, bgp, sd, fwhm, stars, clip = Infinity, cfa = true }) {
  const wts = cfa ? [0.9, 1.1, 1.1, 0.9] : [1, 1, 1, 1], d = new Float32Array(w * h);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) d[y * w + x] = bgp * wts[(y & 1) * 2 + (x & 1)] + sd * gauss();
  const s = fwhm / 2.3548, R = Math.ceil(5 * s) + 1, S = 4;
  for (const st of stars) {
    const cx = Math.round(st.x), cy = Math.round(st.y);
    for (let py = cy - R; py <= cy + R; py++) for (let px = cx - R; px <= cx + R; px++) {
      if (px < 0 || py < 0 || px >= w || py >= h) continue;
      let a = 0;
      for (let j = 0; j < S; j++) for (let i = 0; i < S; i++) {
        const dx = px - 0.5 + (i + 0.5) / S - st.x, dy = py - 0.5 + (j + 0.5) / S - st.y;
        a += Math.exp(-(dx * dx + dy * dy) / (2 * s * s));
      }
      d[py * w + px] += st.flux * wts[(py & 1) * 2 + (px & 1)] * a / (S * S * 2 * Math.PI * s * s);
    }
  }
  for (let i = 0; i < d.length; i++) d[i] = Math.min(clip, d[i]);
  return { w, h, data: d };
}

// A: a 900x600 mosaic, 48 stars of FWHM 7 px on a 50-cell grid, fluxes 1500..30000 (SNR ~15..300), and 6 stars
// clipped at 4000 (saturated) in a column of their own.
{
  const stars = [];
  for (let j = 0; j < 6; j++) for (let i = 0; i < 8; i++) {
    const k = j * 8 + i;
    stars.push({ x: 2 * (25 + 50 * i) + 0.5 + rnd(), y: 2 * (25 + 50 * j) + 0.5 + rnd(), flux: 1500 * 20 ** (k / 47) });
  }
  for (let j = 0; j < 6; j++) stars.push({ x: 2 * 425 + 0.5, y: 2 * (25 + 50 * j) + 0.5, flux: 2e6 });
  const img = image({ w: 900, h: 600, bgp: 40, sd: 3, fwhm: 7, stars, clip: 4000 });
  out.a = measure(img, { bayer: true, scale: 2.5, satLevel: 4000, zp: 20, exp: 10 });
  out.aBad = bad(out.a);
  out.aNoSat = measure(img, { bayer: true, scale: 2.5, satLevel: Infinity, exp: 10 }).stars;
  out.aNoZp = measure(img, { bayer: true, scale: 2.5, satLevel: 4000, exp: 10 }).limit;
  out.aNoExp = measure(img, { bayer: true, satLevel: 4000 });
}

// B: an undersampled mono image (FWHM 1.5 px)
{
  const stars = [];
  for (let j = 0; j < 4; j++) for (let i = 0; i < 5; i++) stars.push({ x: 40 + 80 * i + rnd(), y: 40 + 80 * j + rnd(), flux: 3000 + 500 * i });
  out.b = measure(image({ w: 400, h: 320, bgp: 100, sd: 5, fwhm: 1.5, stars, cfa: false }), { bayer: false, scale: 1, satLevel: Infinity, exp: 1 });
}

// C: noise only
out.c = measure(image({ w: 300, h: 300, bgp: 30, sd: 2, fwhm: 3, stars: [] }), { bayer: true, scale: 2, satLevel: 250, exp: 5 });
out.cBad = bad(out.c);
// D: a tiny and an all-NaN image
out.d = [measure({ w: 3, h: 2, data: new Float32Array(6) }, { bayer: true }),
  measure({ w: 64, h: 64, data: new Float32Array(4096).fill(NaN) }, { bayer: false })];
out.dBad = out.d.some(bad);

// luminance: 2x2 CFA cells summed, unit-scaled; a pixel at the saturation level or not finite makes its cell NaN;
// an odd last row or column is dropped; mono keeps the pixels
{
  const px = Float32Array.from([1, 2, 3, 4, 5, 5, 6, 7, 8, 9, 9, 9, 9, 9, 9, 250, 0, 0, NaN, 0, 0, 0, 0, 0, 0]);
  const L = luminance({ w: 5, h: 5, data: px }, { bayer: true, unit: 2, satLevel: 250 * 2 });
  const M = luminance({ w: 5, h: 5, data: px }, { bayer: false, unit: 1, satLevel: 9 });
  const P = luminance({ w: 2, h: 1, data: Float32Array.from([1, 2, 10, 20, 100, 200]), planes: 3 }, { unit: 1 });
  out.lum = { w: L.w, h: L.h, data: Array.from(L.data, (v) => (Number.isNaN(v) ? "NaN" : v)), cell: L.cell,
    monoW: M.w, monoNaN: Array.from(M.data).filter(Number.isNaN).length, monoCell: M.cell, planes: Array.from(P.data) };
}

// The Link's photometry simulator, ported from firmware/link/test/test_core/test_photometry.cpp (Rng, Sim, field,
// render, setup): same inputs and seeds; parity is at the native tests' tolerance, not bit for bit (float vs double).
class Rng {
  constructor(s) { this.s = s >>> 0; }
  uni() { this.s = (Math.imul(this.s, 1664525) + 1013904223) >>> 0; return (this.s >>> 8) / 16777216; }
  gauss() { let a = 0; for (let i = 0; i < 12; i++) a += this.uni(); return a - 6; }
}
const SIM = { w: 320, h: 240, t: 10, zp: 15.5, sqm: 18.5, scale: 5, colour: 0, bias: 67, dark: 1, ePerAdu: 5, read: 1,
  fwhm: 0.8, beta: 3, jitter: 0.4, darkSub: true, seed: 7 };
function field(r, n, vtLo, vtHi, bvLo, bvHi, w, h, margin = 16) {
  const v = [];
  for (let i = 0; i < n; i++) {
    const x = margin + r.uni() * (w - 1 - 2 * margin), y = margin + r.uni() * (h - 1 - 2 * margin);
    const vt = vtLo + r.uni() * (vtHi - vtLo), bv = bvLo + r.uni() * (bvHi - bvLo);
    v.push({ x, y, vt, bv });
  }
  return v;
}
// -> { lum (cells, NaN = saturated), mosaic (2w x 2h stored pixels, calibrated as the stack), cat }
function setup(s, stars) {
  const sig = new Float64Array(s.w * s.h).fill(s.t * s.scale * s.scale * 10 ** (-0.4 * (s.sqm - s.zp)));
  const alpha = s.fwhm / (2 * Math.sqrt(2 ** (1 / s.beta) - 1)), kSub = 5, kR = 12, psf = new Float64Array((2 * kR + 1) ** 2);
  for (const st of stars) {
    const flux = s.t * 10 ** (-0.4 * (st.vt - s.zp - s.colour * st.bv));
    const cx = Math.round(st.x), cy = Math.round(st.y);
    let sum = 0;
    for (let j = -kR; j <= kR; j++) for (let i = -kR; i <= kR; i++) {
      let a = 0;
      for (let sj = 0; sj < kSub; sj++) for (let si = 0; si < kSub; si++) {
        const dx = cx + i - 0.5 + (si + 0.5) / kSub - st.x, dy = cy + j - 0.5 + (sj + 0.5) / kSub - st.y;
        a += (1 + (dx * dx + dy * dy) / (alpha * alpha)) ** -s.beta;
      }
      psf[(j + kR) * (2 * kR + 1) + i + kR] = a;
      sum += a;
    }
    for (let j = -kR; j <= kR; j++) for (let i = -kR; i <= kR; i++) {
      const x = cx + i, y = cy + j;
      if (x >= 0 && y >= 0 && x < s.w && y < s.h) sig[y * s.w + x] += flux * psf[(j + kR) * (2 * kR + 1) + i + kR] / sum;
    }
  }
  const r = new Rng(s.seed), wts = [0.9, 1.1, 1.1, 0.9], lum = new Float32Array(sig.length);
  const mosaic = new Float32Array(4 * sig.length), W = 2 * s.w;
  for (let c = 0; c < sig.length; c++) {
    let sum = 0, sat = false;
    for (let k = 0; k < 4; k++) {
      const e = sig[c] * wts[k] / 4 + s.dark;
      const raw = Math.min(255, Math.max(0, Math.round(s.bias + e + r.gauss() * Math.sqrt(s.read * s.read + e / s.ePerAdu))));
      sat ||= raw >= 250;
      const v = raw - (s.darkSub ? s.bias + s.dark : 0);
      sum += v;
      mosaic[(2 * Math.floor(c / s.w) + (k >> 1)) * W + 2 * (c % s.w) + (k & 1)] = v;
    }
    lum[c] = sat ? NaN : sum;
  }
  const rj = new Rng(s.seed + 99);
  const cat = stars.map((t) => ({ x: t.x + (rj.uni() * 2 - 1) * s.jitter, y: t.y + (rj.uni() * 2 - 1) * s.jitter, m: t.vt }));
  return { lum: { w: s.w, h: s.h, data: lum }, mosaic: { w: W, h: 2 * s.h, data: mosaic }, cat, stars };
}
// The zero point from the known VT as the Link fits it (its median; the Link then takes a clipped mean)
function zpOf(run, s) {
  const p = photometry(run.lum, run.cat);
  const y = p.stars.map((m) => run.stars[m.i].vt + 2.5 * Math.log10(m.flux / s.t)).sort((a, b) => a - b);
  return { zp: y.length ? (y[(y.length - 1) >> 1] + y[y.length >> 1]) / 2 : null, n: y.length, r: p.r, cog: p.cog };
}
out.parity = {};
{ // test_zp_and_sqm_within_005
  const r = new Rng(1);
  out.parity.zp = zpOf(setup(SIM, field(r, 60, 9, 12, 0, 0, SIM.w, SIM.h)), SIM);
  const wide = { ...SIM, beta: 2 }, r2 = new Rng(11);
  out.parity.wide = zpOf(setup(wide, field(r2, 60, 9, 12, 0, 0, SIM.w, SIM.h)), wide);
}
{ // test_forced_at_catalog_positions
  const r = new Rng(2), stars = field(r, 80, 6.5, 9.5, 0, 0, SIM.w, SIM.h);
  stars.push(...field(r, 40, 10.5, 12, 0, 0, SIM.w, SIM.h));
  out.parity.forced = zpOf(setup(SIM, stars), SIM);
}
{ // test_saturated_and_edge_dropped; then the same frame through measure() (a Link frame: few faint stars, the
  // bright ones saturated) and with only two faint stars left
  const r = new Rng(4), stars = field(r, 14, 10.5, 11.5, 0, 0, SIM.w, SIM.h, 20);
  stars.push(...field(r, 10, 7, 8, 0, 0, SIM.w, SIM.h, 20));
  for (let i = 0; i < 10; i++) stars.push({ x: i % 2 ? 1 : SIM.w - 2, y: 30 + 18 * i, vt: 10.5 + 0.05 * i, bv: 0 });
  const run = setup(SIM, stars);
  out.parity.sat = zpOf(run, SIM);
  const opt = { bayer: true, scale: SIM.scale / 2, satLevel: 250 - SIM.bias - SIM.dark, zp: SIM.zp, exp: SIM.t };
  out.link = measure(run.mosaic, opt);
  out.linkBad = bad(out.link);
  const few = setup(SIM, [...stars.slice(0, 2), ...stars.slice(14, 24)]);
  out.linkFew = measure(few.mosaic, opt);
  out.linkFewBad = bad(out.linkFew);
}

// speed: a 1280x948 Link stack (mosaic) with 300 stars
{
  const stars = [];
  for (let k = 0; k < 300; k++) stars.push({ x: 20 + rnd() * 1240, y: 20 + rnd() * 908, flux: 600 * 10 ** rnd() }); // SNR ~16..160, none saturated
  const img = image({ w: 1280, h: 948, bgp: 12, sd: 1.5, fwhm: 4, stars, clip: 240 });
  const t0 = performance.now();
  const m = measure(img, { bayer: true, scale: 3, satLevel: 240, zp: 16, exp: 10 });
  out.speed = { ms: performance.now() - t0, stars: m.stars, bad: bad(m) };
}
process.stdout.write(JSON.stringify(out));
"""

# The Worker's measure call on Link FITS written here (a stack with the sky cards, one without SKYMETH).
WORKER = r"""
const sent = [];
globalThis.postMessage = (m) => sent.push(m);
const W = await import("./compare.worker.js");
const { parseFits } = await import("./fits.js");
const { unitOf, weight, prepare, stats } = await import("./imgcore.js");
const { measure, measureFile } = await import("./measure.js");
let seed = 7;
const rnd = () => { seed |= 0; seed = seed + 0x6D2B79F5 | 0; let t = Math.imul(seed ^ seed >>> 15, 1 | seed);
  t = t + Math.imul(t ^ t >>> 7, 61 | t) ^ t; return ((t ^ t >>> 14) >>> 0) / 4294967296; };
const gauss = () => Math.sqrt(-2 * Math.log(1 - rnd())) * Math.cos(2 * Math.PI * rnd());
const card = (k, v) => (k.padEnd(8) + "= " + (typeof v === "string" ? ("'" + v + "'").padEnd(20) : String(v).padStart(20))).padEnd(80);
function fits(extra, link = true) {
  const w = 400, h = 300, n = w * h, d = new Float32Array(n);
  for (let i = 0; i < n; i++) d[i] = 10 + 1.5 * gauss();
  for (let j = 0; j < 5; j++) for (let i = 0; i < 7; i++) { // 35 stars, FWHM ~4 px
    const sx = 30 + 55 * i, sy = 30 + 58 * j, f = 600 + 80 * (j * 7 + i); // SNR ~16..90, peaks under the 234 level
    for (let y = sy - 8; y <= sy + 8; y++) for (let x = sx - 8; x <= sx + 8; x++)
      d[y * w + x] += f / 4 * Math.exp(-((x - sx) ** 2 + (y - sy) ** 2) / (2 * 1.7 ** 2)) / (2 * Math.PI * 1.7 ** 2) * 4;
  }
  const cards = [card("SIMPLE", "T"), card("BITPIX", -32), card("NAXIS", 2), card("NAXIS1", w), card("NAXIS2", h),
    card("EXPTIME", 10), card("BAYERPAT", "GRBG"), card("ROWORDER", "TOP-DOWN"), card("OAFEBIAS", 16), card("PIXSCALE", 2.5),
    card("STACKCNT", 8), card("SITELAT", 41.5), ...extra, ...(link ? [card("SWCREATE", "OAFE Link 0.22.0")] : []), "END".padEnd(80)].join("");
  const head = cards.padEnd(Math.ceil(cards.length / 2880) * 2880), body = Math.ceil(4 * n / 2880) * 2880;
  const buf = new ArrayBuffer(head.length + body), u8 = new Uint8Array(buf), dv = new DataView(buf);
  for (let i = 0; i < head.length; i++) u8[i] = head.charCodeAt(i);
  for (let i = 0; i < n; i++) dv.setFloat32(head.length + 4 * i, d[i] / 255);
  return buf;
}
let id = 0;
const call = async (msg) => { await W.handle({ id: ++id, ...msg }); return sent.at(-1); };
const out = {};
const a = await call({ op: "add", buf: fits([card("SKYZP", 15.5), card("SKYMETH", "oafe-sky 1")]), maxPixels: 1e9 });
const b = await call({ op: "add", buf: fits([card("SKYZP", 15.5)]), maxPixels: 1e9 });
out.withZp = await call({ op: "measure", img: a.img });
out.noMeth = await call({ op: "measure", img: b.img });
out.noImg = await call({ op: "measure", img: 999 });
await call({ op: "set", img: a.img, bayer: "mono" });
out.mono = await call({ op: "measure", img: a.img });
// measureFile against the code the Worker held inline before (the reference copy, kept here verbatim).
function inline(cards, image, bayerOpt, max) {
  const num = (k) => { const v = cards.find((c) => c.key === k)?.value; return typeof v === "number" ? v : null; };
  const u = unitOf(cards), bias = num("BITPIX") === -32 ? Math.max(0, num("OAFEBIAS") ?? 0) : 0;
  const bayer = weight(image, cards, bayerOpt) === 2;
  return measure(image, {
    bayer, unit: u.scale, scale: num("PIXSCALE"), exp: num("EXPTIME"),
    satLevel: u.unit === "adu" ? 250 - bias : 0.98 * max,
    zp: bayer && String(cards.find((c) => c.key === "SKYMETH")?.value ?? "").trim() === "oafe-sky 1" ? num("SKYZP") : null,
  });
}
out.parity = [];
for (const [name, buf, link] of [["zp", fits([card("SKYZP", 15.5), card("SKYMETH", "oafe-sky 1")]), true], ["plain", fits([card("SKYZP", 15.5)], false), false]]) {
  const { cards, image } = parseFits(buf);
  for (const bayer of ["auto", "mono", "RGGB"]) {
    const prep = prepare(image, cards, { bayer, flip: false }), max = stats(prep).max;
    out.parity.push({ name, bayer, link,
      given: [inline(cards, image, bayer, max), measureFile(cards, image, { bayer, max })],
      own: [inline(cards, image, bayer, link ? 0 : max), measureFile(cards, image, { bayer })] });
  }
}
process.stdout.write(JSON.stringify(out));
"""


def run_node(driver, files):
    with tempfile.TemporaryDirectory() as d:
        for f in files:
            shutil.copy(os.path.join(ROOT, "pages", f), os.path.join(d, f))
        with open(os.path.join(d, "package.json"), "w") as f:
            f.write('{"type": "module"}')
        with open(os.path.join(d, "drive.mjs"), "w") as f:
            f.write(driver)
        return json.loads(subprocess.run(["node", "drive.mjs"], cwd=d, check=True, capture_output=True,
                                         text=True).stdout)


def mag(a, b):
    return abs(2.5 * math.log10(a / b))


@unittest.skipUnless(shutil.which("node"), "node not found: the measure tests cannot run")
class Measure(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.j = run_node(DRIVER, ("measure.js", "imgcore.js"))

    def test_synthetic_stars(self):
        a = self.j["a"]
        self.assertFalse(self.j["aBad"])
        self.assertLessEqual(abs(a["stars"] - 48), 1)  # 48 stars above SNR 10, the 6 saturated ones not counted
        self.assertGreaterEqual(self.j["aNoSat"], 53)  # counted when nothing marks them saturated
        self.assertAlmostEqual(a["fwhmPx"], 7, delta=0.7)
        self.assertAlmostEqual(a["fwhmArcsec"], a["fwhmPx"] * 2.5, places=6)
        self.assertFalse(a["undersampled"])
        self.assertAlmostEqual(a["bg"], 40, delta=0.4)  # per stored pixel
        self.assertAlmostEqual(a["noise"], 3, delta=0.15)
        self.assertGreater(a["snr"], 10)
        self.assertIsNone(a["reason"])

    def test_limit_on_the_injected_line(self):
        # Gaussian noise only: SNR = F / (sigma_cell sqrt(n (1 + n / nb))), aperture r = 3 FWHM capped at 8 cells,
        # sky annulus 16..20 cells; sigma_cell = 2 x 3 (four pixels summed). Limit = the flux at SNR 5, per second.
        n, nb = math.pi * 8 ** 2, math.pi * (20 ** 2 - 16 ** 2)
        want = 5 * 6 * math.sqrt(n * (1 + n / nb)) / 10
        lim = self.j["a"]["limit"]
        self.assertLess(mag(lim["adus"], want), 0.3, lim)
        self.assertAlmostEqual(lim["mag"], 20 - 2.5 * math.log10(lim["adus"]), places=6)
        self.assertEqual(self.j["aNoZp"]["mag"], None)  # no zero point: ADU/s only
        self.assertAlmostEqual(self.j["aNoZp"]["adus"], lim["adus"], places=6)
        ne = self.j["aNoExp"]  # no exposure or scale: no rate, no arcsec, never NaN
        self.assertEqual((ne["limit"], ne["reason"], ne["fwhmArcsec"]), (None, "noexp", None))

    def test_undersampled_mono(self):
        b = self.j["b"]
        self.assertTrue(b["undersampled"])
        self.assertAlmostEqual(b["fwhmPx"], 1.5, delta=0.25)
        self.assertEqual(b["stars"], 20)
        self.assertAlmostEqual(b["bg"], 100, delta=1)
        self.assertAlmostEqual(b["noise"], 5, delta=0.25)

    def test_empty_frame(self):
        c = self.j["c"]
        self.assertFalse(self.j["cBad"])
        self.assertEqual((c["stars"], c["limit"], c["reason"], c["fwhmPx"], c["snr"]), (0, None, "nostars", None, None))
        self.assertAlmostEqual(c["bg"], 30, delta=0.3)
        self.assertFalse(self.j["dBad"])
        for d in self.j["d"]:
            self.assertEqual((d["stars"], d["limit"], d["reason"]), (0, None, "nostars"))

    def test_luminance(self):
        L = self.j["lum"]
        self.assertEqual((L["w"], L["h"], L["cell"]), (2, 2, 2))
        # x2 unit: (0,0) 1+2+5+6, (1,0) 3+4+7+8; (0,1) holds 250 (500 >= the level), (1,1) a NaN; column 4 dropped
        self.assertEqual(L["data"], [28, 44, "NaN", "NaN"])
        self.assertEqual((L["monoW"], L["monoNaN"], L["monoCell"]), (5, 8, 1))  # 6x 9 and 250 at the level, 1 NaN
        self.assertEqual(L["planes"], [111, 222])  # an RGB cube: the planes summed

    def test_parity_with_link_photometry(self):
        # firmware/link/test/test_core/test_photometry.cpp: zp 15.5 within 0.05 (Moffat beta 3), 0.08 (beta 2)
        p = self.j["parity"]
        self.assertAlmostEqual(p["zp"]["zp"], 15.5, delta=0.05, msg=p["zp"])
        self.assertGreaterEqual(p["zp"]["n"], 15)
        self.assertAlmostEqual(p["wide"]["zp"], 15.5, delta=0.08, msg=p["wide"])
        self.assertAlmostEqual(p["forced"]["zp"], 15.5, delta=0.05, msg=p["forced"])  # test_forced_at_catalog_positions
        self.assertGreaterEqual(p["forced"]["n"], 8)
        self.assertAlmostEqual(p["sat"]["zp"], 15.5, delta=0.05, msg=p["sat"])  # test_saturated_and_edge_dropped
        self.assertLessEqual(p["sat"]["n"], 14)

    def test_link_frame_saturated_few_faint(self):
        # Review focus 1: saturated bright stars skipped, a limit or null with a reason, never NaN
        for k in ("link", "linkFew"):
            m = self.j[k]
            self.assertFalse(self.j[k + "Bad"], m)
            self.assertLessEqual(m["stars"], 14, m)
            if m["limit"] is None:
                self.assertIn(m["reason"], ("nostars", "fewstars"))
            else:
                self.assertIsNone(m["reason"])
                self.assertGreater(m["limit"]["adus"], 0)
        self.assertIsNotNone(self.j["link"]["limit"], self.j["link"])
        self.assertTrue(self.j["link"]["undersampled"])  # FWHM 0.8 cells: under 2 cells (a Gaussian on them reads ~2.4 px)
        self.assertIsNone(self.j["linkFew"]["limit"])
        self.assertLessEqual(self.j["linkFew"]["stars"], 2)

    def test_speed(self):
        s = self.j["speed"]
        print(f"\nmeasure: 1280x948 mosaic, {s['stars']} stars, {s['ms']:.0f} ms (node)")
        self.assertFalse(s["bad"])
        self.assertGreater(s["stars"], 100)  # random places: the blend rule drops ~half
        self.assertLess(s["ms"], 2000)


@unittest.skipUnless(shutil.which("node"), "node not found: the measure tests cannot run")
class WorkerMeasure(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.j = run_node(WORKER, ("compare.worker.js", "fits.js", "exif.js", "imgcore.js", "measure.js"))

    def test_measure_call(self):
        a, b = self.j["withZp"], self.j["noMeth"]
        self.assertTrue(a["ok"], a)
        m = a["meas"]
        self.assertEqual(m["stars"], 35)
        self.assertAlmostEqual(m["bg"], 10, delta=0.3)  # mean ADU / 255 read back as ADU, per stored pixel
        self.assertAlmostEqual(m["fwhmArcsec"], m["fwhmPx"] * 2.5, places=6)
        self.assertAlmostEqual(m["limit"]["mag"], 15.5 - 2.5 * math.log10(m["limit"]["adus"]), places=6)
        self.assertIsNone(b["meas"]["limit"]["mag"])  # SKYZP without SKYMETH = oafe-sky 1: no magnitude
        self.assertEqual((self.j["noImg"]["ok"], self.j["noImg"]["error"]), (False, "noimg"))
        self.assertIsNone(self.j["mono"]["meas"]["limit"]["mag"])  # shown as mono: SKYZP (per 2x2 cell) does not apply

    def test_measure_file_equals_the_old_inline_code(self):
        self.assertEqual(len(self.j["parity"]), 6)
        for p in self.j["parity"]:
            a, b = p["given"]
            self.assertEqual(a, b, p["name"] + p["bayer"])
            if p["link"] and p["bayer"] == "auto":
                self.assertGreater(a["stars"], 0)  # the field is not measured empty
            if not p["link"] and p["bayer"] == "mono":  # the max is the prepared image's: equal on a mono read only
                self.assertEqual(p["own"][0], p["own"][1])
            if p["link"]:  # an ADU file ignores max
                self.assertEqual(*p["own"])


if __name__ == "__main__":
    unittest.main()
