// What the active optics preset can reach (m22, plans/m22-reach-filter/design.md): the object catalog read from
// GET /api/objects?raw=1 (objects.bin v2, untrusted card bytes), the preset as the model's rig, the objects it can
// reach (reach.js: the byte copy of pages/reach.js, the model and its constants K / CAMERAS), the nights they are up in
// the dark, and for each a Frame preset and a ready-made session. Every result is an estimate (± PLAN.label mag).
import { K, CAMERAS, NEB, OCL, optics, frames, snr1, neededFrames, presetSb, darkMinutes, bestNight, skyAt } from "./reach.js";

// The app's own values (the model's stay in reach.js): read noise (e-) per gain, assumed equal until the sky night
// (m21) measures it; ses.js's session time (a frame takes at least frameFloorS, the stack stackS + stackFrameS a frame,
// setupS for the RAW setup, master prep and settle); the shooting cap (s) and the fewest frames; MB per binned RAW
// frame; the estimate's ± mag; the preset pick's tie window (the lower gain within it). reserveMB: room Iris keeps
// besides the frames (the stack's files, ~8.5 MB, and kSessionMarginMB 32: core/Session sessionFitsCard, 507 "space").
// scanChunk: records per piece of the night scan (a few ms on a desktop, under ~50 ms on a phone: STOP stays live).
export const PLAN = {
  noise: { 2: 13, 4: 13 }, frameFloorS: 4.7, stackS: 50, stackFrameS: 5, setupS: 70, capS: 3 * 3600, minFrames: 10,
  mbPerFrame: 2.4, label: 1.5, tie: 0.05, reserveMB: 42, scanChunk: 100,
};

// core/Objects kTypes (the record's type byte, same order; test_app_reach checks it) and the model's group of each
// type (reach_estimate.py GROUPS: 0 galaxies, 1 nebulae, 2 globulars, 3 open clusters; the rest are not modelled).
export const TYPES = ["Other", "*", "**", "*Ass", "OCl", "GCl", "Cl+N", "G", "GPair", "GTrpl", "GGroup", "PN", "HII",
  "DrkN", "EmN", "Neb", "RfN", "SNR", "Nova", "NonEx", "Dup"];
export const GROUP_OF = { G: 0, GPair: 0, GTrpl: 0, GGroup: 0, PN: 1, HII: 1, EmN: 1, Neb: 1, RfN: 1, SNR: 1,
  GCl: 2, OCl: 3, "*Ass": 3, "Cl+N": 3 };
const NO_MAG = 32767, MAX_OBJECTS = 100000, ID_MAX = 23;

