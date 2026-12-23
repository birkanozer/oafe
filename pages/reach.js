// The reach model of firmware/iris/tools/reach_estimate.py (the reference; its docstring explains it) for the Pages
// calculator: which objects an eyepiece x Barlow can show from a site, the frames each needs, and the Moon's light.
// Change both together: tools/tests/test_pages_reach.py runs both on the same inputs. Every constant is an assumption
// until a plate-solved sky session measures the zero point and e-/ADU. The page-only helpers at the end (lists, the
// eyepiece x Barlow table, the stored rig, the best night, the months of the year, the session planner) have no Python
// twin; the same test runs them.

// Fixed by the model (reach_estimate.py's constants). exp and maxFrames are Iris's longest frame and most frames
// (kSessionExpMax, kSessionCountMax in firmware/iris/src/core/Session.hpp); throughput, noise and exp are the OV5640
// defaults a rig's camera profile replaces (tp, noise, exp, bin). ext: V-band extinction (mag per airmass) of the Moon
// model, Krisciunas & Schaefer's Mauna Kea value (a hazier site scatters more moonlight).
export const K = {
  clearCm2: 42, d0: 76, throughput: 0.25, f0: 1e6, noise: 13, exp: 26, maxFrames: 999, minAlt: 30, sunAlt: -18,
  stepMin: 10, coreGain: 2.5, coreMag: 12, oclMag: 11, starSb: 16, ext: 0.172,
};
// Camera profiles, one row per camera (add a camera here, nothing else): the lens in front of it (afocal, behind the
// eyepiece: focal length and entrance pupil), pixel size and count, read noise (e- per pixel per frame), the share of
// the light that reaches the sensor (tp: optics x QE x colour filter, an estimate until the sky calibration), bits
// per pixel, longest frame (s) and the binning Iris shoots with. ov5640 = reach_estimate.py's constants.
export const CAMERAS = {
  ov5640: { camFl: 3.6, pupil: 1.4, pixUm: 1.4, w: 2556, h: 1920, noise: K.noise, tp: K.throughput, bits: 8, exp: K.exp, bin: 2 },
};
export const CAM_KEYS = Object.keys(CAMERAS.ov5640);
// The user's rig: the 76/700 kit, its eyepieces (focal length, apparent field) and the OV5640 camera module
// (reach_estimate.py's D, TEL_FL, ... SKY). Barlows: the extra ones; "none" is always in the table.
export const TYPES = ["mirror", "refractor", "catadioptric"]; // the telescope's kind (Iris's "type"); only a refractor counts differently
export const DEFAULTS = {
  d: 76, fl: 700, type: "mirror", eyepieces: [{ f: 25, afov: 50 }, { f: 12.5, afov: 50 }, { f: 8, afov: 50 }], barlows: [2, 3, 0.5],
  cam: "ov5640", ...CAMERAS.ov5640, sky: 20.5,
};
// Site sky presets: Bortle class 1-9 -> SQM (mag/arcsec2), the middle of each class's range in the usual
// Bortle-to-SQM tables (approximate: the Bortle scale is judged by eye, SQM is measured).
export const BORTLE = [21.9, 21.7, 21.5, 21.1, 20.5, 19.8, 18.9, 18.3, 17.5];
// A measured sky from Iris page's link ("?sky=20.4", mag/arcsec2; "&floor=1": a lower bound, "at least this
// dark"): {sky, floor} for a plain number inside the sky field's range (rig.js, 16 to 22.5), else null. A lower bound
// over 22.5 fills 22.5 (still true: at least that dark); any other out-of-range value (a city centre under 16) is ignored.
export function skyOfQuery(search) {
  const q = new URLSearchParams(search), v = q.get("sky"), floor = q.get("floor") === "1";
  if (v === null || !/^\d{2}(\.\d{1,3})?$/.test(v) || +v < 16 || (+v > 22.5 && !floor)) return null;
  return { sky: Math.min(+v, 22.5), floor };
}
// Group index of an object (reach_estimate.py's GROUPS, same order): galaxies, nebulae, globulars, open clusters.
export const GAL = 0;
export const NEB = 1;
export const GLOB = 2;
export const OCL = 3;
export const SNR = [5, 10, 20]; // faint, clear, good

const RAD = Math.PI / 180, DEG = 180 / Math.PI;
const pmod = (x, m) => { const r = x % m; return r < 0 ? r + m : r; }; // Python's float %

// A ngc.json row (tools/make_pages_ngc.py) as reach_estimate.py's load() object.
export const obj = (r) => ({ name: r[0], m: r[1], common: r[2], group: r[3], ra: r[4], dec: r[5], a: r[6], mag: r[7], sb: r[8] });

