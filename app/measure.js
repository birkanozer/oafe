// Star measures for the compare page (m17): star count, FWHM, background, noise, the stars' SNR and the limit at SNR 5.
// Pure (no DOM), so the page's Worker and the tests both use it. Linear images only (FITS, never a stretched JPEG).
// The luminance and the aperture are the Link's (firmware/link/src/core/Photometry.cpp, m18): each 2x2 CFA cell's four
// stored pixels summed, aperture 3 x FWHM with its curve of growth, so the file's SKYZP turns a flux into a magnitude.
// Units: fwhmPx, bg and noise per stored pixel (on a mosaic the FWHM reads high below about one cell) (a cell's sum / 4 and its noise / 2 on a mosaic); fluxes and the limit
// in luminance ADU (the cell sum), per second of one frame's exposure.

import { unitOf, weight } from "./imgcore.js";

const PROBE_R = 3, AP_MIN = 2.5, AP_MAX = 8, FWHM_SNR = 20, MIN_SNR = 10, MIN_SKY = 20, SKY_SIG_MIN = 0.5;
const COG_STARS = 10, CLIP = 3, BLEND_MAG = 2.5, MAX_FW = 64; // Photometry.cpp's constants
const TILE = 32, K_DET = 5, MAX_CAND = 3000, FIT_STARS = 20, LIMIT_SNR = 5, LINE_SNR = 100;

const median = (a) => {
  const s = Float64Array.from(a).sort(), n = s.length;
  return n ? (s[(n - 1) >> 1] + s[n >> 1]) / 2 : NaN;
};
const fin = (v) => (Number.isFinite(v) ? v : null);

// The luminance cells: on a mosaic the sum of each 2x2 cell (an odd last row or column dropped), else the pixel (an
// RGB cube: its planes summed). `unit` scales the file's values to ADU; a pixel at or over `satLevel` (in ADU) or not
// finite makes its cell NaN, as the Link marks saturated cells.
export function luminance(img, { bayer = false, unit = 1, satLevel = Infinity } = {}) {
  const { w, h, data } = img, px = (v) => { const s = v * unit; return Number.isFinite(s) && s < satLevel ? s : NaN; };
  if (img.planes === 3 || !bayer) {
    const n = w * h, out = new Float32Array(n);
    for (let i = 0; i < n; i++) out[i] = img.planes === 3 ? px(data[i]) + px(data[n + i]) + px(data[2 * n + i]) : px(data[i]);
    return { w, h, data: out, cell: 1 };
  }
  const cw = w >> 1, ch = h >> 1, out = new Float32Array(cw * ch);
  for (let y = 0; y < ch; y++) for (let x = 0; x < cw; x++) {
    const i = 2 * y * w + 2 * x;
    out[y * cw + x] = px(data[i]) + px(data[i + 1]) + px(data[i + w]) + px(data[i + w + 1]);
  }
  return { w: cw, h: ch, data: out, cell: 2 };
}

// Calls f(v, d2, dx, dy) for each cell centre within r of (x, y); false when one lies outside the frame (skipped).
function each(L, x, y, r, f) {
  const x0 = Math.floor(x - r), x1 = Math.ceil(x + r), y0 = Math.floor(y - r), y1 = Math.ceil(y + r);
  let inside = true;
  for (let cy = y0; cy <= y1; cy++) for (let cx = x0; cx <= x1; cx++) {
    const dx = cx - x, dy = cy - y, d2 = dx * dx + dy * dy;
    if (d2 > r * r) continue;
    if (cx < 0 || cy < 0 || cx >= L.w || cy >= L.h) { inside = false; continue; }
    f(L.data[cy * L.w + cx], d2, dx, dy);
  }
  return inside;
}

// Aperture sum; good is false when a cell is NaN (saturated or invalid) or outside the frame.
function apSum(L, x, y, r) {
  let s = 0, n = 0, good = true;
  good = each(L, x, y, r, (v) => { good &&= !Number.isNaN(v); s += v; n++; }) && good;
  return { s, n, good };
}

// Sigma-clipped mean of the annulus rIn..rOut (NaN and off-frame cells skipped); null with too few cells.
function sky(L, x, y, rIn, rOut) {
  let mean = 0, sig = Infinity, n = 0;
  for (let it = 0; it < 5; it++) {
    const take = (v, d2) => d2 >= rIn * rIn && !Number.isNaN(v) && Math.abs(v - mean) <= CLIP * sig;
    let s = 0, c = 0, ss = 0;
    each(L, x, y, rOut, (v, d2) => { if (take(v, d2)) { s += v; c++; } });
    if (c < MIN_SKY) return null;
    const m = s / c;
    each(L, x, y, rOut, (v, d2) => { if (take(v, d2)) ss += (v - m) * (v - m); });
    const same = c === n && Math.abs(m - mean) < 1e-4;
    mean = m; sig = Math.max(SKY_SIG_MIN, Math.sqrt(ss / (c - 1))); n = c;
    if (same) break;
  }
  return { mean, sig, n };
}