// objects.bin (core/Objects.hpp has the layout) -> {ver, objs} | {err: "head" | "version" | "record"}. Every bound is
// checked as core/Objects checkHead and the record walk do; any bad record refuses the whole file. Version 1 has no
// surface brightness: {ver: 1, objs: []} (search only). objs: the model's four groups only (a Dup row is none), each
// {id, names, type, m, ra, dec (deg), mag, maj, min (arcmin), sb (mag/arcsec2), group}; null = none. A missing sb comes from
// the magnitude and the axes, M 42 (Cl+N) stays a nebula and a nebula under K.starSb has no sb (its star's light), as reach_estimate.py
// load() does.
export function parseObjects(buf) {
  if (!(buf instanceof ArrayBuffer) || buf.byteLength < 40) return { err: "head" };
  const u = new Uint8Array(buf), v = new DataView(buf), len = buf.byteLength;
  const txt = (a, b) => String.fromCharCode(...u.subarray(a, b));
  if (txt(0, 8) !== "OACNOBJ1") return { err: "head" };
  const ver = v.getUint32(8, true), count = v.getUint32(12, true), bytes = v.getUint32(16, true);
  if (ver !== 1 && ver !== 2) return { err: "version" };
  const fixed = ver === 1 ? 15 : 19;
  if (count > MAX_OBJECTS || bytes !== len || bytes < 40 + (fixed + 2) * count || bytes > 40 + 255 * count) return { err: "head" };
  if (ver === 1) return { ver, objs: [] };
  const objs = [];
  let at = 40;
  for (let i = 0; i < count; i++) {
    const n = at < len ? u[at] : 0, end = at + n;
    if (n < fixed + 2 || end > len) return { err: "record" };
    const ra = v.getUint32(at + 1, true), dec = v.getInt32(at + 5, true), type = u[at + fixed - 2], m = u[at + fixed - 1];
    const id = at + fixed, idn = u.subarray(id, end).indexOf(0);
    if (ra >= 8640000 || Math.abs(dec) > 3240000 || type >= TYPES.length || m > 110 || idn < 1 || idn > ID_MAX ||
      u.subarray(id + idn + 1, end).indexOf(0) >= 0) return { err: "record" };
    let group = GROUP_OF[TYPES[type]];
    if (group !== undefined) {
      if (m === 42) group = NEB; // Cl+N, but known for its nebula
      const mag = v.getInt16(at + 9, true), maj = v.getUint16(at + 11, true), mn = v.getUint16(at + 13, true);
      const sb = v.getInt16(at + 15, true);
      const o = { id: txt(id, id + idn), names: txt(id + idn + 1, end).split(",").map((s) => s.trim()).filter(Boolean),
        type: TYPES[type], m, ra: ra / 24000, dec: dec / 36000, mag: mag === NO_MAG ? null : mag / 100, maj: maj ? maj / 10 : null,
        min: mn ? mn / 10 : null, sb: sb === NO_MAG ? null : sb / 100, group };
      if (o.sb == null && o.mag != null && o.maj) o.sb = o.mag + 2.5 * Math.log10(Math.PI / 4 * o.maj * (o.min || o.maj) * 3600);
      if (group === NEB && o.type !== "PN" && o.sb != null && o.sb < K.starSb) o.sb = null; // its star's light
      objs.push(o);
    }
    at = end;
  }
  return at === len ? { ver, objs } : { err: "record" };
}

// Preset presetIdx of GET /api/optics as the model's rig p (the OV5640 profile, the telescope, pixel pitch, camera
// lens, the site's sky in SQM) and optics o: afocal through reach.js optics() (an eyepiece's unknown apparent field:
// 50 deg), prime focus from the sensor (all the light, pitch over the focal length). {finder: true} for a finder preset
// (its aperture is not known); null without a telescope, its aperture or that preset.
export function opticsOf(op, presetIdx, sky) {
  const pr = op && op.presets && op.presets[presetIdx];
  if (!pr) return null;
  if (pr.pos === "finder") return { finder: true };
  const b = pr.b < 0 ? 1 : op.barlows[pr.b], eye = pr.e < 0 ? null : op.eyes[pr.e];
  if (!(op.tel > 0 && op.ap > 0 && b > 0) || (pr.e >= 0 && !eye)) return null;
  const p = { ...CAMERAS.ov5640, d: op.ap, fl: op.tel, type: op.type, pixUm: op.pitch, camFl: op.lens, sky };
  if (eye) return { p, o: optics(p, eye[0], b, eye[1] || 50) };
  const scale = 206.265 * p.pixUm / (p.fl * b);
  return { p, o: { e: 0, b, mag: 0, light: 1, scale, fw: p.w * scale / 60, fh: p.h * scale / 60 } };
}

// What the reach model reads of the optics (point.js keys its rig on it): an optics reload with the same values keeps
// the rig and the nights worked out. "" without optics.
export const rigKey = (op, sky) => (op ? JSON.stringify([op.presets[op.active], op.tel, op.ap, op.type, op.pitch, op.lens, op.eyes, op.barlows, sky]) : "");

// Frames of the clear preset (SNR 10, no Moon) per object id; reachable: the model's own rule (at most K.maxFrames).
// One macrotask's wait: the page's events (a STOP tap) run before the next piece of work.
export const tick = () => new Promise((r) => setTimeout(r, 0));

export const matrix = (objs, p, o) => new Map(objs.map((ob) => [ob.id, neededFrames(p, o, ob)]));
export const reachable = (needed) => needed != null && needed <= K.maxFrames;