// The clear aperture: the kit's 42 cm2, scaled with the aperture (the same central obstruction share); a refractor
// (p.type) has none, its full area. A catadioptric's larger central obstruction is ignored (counted as a mirror).
const clear = (p) => {
  const t = p.d / K.d0;
  return p.type === "refractor" ? Math.PI / 4 * (K.d0 / 10) ** 2 * (t * t) : K.clearCm2 * (t * t);
};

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

// Frames of the rig's longest exposure for an SNR per binned pixel on surface brightness sb (mag/arcsec2) under the
// Moon factor moon (1 = no Moon).
export function frames(p, o, sb, snr, moon = 1) {
  const x = snr / snr1(p, o, sb, expOf(p), moon);
  return Math.ceil(x * x);
}

// The surface brightness the presets use (the core's for a galaxy whose disc is out of reach), or null when the object
// is judged by its stars or has none.
export function presetSb(p, o, ob) {
  if (ob.group === OCL || ob.sb == null) return null;
  if (ob.group === GAL && ob.mag != null && ob.mag <= K.coreMag && frames(p, o, ob.sb, 10) > K.maxFrames) return ob.sb - K.coreGain;
  return ob.sb;
}

// Frames of the clear preset under the Moon factor moon, or null (reach_estimate.py's needed_frames). Disc or core is
// chosen without the Moon (the object's own); the Moon only adds frames. An open cluster's stars ignore it.
export function neededFrames(p, o, ob, moon = 1) {
  if (ob.group === OCL) return ob.mag != null && ob.mag <= K.oclMag ? 1 : null;
  const sb = presetSb(p, o, ob);
  return sb == null ? null : frames(p, o, sb, 10, moon);
}

// Whether object k (ob, n0 = its neededFrames without the Moon) fits night (darkMinutes): the clear preset's frames,
// under the night's mean Moon factor on it, fit the minutes it is up in the dark (reach_estimate.py's fits).
export function fits(p, o, ob, n0, night, k) {
  const tn = night.mins[k];
  if (n0 == null || n0 > K.maxFrames || tn <= 0 || tn < n0 * expOf(p) / 60) return false; // the Moon only adds frames
  const n = night.moon[k] === 1 ? n0 : neededFrames(p, o, ob, night.moon[k]);
  return n <= K.maxFrames && tn >= n * expOf(p) / 60;
}

export function sunRadec(jd) {
  const n = jd - 2451545.0;
  const L = pmod(280.460 + 0.9856474 * n, 360) * RAD, g = pmod(357.528 + 0.9856003 * n, 360) * RAD;
  const lam = L + 1.915 * RAD * Math.sin(g) + 0.020 * RAD * Math.sin(2 * g);
  const eps = (23.439 - 4e-7 * n) * RAD;
  return [pmod(Math.atan2(Math.cos(eps) * Math.sin(lam), Math.cos(lam)) * DEG, 360), Math.asin(Math.sin(eps) * Math.sin(lam)) * DEG];
}

// Distance between two sky positions (deg).
const sepDeg = (r1, d1, r2, d2) => Math.acos(Math.max(-1, Math.min(1, Math.sin(d1 * RAD) * Math.sin(d2 * RAD) +
  Math.cos(d1 * RAD) * Math.cos(d2 * RAD) * Math.cos((r1 - r2) * RAD)))) * DEG;

// The night's start (jd, UT): local noon from lon on the UTC date y-m-d (m 1..12; a day past the month's end rolls over).
const noonJd = (lon, y, m, d) => (Date.UTC(y, m - 1, d, 12) * 1000 - Math.round(lon / 15 * 3600e6)) / 1e6 / 86400 + 2440587.5;

// One step of a night at jd from latitude sines sp, cp and lon: the local sidereal time (rad), the sine of the Sun's
// altitude, the Moon's position and altitude (deg) and its phase angle (deg, 0 = full).
function stepSky(jd, sp, cp, lon) {
  const lst = pmod(280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon, 360) * RAD;
  const s = sunRadec(jd), sra = s[0] * RAD, sdec = s[1] * RAD, [mr, md] = moonRadec(jd);
  return { lst, sun: sp * Math.sin(sdec) + cp * Math.cos(sdec) * Math.cos(lst - sra), mr, md,
    moonAlt: Math.asin(sp * Math.sin(md * RAD) + cp * Math.cos(md * RAD) * Math.cos(lst - mr * RAD)) * DEG,
    phase: 180 - sepDeg(s[0], s[1], mr, md) };
}