const hasNaN = (L, p, r) => { let bad = false; each(L, p.x, p.y, r, (v) => { bad ||= Number.isNaN(v); }); return bad; };

// Photometry.cpp's aperture photometry at the given positions [{ x, y, m }] (cells; m a magnitude for its blend rule:
// a neighbour less than 2.5 mag fainter within the radius drops a star): the FWHM pass sizes the aperture r, then each
// star's sum, annulus sky and SNR (kept from SNR 10), then the curve of growth. `clean` also drops a star with a NaN
// cell in its annulus (a found star beside a saturated one: the Link's catalog names those, a finder does not).
// Unlike the Link it keeps every star, not the best 64. -> { r, cog, stars: [{ i, x, y, flux (x cog), snr, sky, sig }] }
export function photometry(L, pos, { clean = false } = {}) {
  const inFrame = (p) => p.x >= 0 && p.y >= 0 && p.x <= L.w - 1 && p.y <= L.h - 1;
  const crowded = (i, r) => {
    const a = pos[i];
    return pos.some((b, j) => j !== i && (b.x - a.x) ** 2 + (b.y - a.y) ** 2 < r * r && b.m < a.m + BLEND_MAG);
  };
  const fw = [];
  pos.forEach((p, i) => {
    if (!inFrame(p) || fw.length === MAX_FW || crowded(i, 2 * PROBE_R)) return;
    const a = apSum(L, p.x, p.y, PROBE_R), b = a.good && sky(L, p.x, p.y, 2 * PROBE_R, 2 * PROBE_R + 4);
    if (!b || (clean && hasNaN(L, p, 2 * PROBE_R + 4))) return;
    if (a.s - a.n * b.mean < FWHM_SNR * b.sig * Math.sqrt(a.n * (1 + a.n / b.n))) return;
    let peak = 0, area = 0;
    each(L, p.x, p.y, 1.5, (v) => { peak = Math.max(peak, v - b.mean); });
    each(L, p.x, p.y, PROBE_R, (v) => { area += v - b.mean >= peak / 2; });
    fw.push(2 * Math.sqrt(area / Math.PI));
  });
  const r = Math.min(AP_MAX, Math.max(AP_MIN, 3 * (fw.length ? median(fw) : 1)));
  const rIn = Math.max(2 * r, r + 3), rOut = rIn + 4;

  const m = [];
  pos.forEach((p, i) => {
    if (!inFrame(p) || crowded(i, rIn)) return;
    const a = apSum(L, p.x, p.y, r), b = a.good && sky(L, p.x, p.y, rIn, rOut);
    if (!b || (clean && hasNaN(L, p, rOut))) return;
    const flux = a.s - a.n * b.mean, snr = flux / (b.sig * Math.sqrt(a.n * (1 + a.n / b.n)));
    if (snr >= MIN_SNR) m.push({ i, x: p.x, y: p.y, flux, snr, sky: b.mean, sig: b.sig, nSky: b.n });
  });

  // Curve of growth: the flux in r..2r of the brightest stars (a cell off the sky by over 3 sigma counts as sky),
  // applied only when it stands out of its scatter.
  let cog = 1, e2 = 0;
  const f = [];
  for (const q of [...m].sort((a, b) => b.snr - a.snr)) {
    if (f.length >= COG_STARS || q.snr < 3 * MIN_SNR) break;
    let ring = 0, nRing = 0, ok = true;
    const inside = each(L, q.x, q.y, 2 * r, (v, d2) => {
      ok &&= !Number.isNaN(v);
      if (d2 <= r * r) return;
      nRing++;
      if (Math.abs(v - q.sky) <= CLIP * q.sig) ring += v - q.sky;
    });
    if (!inside || !ok) continue;
    e2 += (q.sig * q.sig * nRing * (1 + nRing / q.nSky)) / (q.flux * q.flux);
    f.push(1 + ring / q.flux);
  }
  if (f.length >= 3) {
    const med = median(f), spread = Math.max(1.4826 * median(f.map((v) => Math.abs(v - med))), Math.sqrt(e2 / f.length));
    if (med - 1 > (CLIP * 1.2533 * spread) / Math.sqrt(f.length)) cog = med;
  }
  return { r, cog, stars: m.map((s) => ({ ...s, flux: s.flux * cog })) };
}

