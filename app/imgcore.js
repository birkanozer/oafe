// The compare page's image core: units, row order, debayer, statistics, stretch and pixel probe on the plain
// `{ cards, image }` that fits.js returns. Pure (no DOM), so the page, its Worker and the tests all use it.
// A prepared image is `{ w, h, ch, data }`: ch planes of w*h floats, unit-scaled, row 0 = top.

const card = (cards, key) => cards.find((c) => c.key === key)?.value;
const BAYERS = ["RGGB", "BGGR", "GRBG", "GBRG"];

// The Link writes its frames as 8-bit ADU << 8 (BITPIX 16) and its stacks and masters as mean ADU / 255 (BITPIX -32);
// both read as 8-bit ADU. Any other file keeps its own values and links a stretch only within its own BITPIX class.
export function unitOf(cards) {
  const bitpix = Number(card(cards, "BITPIX"));
  if (String(card(cards, "SWCREATE") ?? "").startsWith("OAFE Link")) {
    if (bitpix === 16) return { unit: "adu", scale: 1 / 256, cls: "adu" };
    if (bitpix === -32) return { unit: "adu", scale: 255, cls: "adu" };
  }
  return { unit: "data", scale: 1, cls: "bitpix" + bitpix };
}

// FITS rows run bottom-up unless ROWORDER says otherwise.
export const bottomUp = (cards) => String(card(cards, "ROWORDER") ?? "").trim().toUpperCase() !== "TOP-DOWN";

// The Bayer pattern is read in the file's own row order (row 0 of the file first), then the rows are flipped for
// display.
const patternOf = (image, cards, bayer) => {
  const name = bayer === "auto" ? card(cards, "BAYERPAT") ?? "" : bayer;
  const pat = image.planes === 3 ? null : String(name).trim().toUpperCase();
  return BAYERS.includes(pat) ? pat : null;
};

// What an image will hold, in units of one mono image's 8 bytes a pixel (float source + float prepared copy): a mono
// image 1, a Bayer mosaic 2 (1 + 3 planes = 16 B), an RGB cube 3 (3 + 3 planes = 24 B). Known before prepare() runs.
export const weight = (image, cards, bayer = "auto") => (image.planes === 3 ? 3 : patternOf(image, cards, bayer) ? 2 : 1);

export function prepare(image, cards, { bayer = "auto", flip } = {}) {
  const { w, h } = image, n = w * h, src = image.data, { scale } = unitOf(cards);
  const pat = patternOf(image, cards, bayer);
  const col = pat ? Array.from(pat, (c) => "RGB".indexOf(c)) : null;
  const ch = image.planes === 3 || col ? 3 : 1, out = new Float32Array(ch * n), top = flip ?? bottomUp(cards);
  const dst = (y) => (top ? h - 1 - y : y) * w;
  if (!col) {
    for (let c = 0; c < ch; c++) for (let y = 0; y < h; y++) {
      const s = c * n + y * w, d = c * n + dst(y);
      for (let x = 0; x < w; x++) out[d + x] = src[s + x] * scale;
    }
    return { w, h, ch, data: out };
  }
  // Bilinear: a missing colour is the mean of the finite 3x3 neighbours that have it (NaN stays out of the average).
  const sum = new Float64Array(3), cnt = new Int32Array(3);
  for (let y = 0; y < h; y++) for (let x = 0; x < w; x++) {
    sum.fill(0); cnt.fill(0);
    const y0 = Math.max(0, y - 1), y1 = Math.min(h - 1, y + 1), x0 = Math.max(0, x - 1), x1 = Math.min(w - 1, x + 1);
    for (let ny = y0; ny <= y1; ny++) for (let nx = x0; nx <= x1; nx++) {
      const v = src[ny * w + nx], k = col[(ny & 1) * 2 + (nx & 1)];
      if (Number.isFinite(v)) { sum[k] += v; cnt[k]++; }
    }
    const own = col[(y & 1) * 2 + (x & 1)], o = dst(y) + x;
    for (let c = 0; c < 3; c++) out[c * n + o] = (c === own ? src[y * w + x] : sum[c] / cnt[c]) * scale;
  }
  return { w, h, ch, data: out };
}

const mid = (s) => (s.length ? (s[(s.length - 1) >> 1] + s[s.length >> 1]) / 2 : NaN);

// v: Float32Array of finite values (sorted in place).
function summary(v) {
  v.sort();
  const med = mid(v), dev = new Float32Array(v.length);
  for (let i = 0; i < v.length; i++) dev[i] = Math.abs(v[i] - med);
  const at = (i) => v[i] ?? NaN;
  const p = at(Math.floor(0.9999 * (v.length - 1)));
  return { median: med, mad: mid(dev.sort()), min: at(0), max: at(v.length - 1), p };
}

