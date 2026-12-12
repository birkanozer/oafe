// The reach model of firmware/link/tools/reach_estimate.py (the reference; its docstring explains it) for the Pages
// calculator: which objects an eyepiece x Barlow can show from a site, the frames each needs, and the Moon's light.
// Change both together: tools/tests/test_pages_reach.py runs both on the same inputs. Every constant is an assumption
// until a plate-solved sky session measures the zero point and e-/ADU. The page-only helpers at the end (lists, the
// eyepiece x Barlow table, the stored rig, the session planner) have no Python twin; the same test runs them.

// Fixed by the model (reach_estimate.py's constants). exp and maxFrames are the Link's longest frame and most frames
// (kSessionExpMax, kSessionCountMax in firmware/link/src/core/Session.hpp); throughput, noise and exp are the OV5640
// defaults a rig's camera profile replaces (tp, noise, exp, bin). ext: V-band extinction (mag per airmass) of the Moon
// model, Krisciunas & Schaefer's Mauna Kea value (a hazier site scatters more moonlight).
export const K = {
  clearCm2: 42, d0: 76, throughput: 0.25, f0: 1e6, noise: 13, exp: 26, maxFrames: 999, minAlt: 30, sunAlt: -18,
  stepMin: 10, coreGain: 2.5, coreMag: 12, oclMag: 11, ext: 0.172,
};
// Camera profiles, one row per camera (add a camera here, nothing else): the lens in front of it (afocal, behind the
// eyepiece: focal length and entrance pupil), pixel size and count, read noise (e- per pixel per frame), the share of
// the light that reaches the sensor (tp: optics x QE x colour filter, an estimate until the sky calibration), bits
// per pixel, longest frame (s) and the binning the Link shoots with. ov5640 = reach_estimate.py's constants.
export const CAMERAS = {
  ov5640: { camFl: 3.6, pupil: 1.4, pixUm: 1.4, w: 2556, h: 1920, noise: K.noise, tp: K.throughput, bits: 8, exp: K.exp, bin: 2 },
};
export const CAM_KEYS = Object.keys(CAMERAS.ov5640);
// The user's rig: the 76/700 kit, its eyepieces (focal length, apparent field) and the OV5640 camera module
// (reach_estimate.py's D, TEL_FL, ... SKY). Barlows: the extra ones; "none" is always in the table.
export const DEFAULTS = {
  d: 76, fl: 700, eyepieces: [{ f: 25, afov: 50 }, { f: 12.5, afov: 50 }, { f: 8, afov: 50 }], barlows: [2, 3, 0.5],
  cam: "ov5640", ...CAMERAS.ov5640, sky: 20.5,
};
// Site sky presets: Bortle class 1-9 -> SQM (mag/arcsec2), the middle of each class's range in the usual
// Bortle-to-SQM tables (approximate: the Bortle scale is judged by eye, SQM is measured).
export const BORTLE = [21.9, 21.7, 21.5, 21.1, 20.5, 19.8, 18.9, 18.3, 17.5];
// Group index of an object (reach_estimate.py's GROUPS, same order): galaxies, nebulae, globulars, open clusters.
export const GAL = 0, NEB = 1, GLOB = 2, OCL = 3;
export const SNR = [5, 10, 20]; // faint, clear, good

const RAD = Math.PI / 180, DEG = 180 / Math.PI;
const pmod = (x, m) => { const r = x % m; return r < 0 ? r + m : r; }; // Python's float %

// A ngc.json row (tools/make_pages_ngc.py) as reach_estimate.py's load() object.
export const obj = (r) => ({ name: r[0], m: r[1], common: r[2], group: r[3], ra: r[4], dec: r[5], a: r[6], mag: r[7], sb: r[8] });

// The clear aperture: the kit's 42 cm2, scaled with the aperture (the same central obstruction share).
const clear = (p) => { const t = p.d / K.d0; return K.clearCm2 * (t * t); };

// Optics of eyepiece e (mm) x Barlow bl with the eyepiece's apparent field afov (deg; p.afov when not given).
export function optics(p, e, bl, afov) {
  const mag = p.fl * bl / e;
  const scale = 206.265 * p.pixUm / (mag * p.camFl);
  const circle = (afov ?? p.afov) / mag * 60;
  const q = p.pupil / (p.d / mag);
  return { e, b: bl, mag, light: Math.min(1, q * q), scale, fw: Math.min(p.w * scale / 60, circle), fh: Math.min(p.h * scale / 60, circle) };
}

// The rig's longest frame (s): its camera's, else the OV5640's.
export const expOf = (p) => p.exp ?? K.exp;