// Background and noise: per 32-cell tile the mean of the cells within 3 sigma of the median, and 1.4826 x MAD; the
// image's values are the tiles' medians. -> { bg, noise, tile(x, y) -> the tile's level }
function background(L) {
  const { w, h, data } = L, tw = Math.ceil(w / TILE), th = Math.ceil(h / TILE), lv = new Float64Array(tw * th).fill(NaN);
  const buf = new Float32Array(TILE * TILE), bgs = [], sds = [];
  for (let ty = 0; ty < th; ty++) for (let tx = 0; tx < tw; tx++) {
    let k = 0;
    for (let y = ty * TILE; y < Math.min(h, ty * TILE + TILE); y++) for (let x = tx * TILE; x < Math.min(w, tx * TILE + TILE); x++) {
      const v = data[y * w + x];
      if (Number.isFinite(v)) buf[k++] = v;
    }
    if (k < 16) continue;
    const v = buf.subarray(0, k), med = median(v), sd = 1.4826 * median(v.map((x) => Math.abs(x - med)));
    let s = 0, c = 0;
    for (const x of v) if (Math.abs(x - med) <= CLIP * sd) { s += x; c++; }
    lv[ty * tw + tx] = s / c;
    bgs.push(s / c);
    sds.push(sd);
  }
  return { bg: median(bgs), noise: median(sds), tile: (x, y) => lv[Math.floor(y / TILE) * tw + Math.floor(x / TILE)] };
}

// Local maxima over the tile's level + 5 noise (a plateau gives one: ties go to the first in scan order; a NaN
// neighbour is no maximum), brightest first, at most MAX_CAND.
function find(L, bg) {
  const { w, h, data } = L, thr = K_DET * Math.max(bg.noise, SKY_SIG_MIN), c = [];
  for (let y = 1; y < h - 1; y++) for (let x = 1; x < w - 1; x++) {
    const i = y * w + x, v = data[i], peak = v - bg.tile(x, y);
    if (!(peak > thr)) continue;
    let max = true;
    for (let dy = -1; dy <= 1 && max; dy++) for (let dx = -1; dx <= 1; dx++) {
      if (!dx && !dy) continue;
      const nb = data[i + dy * w + dx];
      if (dy < 0 || (dy === 0 && dx < 0) ? !(v > nb) : !(v >= nb)) { max = false; break; }
    }
    if (max) c.push({ x, y, peak });
  }
  return c.sort((a, b) => b.peak - a.peak).slice(0, MAX_CAND).map((s) => ({ x: s.x, y: s.y, m: -2.5 * Math.log10(s.peak) }));
}

// FWHM (cells) of a Gaussian fitted to a star's cells over 3 sigma: ln I = c0 + c1 dx + c2 dy + c3 d2, weighted by
// I^2; the cell's own box (1/12 cell^2) taken out of the variance. null when the fit fails.
function gaussFwhm(L, s, r) {
  const A = Array.from({ length: 4 }, () => new Float64Array(5));
  let k = 0;
  each(L, s.x, s.y, r, (v, d2, dx, dy) => {
    const I = v - s.sky;
    if (!(I > CLIP * s.sig)) return;
    const f = [1, dx, dy, d2], wt = I * I, z = Math.log(I);
    for (let a = 0; a < 4; a++) {
      for (let b = 0; b < 4; b++) A[a][b] += wt * f[a] * f[b];
      A[a][4] += wt * f[a] * z;
    }
    k++;
  });
  if (k < 5) return null;
  for (let c = 0; c < 4; c++) { // Gauss-Jordan with partial pivoting
    let p = c;
    for (let q = c + 1; q < 4; q++) if (Math.abs(A[q][c]) > Math.abs(A[p][c])) p = q;
    [A[c], A[p]] = [A[p], A[c]];
    if (!A[c][c]) return null;
    for (let q = 0; q < 4; q++) if (q !== c) {
      const t = A[q][c] / A[c][c];
      for (let b = c; b < 5; b++) A[q][b] -= t * A[c][b];
    }
  }
  const c3 = A[3][4] / A[3][3];
  if (!(c3 < 0)) return null;
  return 2 * Math.sqrt(2 * Math.LN2) * Math.sqrt(Math.max(0.01, -1 / (2 * c3) - 1 / 12));
}