// Minutes each object spends above K.minAlt while the Sun is below K.sunAlt, local noon (from lon) to noon after the
// UTC date y-m-d, and the mean Moon factor on it over those minutes (moonFactor on a sky of sky mag/arcsec2; exactly 1
// with the Moon down or the object never up). Also the night's dark minutes.
export function darkMinutes(objs, lat, lon, y, m, d, sky) {
  const jd0 = noonJd(lon, y, m, d);
  const phi = lat * RAD, sp = Math.sin(phi), cp = Math.cos(phi);
  const n = objs.length, ra = new Float64Array(n), a = new Float64Array(n), b = new Float64Array(n);
  const sd = new Float64Array(n), cd = new Float64Array(n);
  for (let k = 0; k < n; k++) {
    ra[k] = objs[k].ra * RAD;
    sd[k] = Math.sin(objs[k].dec * RAD);
    cd[k] = Math.cos(objs[k].dec * RAD);
    a[k] = sp * sd[k];
    b[k] = cp * cd[k];
  }
  const lim = Math.sin(K.minAlt * RAD), sunLim = Math.sin(K.sunAlt * RAD);
  const mins = new Int32Array(n), moon = new Float64Array(n);
  let dark = 0;
  for (let i = 0; i < 24 * 60; i += K.stepMin) {
    const q = stepSky(jd0 + i / 1440, sp, cp, lon), lst = q.lst;
    if (q.sun > sunLim) continue;
    dark += K.stepMin;
    const pre = moonPre(sky, q.moonAlt, q.phase), smd = Math.sin(q.md * RAD), cmd = Math.cos(q.md * RAD), mra = q.mr * RAD;
    for (let k = 0; k < n; k++) {
      const h = a[k] + b[k] * Math.cos(lst - ra[k]);
      if (h < lim) continue;
      mins[k] += K.stepMin;
      moon[k] += pre ? moonOn(pre, Math.acos(Math.max(-1, Math.min(1, sd[k] * smd + cd[k] * cmd * Math.cos(ra[k] - mra)))) * DEG, Math.asin(h) * DEG) : 1;
    }
  }
  for (let k = 0; k < n; k++) moon[k] = mins[k] ? moon[k] / (mins[k] / K.stepMin) : 1;
  return { mins, dark, moon };
}

// The Moon over the same night (no objects): dark minutes (as darkMinutes), the dark minutes with the Moon below the
// horizon and its lit share at the darkest step.
export function moonNight(lat, lon, y, m, d) {
  const jd0 = noonJd(lon, y, m, d), sp = Math.sin(lat * RAD), cp = Math.cos(lat * RAD), sunLim = Math.sin(K.sunAlt * RAD);
  let dark = 0, moonless = 0, low = 2, illum = 0;
  for (let i = 0; i < 24 * 60; i += K.stepMin) {
    const q = stepSky(jd0 + i / 1440, sp, cp, lon);
    if (q.sun < low) { low = q.sun; illum = (1 + Math.cos(q.phase * RAD)) / 2; }
    if (q.sun > sunLim) continue;
    dark += K.stepMin;
    if (q.moonAlt <= 0) moonless += K.stepMin;
  }
  return { dark, moonless, illum };
}