// Median, MAD and the 99.99th percentile of the luminance (the mean of the channels), on at least 100 000 finite
// pixels (all of them when fewer); min and max over every finite sample of every channel. The stride is odd so every
// site of a Bayer mosaic is sampled; NaN or Inf samples make it shrink until the finite count is enough.
export function stats(prep) {
  const { w, h, ch, data } = prep, n = w * h;
  const lum = (i) => { let s = 0; for (let c = 0; c < ch; c++) s += data[c * n + i]; return s / ch; };
  let step = Math.max(1, (Math.floor(n / 1e5) - 1) | 1), buf, k;
  for (;;) {
    buf = new Float32Array(Math.ceil(n / step)); k = 0;
    for (let i = 0; i < n; i += step) {
      const v = lum(i);
      if (Number.isFinite(v)) buf[k++] = v;
    }
    if (k >= 1e5 || step === 1) break;
    step = step > 3 ? (step >> 1) | 1 : 1;
  }
  const r = summary(buf.subarray(0, k));
  let min = Infinity, max = -Infinity;
  for (const v of data) {
    if (!Number.isFinite(v)) continue;
    if (v < min) min = v;
    if (v > max) max = v;
  }
  return { median: r.median, mad: r.mad, p9999: r.p, min: min === Infinity ? NaN : min, max: max === -Infinity ? NaN : max };
}

// The midtone transfer function (PixInsight's): m maps to 0.5.
export const mtf = (m, x) => (x <= 0 ? 0 : x >= 1 ? 1 : ((m - 1) * x) / ((2 * m - 1) * x - m));

// STF style: black at median - 2.8 sigma (clipped at the minimum), white at the 99.99th percentile, the midtone that
// puts the median at 0.25; one set from the luminance for every channel. A constant image has no spread to stretch:
// it gets mid-grey.
export function autoStretch(st) {
  const black = Math.max(st.min, st.median - 2.8 * 1.4826 * st.mad), white = st.p9999;
  if (!(st.mad > 0) || !(white > black)) return { black: st.median - 0.5, mid: 0.5, white: st.median + 0.5 };
  return { black, mid: mtf(0.25, (st.median - black) / (white - black)), white };
}

// The crop (inside the image) drawn at `scale` as round(crop.w*scale) x round(crop.h*scale) RGBA pixels: nearest
// neighbour from 1 up, the box average of the finite pixels below 1. A pixel with no finite value draws black.
export function toRGBA(prep, s, crop, scale) {
  const { w, ch, data } = prep, n = w * prep.h;
  const ow = Math.max(1, Math.round(crop.w * scale)), oh = Math.max(1, Math.round(crop.h * scale));
  const out = new Uint8ClampedArray(ow * oh * 4);
  const range = 1 / (s.white - s.black);
  const span = (len, o, size) => { // [start, end) of each output pixel's source box
    const a = new Int32Array(len), b = new Int32Array(len);
    for (let i = 0; i < len; i++) {
      a[i] = o + Math.floor(i / scale);
      b[i] = scale >= 1 ? a[i] + 1 : o + Math.min(size, Math.max(a[i] - o + 1, Math.floor((i + 1) / scale)));
    }
    return [a, b];
  };
  const [xa, xb] = span(ow, crop.x, crop.w), [ya, yb] = span(oh, crop.y, crop.h);
  for (let oy = 0; oy < oh; oy++) for (let ox = 0; ox < ow; ox++) {
    const o = (oy * ow + ox) * 4;
    for (let c = 0; c < 3; c++) {
      const base = Math.min(c, ch - 1) * n;
      let sum = 0, k = 0;
      for (let y = ya[oy]; y < yb[oy]; y++) for (let x = xa[ox]; x < xb[ox]; x++) {
        const v = data[base + y * w + x];
        if (Number.isFinite(v)) { sum += v; k++; }
      }
      out[o + c] = 255 * mtf(s.mid, (sum / k - s.black) * range); // NaN (no finite pixel) clamps to 0
    }
    out[o + 3] = 255;
  }
  return out;
}

// The value of each channel at (x, y) and the local background and noise: median and 1.4826 x MAD of the luminance
// on the ring 8 <= r <= 16 px around it (in-image, finite pixels only).
export function probe(prep, x, y) {
  const { w, h, ch, data } = prep, n = w * h, ring = new Float32Array(1089);
  let k = 0;
  const y0 = Math.max(0, y - 16), y1 = Math.min(h - 1, y + 16), x0 = Math.max(0, x - 16), x1 = Math.min(w - 1, x + 16);
  for (let ny = y0; ny <= y1; ny++) for (let nx = x0; nx <= x1; nx++) {
    const r2 = (nx - x) ** 2 + (ny - y) ** 2;
    if (r2 < 64 || r2 > 256) continue;
    let v = 0;
    for (let c = 0; c < ch; c++) v += data[c * n + ny * w + nx];
    v /= ch;
    if (Number.isFinite(v)) ring[k++] = v;
  }
  const r = summary(ring.subarray(0, k));
  const value = Array.from({ length: ch }, (_, c) => data[c * n + y * w + x]);
  value.forEach((v, c) => { if (!Number.isFinite(v)) value[c] = null; });
  return { value, bg: r.median, noise: 1.4826 * r.mad };
}