// The limit: log SNR against log flux fitted on the stars up to SNR 100 (all when fewer than 3), extrapolated to SNR 5.
// A narrow flux range or an unphysical slope falls back to slope 1 (background-limited). Flux in luminance ADU.
function limitFlux(stars) {
  let pts = stars.filter((s) => s.snr <= LINE_SNR);
  if (pts.length < 3) pts = stars;
  if (pts.length < 3) return null;
  const x = pts.map((s) => Math.log10(s.flux)), y = pts.map((s) => Math.log10(s.snr)), n = pts.length;
  const xm = x.reduce((a, b) => a + b) / n, ym = y.reduce((a, b) => a + b) / n;
  let sxx = 0, sxy = 0;
  for (let i = 0; i < n; i++) { sxx += (x[i] - xm) ** 2; sxy += (x[i] - xm) * (y[i] - ym); }
  let b = sxy / sxx;
  if (!(sxx / n > 0.0025 && b >= 0.3 && b <= 1.5)) b = 1;
  return fin(10 ** (xm + (Math.log10(LIMIT_SNR) - ym) / b));
}

// img: { w, h, data, planes? } as fits.js reads it (the file's own row order: a mosaic's cells start at row 0).
// bayer: a mosaic; unit: file value -> ADU; scale: arcsec per stored pixel; satLevel: ADU; zp: SKYZP (mag at 1 ADU/s,
// given only for SKYMETH = oafe-sky 1); exp: one frame's exposure, s. Every number is finite or null.
// -> { stars, fwhmPx, fwhmArcsec, undersampled, bg, noise, snr, limit: { adus, mag } | null, reason }
export function measure(img, { bayer = false, unit = 1, scale = null, satLevel = Infinity, zp = null, exp = null } = {}) {
  const L = luminance(img, { bayer, unit, satLevel }), bg = background(L);
  const stars = Number.isFinite(bg.bg) ? photometry(L, find(L, bg), { clean: true }).stars : [];
  const fits = [...stars].sort((a, b) => b.flux - a.flux).slice(0, FIT_STARS).map((s) => gaussFwhm(L, s, AP_MAX)).filter((v) => v);
  const fwhmPx = fits.length ? median(fits) * L.cell : null;
  const flux = stars.length ? limitFlux(stars) : null, adus = flux && exp > 0 ? flux / exp : null;
  return {
    stars: stars.length, fwhmPx, fwhmArcsec: fwhmPx && scale > 0 ? fwhmPx * scale : null,
    undersampled: fwhmPx !== null && fwhmPx < 2 * L.cell, // under 2 of the cells measured on (2 px mono, 4 px mosaic)
    bg: fin(bg.bg / L.cell ** 2), noise: fin(bg.noise / L.cell), snr: stars.length ? median(stars.map((s) => s.snr)) : null,
    limit: adus ? { adus, mag: Number.isFinite(zp) ? zp - 2.5 * Math.log10(adus) : null } : null,
    reason: adus ? null : !stars.length ? "nostars" : !flux ? "fewstars" : "noexp",
  };
}

// The one measure entry for every caller (the compare page's Worker, the Link page's benchmark): a FITS's cards and image
// -> measure()'s result, with the options read from the cards. bayer: the user's override ("auto" = the file's own
// BAYERPAT); max: the prepared image's maximum for the satLevel of a file not in ADU (null = this image's own maximum).
export function measureFile(cards, image, { bayer = "auto", max = null } = {}) {
  const num = (k) => { const v = cards.find((c) => c.key === k)?.value; return typeof v === "number" ? v : null; };
  const u = unitOf(cards), bias = num("BITPIX") === -32 ? Math.max(0, num("OAFEBIAS") ?? 0) : 0;
  const mosaic = weight(image, cards, bayer) === 2;
  if (max === null && u.unit !== "adu") { // one scan over the finite samples
    max = -Infinity;
    for (const v of image.data) if (Number.isFinite(v) && v * u.scale > max) max = v * u.scale;
  }
  return measure(image, {
    bayer: mosaic, unit: u.scale, scale: num("PIXSCALE"), exp: num("EXPTIME"),
    // the Link's rule: a raw level of 250 is saturated (a calibrated stack has its bias taken off); else the top 2 %
    satLevel: u.unit === "adu" ? 250 - bias : 0.98 * max,
    // SKYZP is per 2x2 cell sum: no magnitude on a mosaic shown as mono
    zp: mosaic && String(cards.find((c) => c.key === "SKYMETH")?.value ?? "").trim() === "oafe-sky 1" ? num("SKYZP") : null,
  });
}

// Altitude (m21 amendment 2026-12-20): the airmass at altDeg (Kasten & Young 1989; ~0.9997 at the zenith, ~38 at the
// horizon) and a magnitude brought to the zenith with an extinction of k mag per airmass. k is an estimate (green,
// clear sky), one constant to swap after the sky nights.
export const EXTINCTION_K = 0.25;
export const airmass = (altDeg) => 1 / (Math.sin(altDeg * Math.PI / 180) + 0.50572 * (altDeg + 6.07995) ** -1.6364);
export const toZenith = (mag, altDeg, k = EXTINCTION_K) => mag + k * (airmass(altDeg) - 1);