// darkMinutes on `nights` nights from the UTC date of start (the evening's date of the first night) at site ({lat,
// lonEast}), in pieces of PLAN.scanChunk records with an await (a macrotask) before each so the page and STOP keep
// running. Per object: its minutes up in the dark and the mean Moon factor on it each night, and its best night
// (reach.js bestNight with po = opticsOf's {p, o}; -1 when never up in the dark).
export async function nightScan(objs, site, start, nights, po) {
  const y = start.getUTCFullYear(), m = start.getUTCMonth() + 1, d = start.getUTCDate(), list = [];
  for (let i = 0; i < nights; i++) {
    const nt = { mins: new Int32Array(objs.length), moon: new Float64Array(objs.length) };
    for (let a = 0; a === 0 || a < objs.length; a += PLAN.scanChunk) {
      await tick();
      const part = darkMinutes(objs.slice(a, a + PLAN.scanChunk), site.lat, site.lonEast, y, m, d + i, po.p.sky);
      nt.mins.set(part.mins, a);
      nt.moon.set(part.moon, a);
    }
    list.push(nt);
  }
  const out = [];
  for (let k = 0; k < objs.length; k++) {
    if (k % PLAN.scanChunk === 0) await tick();
    out.push({ mins: list.map((nt) => nt.mins[k]), moon: list.map((nt) => nt.moon[k]), best: bestNight(po.p, po.o, objs[k], k, list) });
  }
  return out;
}

// The Frame preset for ob from pairs ([{exp, gain}], the Frame presets list) under the Moon factor moon: the shortest
// shooting time to SNR 10 (at that exposure with PLAN.noise[gain]), within PLAN.tie of it the lower gain, then the
// shorter time. Equal noise per gain: the longest x2 pair. An open cluster (judged by
// its stars): the shortest x2 pair (else the shortest), PLAN.minFrames frames, so bright stars clip less.
// {exp, gain, n: the frames it needs}, null with no pairs or nothing to judge it by.
export function pickPreset(pairs, p, o, ob, moon = 1) {
  if (!pairs || !pairs.length) return null;
  if (ob.group === OCL) {
    const x2 = pairs.filter((q) => q.gain === 2), q = (x2.length ? x2 : pairs).reduce((a, b) => (b.exp < a.exp ? b : a));
    return { exp: q.exp, gain: q.gain, n: PLAN.minFrames };
  }
  const sb = presetSb(p, o, ob);
  if (sb == null) return null;
  const c = pairs.map((q) => {
    const pq = { ...p, exp: q.exp, noise: PLAN.noise[q.gain] ?? p.noise }, x = 10 / snr1(pq, o, sb, q.exp, moon);
    // ranked by the time to SNR 10 before rounding to whole frames: a bright object still gets the longest frames
    return { exp: q.exp, gain: q.gain, n: frames(pq, o, sb, 10, moon), s: x * x * Math.max(q.exp, PLAN.frameFloorS) };
  });
  const top = Math.min(...c.map((x) => x.s)), near = c.filter((x) => x.s <= top * (1 + PLAN.tie));
  const g = Math.min(...near.map((x) => x.gain));
  const w = near.filter((x) => x.gain === g).reduce((a, b) => (b.s < a.s || (b.s === a.s && b.exp > a.exp) ? b : a));
  return { exp: w.exp, gain: w.gain, n: w.n };
}

// Hour angle (deg, -180..180, + = west of the meridian) of right ascension ra from east longitude lon at ms (UTC).
const hourAngle = (ra, lon, ms) =>
  ((280.46061837 + 360.98564736629 * (ms / 86400000 + 2440587.5 - 2451545.0) + lon - ra) % 360 + 540) % 360 - 180;