// Reachable objects with optics o on the night tonight and on at least one of the nights year (darkMinutes each, one
// a week from the date, as reach_estimate.py): per group [tonight, year], the Messier ones [tonight, year] and the
// count on each night of year.
export function count(p, o, objs, tonight, year) {
  const cnt = [[0, 0], [0, 0], [0, 0], [0, 0]], mes = [0, 0], nights = new Int32Array(year.length);
  for (let k = 0; k < objs.length; k++) {
    const ob = objs[k], n0 = neededFrames(p, o, ob);
    if (n0 == null || n0 > K.maxFrames) continue;
    const t = fits(p, o, ob, n0, tonight, k);
    let yr = false;
    for (let i = 0; i < year.length; i++) if (fits(p, o, ob, n0, year[i], k)) { yr = true; nights[i]++; }
    cnt[ob.group][0] += t; cnt[ob.group][1] += yr;
    if (ob.m) { mes[0] += t; mes[1] += yr; }
  }
  return { cnt, mes, nights };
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
export const moonFactor = (sky, moonAlt, phase, sep, alt) => moonOn(moonPre(sky, moonAlt, phase), sep, alt);

const airmass = (a) => { const c = Math.cos(a * RAD); return 1 / Math.sqrt(1 - 0.96 * c * c); }; // K&S eq. 3

// moonFactor's terms that depend only on the Moon and the sky (one per step of a night): the Moon's light after its
// extinction (eqs. 8-9) and the dark sky in nanolamberts (Garstang eq. 19); null with the Moon down.
export function moonPre(sky, moonAlt, phase) {
  // shortcut: a Moon just below the horizon adds nothing (no twilight glow); upgrade if bench SQM readings show it.
  if (moonAlt <= 0) return null;
  const a2 = phase * phase;
  return { lm: 10 ** (-0.4 * (3.84 + 0.026 * Math.abs(phase) + 4e-9 * a2 * a2)) * 10 ** (-0.4 * K.ext * airmass(moonAlt)),
    dark: 34.08 * Math.exp(20.7233 - 0.92104 * sky) };
}

// moonFactor toward a target sep deg from the Moon at altitude alt, from moonPre's terms q (null: 1).
export function moonOn(q, sep, alt) {
  if (!q || alt <= 0) return 1;
  // scattering (eq. 21; under 10 deg the paper's 6.2e7 / sep^2, held at 1 deg inside the Moon's own disc)
  const c = Math.cos(sep * RAD), sm = Math.max(sep, 1);
  const f = 10 ** 5.36 * (1.06 + c * c) + (sep < 10 ? 6.2e7 / (sm * sm) : 10 ** (6.15 - sep / 40));
  return 1 + f * q.lm * (1 - 10 ** (-0.4 * K.ext * airmass(alt))) / q.dark; // the Moon's sky brightness, nanolamberts
}

// The sky toward (ra, dec) from (lat, lon) at jd (UT): altitudes of the target, the Moon and the Sun (deg), the
// Moon's phase angle, its lit share and its distance from the target, and its factor on the sky's light.
export function skyAt(sky, ra, dec, lat, lon, jd) {
  const lst = pmod(280.46061837 + 360.98564736629 * (jd - 2451545.0) + lon, 360) * RAD, phi = lat * RAD;
  const alt = (r, d) => Math.asin(Math.sin(phi) * Math.sin(d * RAD) + Math.cos(phi) * Math.cos(d * RAD) * Math.cos(lst - r * RAD)) * DEG;
  const sep = sepDeg, [mr, md] = moonRadec(jd), [sr, sd] = sunRadec(jd);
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

// The table's Barlow column: "none" (1) always first, as on Iris, then each other factor once.
export const barlowSet = (bs) => [1, ...new Set(bs.filter((b) => b !== 1))];

// Every eyepiece x Barlow: { o, eye } (eye = the rig's { f, afov, name } entry).
export const combos = (p) => p.eyepieces.flatMap((eye) => barlowSet(p.barlows).map((b) => ({ o: optics(p, eye.f, b, eye.afov), eye })));

// The camera profile a set of camera numbers is (its CAMERAS id), else "custom".
export const camOf = (v) => Object.keys(CAMERAS).find((id) => CAM_KEYS.every((k) => +v[k] === CAMERAS[id][k])) || "custom";

// A stored rig (localStorage "oac-calc") in today's form. Before 2026-12-12 the eyepieces were one list of focal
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

// The night of year (index; darkMinutes nights) when object k has the most time to spare for the clear preset under
// that night's Moon (the most time up in the dark when it never fits a session), -1 when it is never up in the dark.
export function bestNight(p, o, ob, k, year) {
  const n0 = neededFrames(p, o, ob), fit = n0 != null && n0 <= K.maxFrames;
  let best = -1, top = -Infinity;
  year.forEach((nt, i) => {
    const tn = nt.mins[k], s = fit ? tn - neededFrames(p, o, ob, nt.moon[k]) * expOf(p) / 60 : tn;
    if (tn > 0 && s > top) { top = s; best = i; }
  });
  return best;
}

// Calendar months from the date y-m-d over the daily moonNight list days (day i = y-m-d + i) and the scanned nights'
// counts (count's nights, night j = day 7j): per month its first day (UTC ms), the day with the most dark hours
// without the Moon (best, its moonNight) and the most objects on one of its scanned nights (null: none scanned).
export function months(y, m, d, days, nights) {
  const out = [];
  days.forEach((n, i) => {
    const t = Date.UTC(y, m - 1, d + i), dt = new Date(t);
    let mo = out[out.length - 1];
    if (!mo || mo.m !== dt.getUTCMonth()) out.push(mo = { m: dt.getUTCMonth(), t, best: i, night: n, objs: null });
    if (n.moonless > mo.night.moonless) { mo.best = i; mo.night = n; }
    if (i % 7 === 0 && i / 7 < nights.length) mo.objs = Math.max(mo.objs ?? 0, nights[i / 7]);
  });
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
