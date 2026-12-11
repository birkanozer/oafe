// The reach model of firmware/link/tools/reach_estimate.py (the reference; its docstring explains it) for the Pages
// calculator: which objects an eyepiece x Barlow can show from a site, and the frames each needs. Change both together:
// tools/tests/test_pages_reach.py runs both on the same inputs. Every constant is an assumption until a plate-solved
// sky session measures the zero point and e-/ADU.

// Fixed by the model (reach_estimate.py's constants). exp and maxFrames are the Link's longest frame and most frames
// (kSessionExpMax, kSessionCountMax in firmware/link/src/core/Session.hpp).
export const K = {
  clearCm2: 42, d0: 76, throughput: 0.25, f0: 1e6, noise: 13, exp: 26, maxFrames: 999, minAlt: 30, sunAlt: -18,
  stepMin: 10, coreGain: 2.5, coreMag: 12, oclMag: 11,
};
// The user's rig: the 76/700 kit and the OV5640 camera module (reach_estimate.py's D, TEL_FL, ... SKY).
export const DEFAULTS = {
  d: 76, fl: 700, eyepieces: [25, 12.5, 8], barlows: [1, 2, 3, 0.5], camFl: 3.6, pixUm: 1.4, w: 2556, h: 1920,
  pupil: 1.4, afov: 50, sky: 20.5,
};
// Group index of an object (reach_estimate.py's GROUPS, same order): galaxies, nebulae, globulars, open clusters.
export const GAL = 0, NEB = 1, GLOB = 2, OCL = 3;
export const SNR = [5, 10, 20]; // faint, clear, good

const RAD = Math.PI / 180, DEG = 180 / Math.PI;
const pmod = (x, m) => { const r = x % m; return r < 0 ? r + m : r; }; // Python's float %

// A ngc.json row (tools/make_pages_ngc.py) as reach_estimate.py's load() object.
export const obj = (r) => ({ name: r[0], m: r[1], common: r[2], group: r[3], ra: r[4], dec: r[5], a: r[6], mag: r[7], sb: r[8] });

// The clear aperture: the kit's 42 cm2, scaled with the aperture (the same central obstruction share).
const clear = (p) => { const t = p.d / K.d0; return K.clearCm2 * (t * t); };

export function optics(p, e, bl) {
  const mag = p.fl * bl / e;
  const scale = 206.265 * p.pixUm / (mag * p.camFl);
  const circle = p.afov / mag * 60;
  const q = p.pupil / (p.d / mag);
  return { e, b: bl, mag, light: Math.min(1, q * q), scale, fw: Math.min(p.w * scale / 60, circle), fh: Math.min(p.h * scale / 60, circle) };
}

// Frames of K.exp s for an SNR per 2x2-binned pixel on surface brightness sb (mag/arcsec2).
export function frames(p, o, sb, snr) {
  const k = K.f0 * clear(p) * K.throughput * o.light * (o.scale * o.scale);
  const r = k * 10 ** (-0.4 * sb), rs = k * 10 ** (-0.4 * p.sky);
  const one = r * K.exp * 2 / Math.sqrt((r + rs) * K.exp + K.noise * K.noise);
  const x = snr / one;
  return Math.ceil(x * x);
}

// The surface brightness the presets use (the core's for a galaxy whose disc is out of reach), or null when the object
// is judged by its stars or has none.
export function presetSb(p, o, ob) {
  if (ob.group === OCL || ob.sb == null) return null;
  if (ob.group === GAL && ob.mag != null && ob.mag <= K.coreMag && frames(p, o, ob.sb, 10) > K.maxFrames) return ob.sb - K.coreGain;
  return ob.sb;
}

// Frames of the clear preset, or null (reach_estimate.py's needed_frames).
export function neededFrames(p, o, ob) {
  if (ob.group === OCL) return ob.mag != null && ob.mag <= K.oclMag ? 1 : null;
  const sb = presetSb(p, o, ob);
  return sb == null ? null : frames(p, o, sb, 10);
}

export function sunRadec(jd) {
  const n = jd - 2451545.0;
  const L = pmod(280.460 + 0.9856474 * n, 360) * RAD, g = pmod(357.528 + 0.9856003 * n, 360) * RAD;
  const lam = L + 1.915 * RAD * Math.sin(g) + 0.020 * RAD * Math.sin(2 * g);
  const eps = (23.439 - 4e-7 * n) * RAD;
  return [pmod(Math.atan2(Math.cos(eps) * Math.sin(lam), Math.cos(lam)) * DEG, 360), Math.asin(Math.sin(eps) * Math.sin(lam)) * DEG];
}

// Minutes each object spends above K.minAlt while the Sun is below K.sunAlt, local noon (from lon) to noon after the
// UTC date y-m-d (m 1..12; a day past the month's end rolls over). Also the night's dark minutes.
export function darkMinutes(objs, lat, lon, y, m, d) {
  const t0us = Date.UTC(y, m - 1, d, 12) * 1000 - Math.round(lon / 15 * 3600e6);
  const jd0 = t0us / 1e6 / 86400 + 2440587.5;
  const phi = lat * RAD, sp = Math.sin(phi), cp = Math.cos(phi);
  const n = objs.length, ra = new Float64Array(n), a = new Float64Array(n), b = new Float64Array(n);
  for (let k = 0; k < n; k++) {
    ra[k] = objs[k].ra * RAD;
    a[k] = sp * Math.sin(objs[k].dec * RAD);
    b[k] = cp * Math.cos(objs[k].dec * RAD);
  }
  const lim = Math.sin(K.minAlt * RAD), sunLim = Math.sin(K.sunAlt * RAD);
  const mins = new Int32Array(n);
  let dark = 0;
  for (let i = 0; i < 24 * 60; i += K.stepMin) {
    const jd = jd0 + i / 1440;
    const lst = pmod(280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon, 360) * RAD;
    const s = sunRadec(jd), sra = s[0] * RAD, sdec = s[1] * RAD;
    if (sp * Math.sin(sdec) + cp * Math.cos(sdec) * Math.cos(lst - sra) > sunLim) continue;
    dark += K.stepMin;
    for (let k = 0; k < n; k++) if (a[k] + b[k] * Math.cos(lst - ra[k]) >= lim) mins[k] += K.stepMin;
  }
  return { mins, dark };
}

// Reachable objects with optics o: per group [tonight, this year] and the Messier ones [tonight, this year].
export function count(p, o, objs, tonight, best) {
  const cnt = [[0, 0], [0, 0], [0, 0], [0, 0]], mes = [0, 0];
  for (let k = 0; k < objs.length; k++) {
    const ob = objs[k], n = neededFrames(p, o, ob);
    if (n == null || n > K.maxFrames) continue;
    const need = n * K.exp / 60, tn = tonight[k], by = best[k];
    const t = tn >= need && tn > 0, yr = by >= need && by > 0;
    cnt[ob.group][0] += t; cnt[ob.group][1] += yr;
    if (ob.m) { mes[0] += t; mes[1] += yr; }
  }
  return { cnt, mes };
}