// SNR of one frame of exp s per binned pixel on surface brightness sb (mag/arcsec2); moon multiplies the sky's light
// (moonFactor, 1 = no Moon). The sky's own shot noise is counted: removing the glow afterwards leaves its noise.
export function snr1(p, o, sb, exp, moon = 1) {
  const k = K.f0 * clear(p) * (p.tp ?? K.throughput) * o.light * (o.scale * o.scale);
  const r = k * 10 ** (-0.4 * sb), rs = k * 10 ** (-0.4 * p.sky) * moon, n = p.noise ?? K.noise;
  return r * exp * (p.bin ?? 2) / Math.sqrt((r + rs) * exp + n * n);
}

// Frames of the rig's longest exposure for an SNR per binned pixel on surface brightness sb (mag/arcsec2).
export function frames(p, o, sb, snr) {
  const x = snr / snr1(p, o, sb, expOf(p));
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
    const need = n * expOf(p) / 60, tn = tonight[k], by = best[k];
    const t = tn >= need && tn > 0, yr = by >= need && by > 0;
    cnt[ob.group][0] += t; cnt[ob.group][1] += yr;
    if (ob.m) { mes[0] += t; mes[1] += yr; }
  }
  return { cnt, mes };
}

// The Moon, low precision (Astronomical Almanac, about 0.3 deg; geocentric: the parallax of up to 1 deg does not
// matter to the sky's brightness): [ra, dec] of date in degrees. jd is UT.
export function moonRadec(jd) {
  const n = jd - 2451545.0, T = n / 36525, s = (a, b) => Math.sin(pmod(a + b * T, 360) * RAD);
  const lam = (218.32 + 481267.881 * T + 6.29 * s(135.0, 477198.87) - 1.27 * s(259.3, -413335.36) +
    0.66 * s(235.7, 890534.22) + 0.21 * s(269.9, 954397.74) - 0.19 * s(357.5, 35999.05) -
    0.11 * s(186.5, 966404.03)) * RAD;
  const bet = (5.13 * s(93.3, 483202.02) + 0.28 * s(228.2, 960400.89) - 0.28 * s(318.3, 6003.15) -
    0.17 * s(217.6, -407332.21)) * RAD;
  const eps = (23.439 - 4e-7 * n) * RAD;
  return [pmod(Math.atan2(Math.sin(lam) * Math.cos(eps) - Math.tan(bet) * Math.sin(eps), Math.cos(lam)) * DEG, 360),
    Math.asin(Math.sin(bet) * Math.cos(eps) + Math.cos(bet) * Math.sin(eps) * Math.sin(lam)) * DEG];
}

// Moonlight, Krisciunas & Schaefer 1991 (PASP 103, 1033; V band): the factor by which the Moon multiplies the light
// of a sky of sky mag/arcsec2 toward a target at altitude alt (deg), with the Moon at moonAlt, phase angle phase (deg,
// 0 = full, 180 = new) and sep deg from the target. 1 when the Moon or the target is below the horizon.
export function moonFactor(sky, moonAlt, phase, sep, alt) {
  // shortcut: a Moon just below the horizon adds nothing (no twilight glow); upgrade if bench SQM readings show it.
  if (moonAlt <= 0 || alt <= 0) return 1;
  const X = (a) => { const c = Math.cos(a * RAD); return 1 / Math.sqrt(1 - 0.96 * c * c); }; // airmass (eq. 3)
  const a2 = phase * phase, c = Math.cos(sep * RAD);
  const istar = 10 ** (-0.4 * (3.84 + 0.026 * Math.abs(phase) + 4e-9 * a2 * a2)); // eqs. 8-9
  // scattering (eq. 21; under 10 deg the paper's 6.2e7 / sep^2, held at 1 deg inside the Moon's own disc)
  const sm = Math.max(sep, 1), f = 10 ** 5.36 * (1.06 + c * c) + (sep < 10 ? 6.2e7 / (sm * sm) : 10 ** (6.15 - sep / 40));
  const bm = f * istar * 10 ** (-0.4 * K.ext * X(moonAlt)) * (1 - 10 ** (-0.4 * K.ext * X(alt))); // nanolamberts
  return 1 + bm / (34.08 * Math.exp(20.7233 - 0.92104 * sky)); // the dark sky in nanolamberts (Garstang eq. 19)
}