// Why a run of shootS s on ob may not go as planned from now ({lat, lonEast, t: ms UTC}). It starts now when ob is up in
// the dark (over K.minAlt, the Sun under K.sunAlt), else at the first K.stepMin step within a day when it is. "flip":
// it crosses the meridian inside the run (Motus's RA limits are not modelled); "long": the run outlasts its time up
// in the dark from the start; "gone": now's night ends before it is up in the dark again; null: none of them, or not
// up in the dark within a day.
function hintOf(ob, shootS, now) {
  const step = K.stepMin * 60000, run = shootS * 1000;
  const sky = (ms) => skyAt(20, ob.ra, ob.dec, now.lat, now.lonEast, ms / 86400000 + 2440587.5);
  const up = (ms) => { const s = sky(ms); return s.alt >= K.minAlt && s.sunAlt <= K.sunAlt; };
  let t0 = now.t;
  for (let i = 0, dark = false; ; i++, t0 += step) {
    const s = sky(t0);
    if (s.sunAlt <= K.sunAlt) dark = true;
    else if (dark) return "gone"; // the night ran out before it was up again (after midnight: it has set)
    if (s.alt >= K.minAlt && s.sunAlt <= K.sunAlt) break;
    if (i >= 24 * 60 / K.stepMin) return null;
  }
  const ha = hourAngle(ob.ra, now.lonEast, t0);
  if (ha < 0 && ha + shootS / 3600 * 15.041 >= 0) return "flip";
  let t = t0 + step;
  while (t - t0 < run && up(t)) t += step;
  return t - t0 < run ? "long" : null;
}

// The ready-made session for ob with pick (pickPreset): frames = what it needs, at least PLAN.minFrames, at most the
// PLAN.capS cap at that exposure and Iris's K.maxFrames; times as ses.js counts them; capped: it needed more, with
// the SNR it reaches (10·√(frames/n)). hint (hintOf) needs now ({lat, lonEast, t}); null without it.
export function planOf(ob, pick, now) {
  const fs = Math.max(pick.exp, PLAN.frameFloorS), cap = Math.min(K.maxFrames, Math.floor(PLAN.capS / fs));
  const n = Math.max(PLAN.minFrames, Math.min(pick.n, cap)), shootS = n * fs;
  return { exp: pick.exp, gain: pick.gain, frames: n, shootS, totalS: shootS + n * PLAN.stackFrameS + PLAN.stackS + PLAN.setupS,
    mb: n * PLAN.mbPerFrame, capped: pick.n > cap, snr: 10 * Math.sqrt(n / pick.n), hint: now ? hintOf(ob, shootS, now) : null };
}

// The plan's frames shortened to the card's free space (GET /api/sd freeMB), keeping the room Iris wants besides
// them (PLAN.reserveMB); 0 frames: no room at all.
// Whether {exp, gain} has a master dark by the Frame presets' marks (pairs from pairsOf, have the "1"/"0" string of
// GET /api/cam/darks chk.have): true, false, null (not known: the marks are not for this list).
export function haveOf(pairs, have, exp, gain) {
  const i = pairs.findIndex((p) => p.exp === exp && p.gain === gain);
  return (have || "").length === pairs.length && i >= 0 ? have[i] === "1" : null;
}

export function fitsCard(plan, freeMB) {
  const fit = Math.max(0, Math.floor((freeMB - PLAN.reserveMB) / PLAN.mbPerFrame));
  return { frames: Math.min(plan.frames, fit), shortened: fit < plan.frames };
}

// The Frame presets text ("10x2,10x4,...", GET /api/cam/darks pairs) as [{exp, gain}]; a malformed pair is skipped.
export const pairsOf = (s) => (s || "").split(",").map((p) => p.trim().match(/^(\d+(?:\.\d+)?)x(\d+)$/)).filter(Boolean).map((m) => ({ exp: +m[1], gain: +m[2] }));
// An object's id as the page keys targets (point.js pick, the session target): "NGC 7000" -> "NGC7000", "M42".
export const idKey = (s) => String(s).toUpperCase().replace(/[^A-Z0-9-]/g, "").slice(0, 16);
// The table by idKey of its id and of its Messier number ("M42" and "NGC1976" find the same record).
export function byKey(objs) {
  const k = new Map();
  for (const ob of objs) {
    k.set(idKey(ob.id), ob);
    if (ob.m) k.set("M" + ob.m, ob);
  }
  return k;
}
// The lists' order over rows {ob, plan}: plans that fit first (no hint, not capped), by shooting time, the brighter first.
export const byFit = (a, b) => (!!(a.plan.hint || a.plan.capped) - !!(b.plan.hint || b.plan.capped)) ||
  a.plan.shootS - b.plan.shootS || (a.ob.mag ?? 99) - (b.ob.mag ?? 99);
