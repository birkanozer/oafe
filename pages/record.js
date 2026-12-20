// The measurement record of one image (m17): its rig, conditions, settings and measures as one small JSON object, the
// matching rules between two records and the view 3 normalisation. Pure: runs in a page and in node. The record keeps
// no site value, no pointing and no time: it is built only from the keys listed here, never from "every card".
import { HIDDEN_KEYS } from "./labels.js";
import { CAMERAS, optics } from "./reach.js";

export const METH = "oafe-measure 1";
const CLASSES = ["stars", "dso", "planet", "moon"];
// record rig key, FITS card, number or text
const RIG = [["aperture", "APTDIA", 1], ["telFocal", "TELFOCAL", 1], ["eyepFl", "EYEPFL", 1], ["barlow", "BARLOW", 1],
  ["camLens", "CAMLENS", 1], ["camPos", "CAMPOS", 0], ["camera", "INSTRUME", 0], ["scale", "PIXSCALE", 1]];
const MUST_EQUAL = ["aperture", "telFocal", "eyepFl", "barlow", "camLens", "camPos", "camera"];
// A value that names the site (a free-text card such as OBJECT) is dropped whole.
const SITE = new RegExp([...HIDDEN_KEYS, "GPS"].join("|"), "i");

const fin = (v) => (typeof v === "number" && Number.isFinite(v) ? v : null);
const num = (v) => (v === "" || v == null || typeof v === "boolean" ? null : fin(+v));
const PLANET = /^(mercury|venus|mars|jupiter|saturn|uranus|neptune|pluto)$/i;
// No target: a star field; planets and the Moon by name (English, the names the Link's target list uses); anything
// else deep sky. shortcut: no object table, so a bright star named as a target counts as deep sky; the page's select fixes it.
export function targetClass(name) {
  const n = String(name ?? "").trim();
  return !n ? "stars" : PLANET.test(n) ? "planet" : /^(the )?moon$/i.test(n) ? "moon" : "dso";
}

// The card rows (fits.js cards or exif.js fields) read by key; for a JPEG the EXIF tags stand in for the FITS keys the
// Link also writes (as labels.js does).
function reader(rows, jpeg) {
  const find = (k) => {
    const r = rows.find((x) => x.key.toUpperCase() === k.toUpperCase());
    return r && !SITE.test(String(r.value)) ? r.value : undefined;
  };
  return (k) => {
    const v = find(k);
    if (v !== undefined || !jpeg) return v;
    if (k === "GAIN") return num(find("ISOSpeedRatings")) / 100 || undefined;
    if (k === "OBJECT" && String(find("Software") ?? "").startsWith("OAFE Link")) {
      const d = String(find("ImageDescription") ?? "").split(",")[0];
      return d && d !== "no target" ? d : undefined;
    }
    return find({ EXPTIME: "ExposureTime", "DATE-OBS": "DateTimeOriginal" }[k] ?? "");
  };
}

// rows: the file's cards or fields; meas: measure()'s result, or null (a JPEG, or no measure); typed: { aperture,
// telFocal, ..., lat, cls } from the rig form, used only where the file has no card; fileKind "fits" | "jpeg".
export function recordOf(rows, meas, typed = {}, fileKind = "fits") {
  const jpeg = fileKind === "jpeg", get = reader(rows, jpeg), typedKeys = [];
  const rig = {};
  for (const [key, card, isNum] of RIG) {
    let v = get(card);
    v = isNum ? num(v) : v == null || v === "" || typeof v === "boolean" ? null : String(v).slice(0, 40);
    if (v == null && typed[key] != null && typed[key] !== "") {
      v = isNum ? num(typed[key]) : String(typed[key]).slice(0, 40);
      if (v != null) typedKeys.push(key);
    }
    rig[key] = v;
  }
  rig.barlow ??= 1; // no Barlow card or an empty form field: none, as the Link writes it (BARLOW = 1)
  const object = get("OBJECT") ? String(get("OBJECT")) : "";
  const exp = num(get("EXPTIME")), gain = num(get("GAIN")), n = num(get("STACKCNT")) || 1;
  const date = /(\d{4})\D(\d\d)\D(\d\d)/.exec(String(get("DATE-OBS") ?? ""));
  const temp = /^t(-?\d+)$/.exec(String(get("OAFETEMP") ?? ""));
  const flags = String(get("SKYFLAG") ?? "").split(",").map((s) => s.trim()).filter(Boolean);
  const alt = num(get("SKYALT")) ?? num(get("SKYALTB")); // read raw here, kept only as its 10 degree band
  const lat = num(typed.lat);
  const sky = get("SKYMETH") === "oafe-sky 1" && num(get("SKYZP")) != null; // a magnitude only with the Link's zero point
  const m = jpeg ? null : meas;
  const d = date ? date.slice(1).join("-") : null;
  if (lat != null) typedKeys.push("lat");
  return {
    meth: METH,
    benchver: get("BENCHVER") ? String(get("BENCHVER")).slice(0, 40) : null, // a sky test's method version (m21), else null
    label: [object, d].filter(Boolean).join(" "),
    kind: jpeg ? "jpeg" : n > 1 ? "stack" : "frame",
    cls: CLASSES.includes(typed.cls) ? typed.cls : targetClass(object),
    rig,
    cond: {
      sqm: num(get("SKYMAG")), sqmFlags: flags, temp: temp ? +temp[1] : null,
      latBand: lat != null && Math.abs(lat) <= 90 ? Math.round(lat / 5) * 5 : null,
      altBand: alt != null ? `${Math.floor(alt / 10) * 10}-${Math.floor(alt / 10) * 10 + 10}` : null,
      moon: flags.includes("moon"), date: d,
    },
    set: { exp, gain, frames: n, total: exp != null ? exp * n : null },
    meas: m && {
      stars: fin(m.stars), fwhmPx: fin(m.fwhmPx), undersampled: !!m.undersampled,
      fwhmArcsec: fin(m.fwhmArcsec) ?? (fin(m.fwhmPx) != null && rig.scale > 0 ? m.fwhmPx * rig.scale : null), // a typed scale
      bg: fin(m.bg), noise: fin(m.noise), snr: fin(m.snr), limitAdus: fin(m.limit?.adus),
      faintMag: sky ? fin(m.limit?.mag) : null,
    },
    typed: typedKeys,
  };
}