// The sky toward (ra, dec) from (lat, lon) at jd (UT): altitudes of the target, the Moon and the Sun (deg), the
// Moon's phase angle, its lit share and its distance from the target, and its factor on the sky's light.
export function skyAt(sky, ra, dec, lat, lon, jd) {
  const lst = pmod(280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon, 360) * RAD, phi = lat * RAD;
  const alt = (r, d) => Math.asin(Math.sin(phi) * Math.sin(d * RAD) + Math.cos(phi) * Math.cos(d * RAD) * Math.cos(lst - r * RAD)) * DEG;
  const sep = (r1, d1, r2, d2) => Math.acos(Math.max(-1, Math.min(1, Math.sin(d1 * RAD) * Math.sin(d2 * RAD) +
    Math.cos(d1 * RAD) * Math.cos(d2 * RAD) * Math.cos((r1 - r2) * RAD)))) * DEG;
  const [mr, md] = moonRadec(jd), [sr, sd] = sunRadec(jd);
  const a = alt(ra, dec), ma = alt(mr, md), phase = 180 - sep(sr, sd, mr, md), ms = sep(ra, dec, mr, md);
  return { alt: a, moonAlt: ma, sunAlt: alt(sr, sd), phase, illum: (1 + Math.cos(phase * RAD)) / 2, moonSep: ms,
    moon: moonFactor(sky, ma, phase, ms, a) };
}

// ---- Page-only helpers (no Python twin) ----

// "25 12.5 8", "25; 12,5; 8" or "2x 3×" (a comma inside a number is a decimal comma; a trailing x or × is dropped):
// the numbers, [] for an empty field, null unless at most max numbers, each in [lo, hi].
export function parseList(s, lo, hi, max = 8) {
  const v = String(s).split(/[\s;/]+/).map((x) => x.replace(/[x×]$/i, "").replace(/,$/, "")).filter(Boolean)
    .map((x) => Number(x.replace(",", ".")));
  return v.length <= max && v.every((x) => x >= lo && x <= hi) ? v : null;
}

// The table's Barlow column: "none" (1) always first, as on the Link, then each other factor once.
export const barlowSet = (bs) => [1, ...new Set(bs.filter((b) => b !== 1))];

// Every eyepiece x Barlow: { o, eye } (eye = the rig's { f, afov, name } entry).
export const combos = (p) => p.eyepieces.flatMap((eye) => barlowSet(p.barlows).map((b) => ({ o: optics(p, eye.f, b, eye.afov), eye })));

// The camera profile a set of camera numbers is (its CAMERAS id), else "custom".
export const camOf = (v) => Object.keys(CAMERAS).find((id) => CAM_KEYS.every((k) => +v[k] === CAMERAS[id][k])) || "custom";

// A stored rig (localStorage "oafe-calc") in today's form. Before 2026-12-12 the eyepieces were one list of focal
// lengths sharing one apparent field and the Barlow list held 1 for "none": such an eyepiece gets that shared field
// (else 52 deg) marked assumed, and the camera numbers it lacks are the OV5640's.
export function migrate(v) {
  if (!v || typeof v !== "object") return {};
  const out = { ...v };
  if (!Array.isArray(v.eyepieces)) {
    const fs = parseList(v.eyepieces ?? "", 2, 60) || [], af = +v.afov >= 20 && +v.afov <= 120 ? +v.afov : 52;
    out.eyepieces = fs.map((f) => ({ f, afov: af, assumed: true }));
    if (!fs.length) delete out.eyepieces;
  }
  if (typeof v.barlows === "string") out.barlows = (parseList(v.barlows, 0.2, 6) || []).filter((b) => b !== 1);
  for (const k of CAM_KEYS) if (out[k] == null || out[k] === "") out[k] = CAMERAS.ov5640[k];
  if (!out.cam) out.cam = camOf(out);
  delete out.afov;
  return out;
}

// A session of n frames of exp s from t0 (ms, UTC) on object ob ({ra, dec}) at surface brightness sb with optics o: each frame's sky
// (skyAt), its SNR and the SNR the same frame would have without the Moon, and why it is not worth it ("low": the
// target under K.minAlt, "sun": the Sun over K.sunAlt, "moon": the Moon halves what the frame adds or worse);
// stack: the SNR of all frames, kept: of the frames worth it (each adds its SNR squared: a weighted stack, at best).
export function session(p, o, ob, sb, lat, lon, t0, exp, n) {
  const fr = [];
  let all = 0, kept = 0;
  for (let i = 0; i < n; i++) {
    const t = t0 + i * exp * 1000, s = skyAt(p.sky, ob.ra, ob.dec, lat, lon, t / 86400000 + 2440587.5);
    const snr = s.alt > 0 ? snr1(p, o, sb, exp, s.moon) : 0, dark = s.alt > 0 ? snr1(p, o, sb, exp) : 0;
    const why = s.alt < K.minAlt ? "low" : s.sunAlt > K.sunAlt ? "sun" : snr * snr < 0.5 * dark * dark ? "moon" : "";
    fr.push({ t, ...s, snr, dark, why });
    all += snr * snr;
    if (!why) kept += snr * snr;
  }
  return { fr, stack: Math.sqrt(all), kept: Math.sqrt(kept) };
}