// Do records a and b compare in view 1 (my rig, same settings), 2 (my rig, any settings) or 3 (any rig)? Conditions
// must be near; a condition one side lacks matches and is listed in unknown (the page shows "?"). tol: { sqm, temp,
// lat, alt }, each a widest difference.
export function match(a, b, view, tol = {}) {
  const T = { sqm: 0.5, temp: 5, lat: 5, alt: 10, ...tol }, no = { ok: false, unknown: [] };
  if (a.benchver && b.benchver && a.benchver !== b.benchver) return no; // sky tests compare within one version only
  if (view !== 3 && !MUST_EQUAL.every((k) => (a.rig[k] ?? null) === (b.rig[k] ?? null))) return no;
  if (view === 1) {
    const [x, y] = [a, b].map((r) => r.set.frames || 1);
    if (a.cls !== b.cls || a.kind !== b.kind || Math.max(x, y) > 2 * Math.min(x, y)) return no;
    if ((a.set.exp ?? null) !== (b.set.exp ?? null) || (a.set.gain ?? null) !== (b.set.gain ?? null)) return no;
  }
  const [p, q] = [a.cond, b.cond], unknown = [], [sa, sb] = [a.rig.scale, b.rig.scale];
  const floors = [p, q].filter((c) => c.sqmFlags.includes("floor"));
  const edge = (s) => parseInt(s, 10);
  const checks = [
    ["sqm", p.sqm, q.sqm, () => (floors.length // a bound: the other sky must be at least as dark (both bounds: near)
      ? floors.every((f) => (f === p ? q : p).sqm >= f.sqm - (floors.length > 1 ? T.sqm : 0)) : Math.abs(p.sqm - q.sqm) <= T.sqm)],
    ["temp", p.temp, q.temp, () => Math.abs(p.temp - q.temp) <= T.temp],
    ...(view === 3 ? [] : [
      ["lat", p.latBand, q.latBand, () => Math.abs(p.latBand - q.latBand) <= T.lat],
      ["alt", p.altBand, q.altBand, () => Math.abs(edge(p.altBand) - edge(q.altBand)) <= T.alt]]),
    ...(view === 3 && T.scale > 0 ? [["scale", sa, sb, () => Math.abs(sb / sa - 1) <= T.scale]] : []), // tol.scale: a fraction
  ];
  for (const [key, x, y, near] of checks) {
    if (x == null || y == null) unknown.push(key);
    else if (!near()) return no;
  }
  return { ok: true, unknown };
}

// The limit in ADU/s over the gain, so views 2 and 3 compare it across gains. GAIN as the Link writes it
// (core/Fits.cpp): the sensor gain multiplier x1..x8, an integer; ADU per photon grow in step with it.
// shortcut: a record without GAIN counts as x1, and other software's GAIN (often e-/ADU) is read the same way; a
// per-camera gain rule when the repository holds such files.
export function perGain(rec) {
  const lim = rec.meas?.limitAdus, g = rec.set?.gain;
  return lim > 0 ? lim / (g > 0 ? g : 1) : null;
}

// View 3: the limit for one second of total exposure (the limit falls as 1/sqrt(time)). mag: in magnitudes (the
// Link's SKYZP already holds the rig's light): faintMag - 1.25 log10(total), higher is fainter. Else in ADU/s over the
// gain (perGain), times sqrt(total), over the light that reaches the sensor x aperture area (reach.js optics().light:
// an afocal rig loses light where the exit pupil overfills the camera lens), lower is fainter. null when the record
// lacks the limit, the exposure or (ADU/s) the aperture or (afocal) the optics.
// shortcut: one camera profile (the OV5640's pupil), more with a second profile in reach.js CAMERAS.
export function normLimit(rec, mag = false) {
  const r = rec.rig, lim = perGain(rec), total = rec.set?.total;
  if (mag) return fin(rec.meas?.faintMag) != null && total > 0 ? rec.meas.faintMag - 1.25 * Math.log10(total) : null;
  if (!(lim > 0) || !(r.aperture > 0) || !(total > 0)) return null;
  let light = 1;
  if (r.camPos === "eyepiece" || r.eyepFl > 0) {
    if (!(r.telFocal > 0 && r.eyepFl > 0)) return null;
    const cam = CAMERAS.ov5640;
    light = optics({ ...cam, fl: r.telFocal, d: r.aperture, camFl: r.camLens || cam.camFl }, r.eyepFl, r.barlow || 1, 50).light;
  }
  return lim * Math.sqrt(total) / (light * Math.PI / 4 * r.aperture * r.aperture);
}
