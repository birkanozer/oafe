// The compare page's Measures table and Benchmark views (m17): plain SVG strings, no library. Pure: runs in a page and
// in node. A record from the repository index is untrusted data: only its numbers are plotted and every text that goes
// into an SVG is escaped. A record never holds a site value (record.js), so no view can show one.
import { METH, match, normLimit, perGain } from "./record.js";

const W = 560, PAD = 12;
const fin = (v) => (typeof v === "number" && Number.isFinite(v) ? v : null);
const esc = (s) => String(s).replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);
const fx = (x) => +x.toFixed(1); // an SVG coordinate
const show = (v) => (fin(v) == null ? "-" : Math.abs(v) >= 1000 ? String(Math.round(v)) : String(+v.toPrecision(3)));
const mval = (r, k) => fin(r.meas?.[k]);
const quant = (s, q) => { const i = (s.length - 1) * q, lo = Math.floor(i); return s[lo] + (s[Math.ceil(i)] - s[lo]) * (i - lo); };

// The Measures rows, one per number, a value per record ("-" where it has none); the page translates `key`. The
// magnitude row appears only when some record has one (a file with Iris's SKYZP); the rest read ADU/s. `under`: the
// page's word for a FWHM under 2 of the cells it was measured on (measure.js), shown after the FWHM in px.
const ROWS = [["cmpMStars", "stars"], ["cmpMFwhmPx", "fwhmPx"], ["cmpMFwhmArcsec", "fwhmArcsec"], ["cmpMBg", "bg"],
  ["cmpMNoise", "noise"], ["cmpMSnr", "snr"], ["cmpMLimit", "limitAdus"], ["cmpMLimitMag", "faintMag"]];
export function measuresTable(recs, under = "undersampled") {
  return ROWS.filter(([, k]) => k !== "faintMag" || recs.some((r) => mval(r, k) != null)).map(([key, k]) => {
    const values = recs.map((r) => show(mval(r, k)) + (k === "fwhmPx" && r.meas?.undersampled && mval(r, k) != null ? ` (${under})` : ""));
    return { key, values, differs: new Set(values.filter((v) => v !== "-")).size > 1 };
  });
}

// ---- the image database's index (openastrocam-images, tools/build_index.mjs): untrusted ----

const FORMAT = "oac-index 1", INDEX_MAX = 4e6, ENTRIES_MAX = 2000; // bytes, the cap build_index.mjs keeps; photos the page can list and draw
const obj = (v) => v && typeof v === "object" && !Array.isArray(v);
const str = (v, max = 60) => (typeof v === "string" ? v.slice(0, max) : null);
const like = (v, re) => (typeof v === "string" && re.test(v) ? v : null);
const nums = (o, keys) => Object.fromEntries(keys.map((k) => [k, fin(o[k])]));

// A record from the index built anew from the keys the views and match() read, each with its type; or null.
function clean(r) {
  if (!obj(r) || r.meth !== METH || !obj(r.rig) || !obj(r.cond) || !obj(r.set)) return null;
  const { rig, cond, set, meas } = r;
  return {
    meth: METH, benchver: str(r.benchver), label: str(r.label, 100) ?? "", kind: str(r.kind), cls: str(r.cls),
    rig: { ...nums(rig, ["aperture", "telFocal", "eyepFl", "camLens", "scale"]), barlow: fin(rig.barlow) ?? 1, // no Barlow is x1, as record.js keeps it
      camPos: str(rig.camPos), camera: str(rig.camera) },
    cond: { ...nums(cond, ["sqm", "temp", "latBand"]), altBand: like(cond.altBand, /^-?\d{1,2}--?\d{1,2}$/),
      sqmFlags: Array.isArray(cond.sqmFlags) ? cond.sqmFlags.filter((f) => typeof f === "string") : [], moon: cond.moon === true,
      date: like(cond.date, /^\d{4}-\d\d-\d\d$/) },
    set: nums(set, ["exp", "gain", "frames", "total"]),
    meas: obj(meas) ? { ...nums(meas, ["stars", "fwhmPx", "fwhmArcsec", "bg", "noise", "snr", "limitAdus", "faintMag"]),
      undersampled: meas.undersampled === true } : null,
    ...nums(r, ["limz", "sqmz"]),
  };
}
// contrib.js by import() where it is needed: a copy that does not load must not break the page.
const contrib = () => import("./contrib.js");
// One entry: { name, record, line (the credit line), fits, jpg }, or null. A URL is RAW, a commit and one plain file name: no "%", no "..".
const FILE = /^[\da-f]{40}\/images\/([\w-]+(?:\.[\w-]+)*)$/;
function entry(e, { RAW, attribution }) {
  const record = obj(e) ? clean(e.record) : null, base = record && typeof e.fits === "string" ? e.fits.replace(/\.fits$/, "") : "";
  const name = base.startsWith(RAW) ? FILE.exec(base.slice(RAW.length))?.[1] : null;
  if (!name || e.fits !== `${base}.fits` || e.jpg !== `${base}.jpg`) return null;
  if (typeof e.credit !== "string" || !e.credit.trim() || e.credit.length > 120 || /\p{C}/u.test(e.credit)) return null; // no photo without its credit
  return { name, record, line: attribution(e.credit), fits: e.fits, jpg: e.jpg };
}
// The body as an ArrayBuffer, or null when it is over `max` bytes: the read stops there, whatever the header says.
async function readCapped(res, max) {
  const rd = res.body.getReader(), parts = [];
  let n = +res.headers.get("content-length");
  if (!(n > max)) for (n = 0; ;) {
    const { done, value } = await rd.read();
    if (done) return new Blob(parts).arrayBuffer();
    n += value.length;
    if (n > max) break;
    parts.push(value);
  }
  rd.cancel().catch(() => {});
  return null;
}
// -> { state, entries, cut }. cut: the index holds more photos than the page uses (the newest ENTRIES_MAX). state: "ok" | "closed" (404: no index yet) | "offline" | "bad" | "big". A bad entry is left out.
export async function loadIndex(url) {
  const none = (state) => ({ state, entries: [], cut: false });
  let buf;
  try {
    const res = await fetch(url);
    if (!res.ok) return none(res.status === 404 ? "closed" : "bad");
    buf = await readCapped(res, INDEX_MAX);
  } catch (e) {
    return none("offline");
  }
  if (!buf) return none("big");
  try {
    const c = await contrib(), v = JSON.parse(new TextDecoder().decode(buf));
    if (v.format !== FORMAT || !Array.isArray(v.entries)) return none("bad");
    return { state: "ok", entries: v.entries.slice(0, ENTRIES_MAX).map((e) => entry(e, c)).filter(Boolean), cut: v.entries.length > ENTRIES_MAX };
  } catch (e) {
    return none("bad");
  }
}
// The FITS of an entry: an ArrayBuffer. Throws when it does not come or is larger than a contribution may be.
export async function fetchFits(e) {
  const { MAX } = await contrib(), res = await fetch(e.fits), buf = res.ok ? await readCapped(res, MAX.fits) : null;
  if (!buf) throw new Error("fits");
  return buf;
}

// The Gallery's filters: what each compares with my image, view 2's rules and tolerances. Off, or without a value of
// mine, it lets every image through. On, an image without a sky value or a sensor temperature drops out of that filter.
const CHIPS = [["lat", "cond", ["latBand"]], ["camera", "rig", ["camera", "camLens"]], ["tel", "rig", ["aperture", "telFocal"]],
  ["eye", "rig", ["eyepFl", "camPos"]], ["barlow", "rig", ["barlow"]], ["temp", "cond", ["temp"]], ["sqm", "cond", ["sqm"]]];
export const chipsOf = (me) => CHIPS.filter(([, part, keys]) => keys.some((k) => me[part][k] != null)).map(([id]) => id);
// me: a record, or null (every entry). off: a Set of filters. tests: also standard tests, when no image of mine asks.
export function gallery(me, entries, off, tol, tests = false) {
  if (!me) return entries;
  const asked = ["temp", "sqm"].filter((k) => !off.has(k) && me.cond[k] != null);
  return entries.filter(({ record: r }) => {
    if (asked.some((k) => r.cond[k] == null)) return false;
    const x = { ...r, rig: { ...r.rig }, cond: { ...r.cond } };
    for (const [id, part, keys] of CHIPS) for (const k of keys) {
      if (!off.has(id) && me[part][k] != null) continue;
      x[part][k] = part === "rig" ? me.rig[k] : null; // a rig value must be equal, an unknown condition matches
      if (id === "sqm") x.sqmz = null;
    }
    if (tests) x.benchver = me.benchver;
    return match(me, x, 2, { ...tol, alt: Infinity }).ok; // no filter for the altitude
  });
}

// The records that match mine[0] (the image being looked at) in `view`: the user's other images and the pool's. `need`
// returns the value a view plots, or null (that record cannot be drawn and is not counted).
function found(mine, pool, view, tol, need) {
  const [me, ...others] = mine;
  if (!me) return [];
  return [...others.map((r) => [r, true]), ...pool.map((r) => [r, false])].map(([r, own]) => ({ r, own, m: match(me, r, view, tol) }))
    .filter((x) => x.m.ok && need(x.r) != null);
}
function result(me, hits, svg) {
  const list = hits.map((x) => ({ label: x.r.label || "", own: x.own, unknown: x.m.unknown }));
  return hits.length ? { count: hits.length, own: hits.filter((x) => x.own).length, svg: svg(), empty: false, list }
    : { count: 0, own: 0, svg: "", empty: true, list: [] };
}
const frame = (h, lab, body) =>
  `<svg class="bench" xmlns="http://www.w3.org/2000/svg" viewBox="0 0 ${W} ${h}" role="img" aria-label="${esc(lab.title ?? "")}">${body}</svg>`;
const text = (x, y, s, cls = "") => `<text x="${fx(x)}" y="${fx(y)}"${cls ? ` class="${cls}"` : ""}>${esc(s)}</text>`;
// A scale from [lo, hi] to [a, b]; log for the exposure and limit axes.
function axis(vals, a, b, log) {
  const f = log ? Math.log : (x) => x;
  let lo = Math.min(...vals.map(f)), hi = Math.max(...vals.map(f));
  if (hi - lo < 1e-9) { lo -= 0.5; hi += 0.5; }
  const pad = (hi - lo) * 0.08;
  [lo, hi] = [!log && lo >= 0 && lo - pad < 0 ? 0 : lo - pad, hi + pad]; // a positive measure never shows a negative end
  const g = log ? Math.exp : (x) => x;
  return { at: (v) => a + ((f(v) - lo) / (hi - lo)) * (b - a), lo: g(lo), hi: g(hi) };
}

// View 1, my rig with the same settings: for the limit, the FWHM and the SNR, a strip with the matching images as
// points and mine marked; from 3 matches a median line and the middle half as a band. The count lists the user's own
// images too, so the view works before the repository holds anything.
const M1 = [["limitAdus", "cmpMLimit"], ["fwhmArcsec", "cmpMFwhmArcsec"], ["snr", "cmpMSnr"]];
export function view1(mine, pool, tol, lab = {}) {
  const hits = found(mine, pool, 1, tol, () => 1); // a match without numbers is counted and listed, not drawn
  return result(mine[0], hits, () => {
    const strips = M1.map(([k, name], i) => {
      const vals = hits.map((x) => mval(x.r, k)).filter((v) => v != null), me = mval(mine[0], k);
      if (!vals.length && me == null) return "";
      const y = 34 + i * 64, sc = axis([...vals, ...(me != null ? [me] : [])], PAD, W - PAD, false), s = [...vals].sort((a, b) => a - b);
      const spread = vals.length >= 3 ? `<rect class="spread" x="${fx(sc.at(quant(s, 0.25)))}" y="${y - 14}" width="${fx(sc.at(quant(s, 0.75)) - sc.at(quant(s, 0.25)))}" height="28"/>`
        + `<line class="med" x1="${fx(sc.at(quant(s, 0.5)))}" x2="${fx(sc.at(quant(s, 0.5)))}" y1="${y - 18}" y2="${y + 18}"/>` : "";
      return text(PAD, y - 22, lab[name] ?? name, "ttl") + `<line class="ax" x1="${PAD}" x2="${W - PAD}" y1="${y}" y2="${y}"/>` + spread
        + vals.map((v) => `<circle class="pt" cx="${fx(sc.at(v))}" cy="${y}" r="4"/>`).join("")
        + (me != null ? `<circle class="mine" cx="${fx(sc.at(me))}" cy="${y}" r="6"/>` : "")
        + text(PAD, y + 28, show(sc.lo), "tick") + text(W - PAD, y + 28, show(sc.hi), "tick end");
    });
    return frame(34 + M1.length * 64, lab, strips.join(""));
  });
}

// Views 2 and 3 use one unit per graph: magnitudes when my image has one (Iris's SKYZP), and then only matches with
// one are drawn; else ADU/s over the gain (record.js perGain) for all.
const magMode = (mine) => mval(mine[0] ?? {}, "faintMag") != null;
// Magnitudes at the zenith when my image and every match drawn have them, else all as measured: never a mix in one graph.
const zenMode = (mine, hits) => [mine[0], ...hits.map((x) => x.r)].every((r) => fin(r.limz) != null);

// View 2, my rig with any settings: the limit against the total exposure (logarithmic), in magnitudes (linear) or in
// ADU/s over the gain (logarithmic), with the line a limit that improves as the square root of the exposure follows
// through my image (or the first match).
export function view2(mine, pool, tol, lab = {}) {
  const mag = magMode(mine);
  let zen = false;
  const lim = (r) => (zen ? r.limz : mag ? mval(r, "faintMag") : perGain(r));
  const pt = (r) => (lim(r) != null && r.set?.total > 0 ? { x: r.set.total, y: lim(r) } : null);
  const hits = found(mine, pool, 2, tol, pt);
  zen = mag && zenMode(mine, hits);
  const me = pt(mine[0] ?? {});
  return result(mine[0], hits, () => {
    const pts = hits.map((x) => pt(x.r)), all = me ? [...pts, me] : pts;
    const [L, R, T, B] = [46, W - PAD, 16, 190], inner = { w: R - L, h: B - T };
    const sx = axis(all.map((p) => p.x), 0, inner.w, true), sy = axis(all.map((p) => p.y), inner.h, 0, !mag);
    const a = me ?? pts[0], line = mag ? (x) => a.y + 1.25 * Math.log10(x / a.x) : (x) => a.y * Math.sqrt(a.x / x); // slope -1/2 in log-log
    const dot = (p, cls, r) => `<circle class="${cls}" cx="${fx(sx.at(p.x))}" cy="${fx(sy.at(p.y))}" r="${r}"/>`;
    return frame(B + 56, lab, `<svg x="${L}" y="${T}" width="${inner.w}" height="${inner.h}"><rect class="box" width="${inner.w}" height="${inner.h}"/>`
      + `<line class="ref" x1="0" y1="${fx(sy.at(line(sx.lo)))}" x2="${inner.w}" y2="${fx(sy.at(line(sx.hi)))}"/>`
      + pts.map((p) => dot(p, "pt", 4)).join("") + (me ? dot(me, "mine", 6) : "") + "</svg>"
      + text(L, B + T + 14, show(sx.lo), "tick") + text(R, B + T + 14, show(sx.hi), "tick end") + text((L + R) / 2, B + T + 32, lab.x ?? "", "ttl mid")
      + text(L - 4, T + 10, show(sy.hi), "tick end") + text(L - 4, B + T, show(sy.lo), "tick end") + text(PAD, T - 4, (zen ? lab.yZen : mag ? lab.yMag : lab.y) ?? "", "ttl"));
  });
}

// View 3, any rig: the limit for one second of total exposure (record.js normLimit), in magnitudes or, without them,
// in ADU/s over the gain, the light that reaches the sensor and the aperture area, at a pixel scale within 25 % of
// mine; one row per rig (its aperture, focal length, eyepiece and Barlow), points and the median, the faintest limit
// first; my rig's row carries my image's marker.
const dim = (v) => (fin(+v) != null && v !== null && v !== "" ? String(+(+v).toPrecision(4)) : "?");
const rigName = (r) => [`${dim(r.aperture)} mm`, `f ${dim(r.telFocal)}`, r.eyepFl > 0 && `${dim(r.eyepFl)} mm`, r.barlow > 1 && `x${dim(r.barlow)}`]
  .filter(Boolean).join(" · ");
const rigKey = (r) => [r.aperture, r.telFocal, r.eyepFl, r.barlow, r.camLens, r.camPos, r.camera].join("|");
export function view3(mine, pool, tol, lab = {}) {
  const mag = magMode(mine);
  let zen = false;
  const nl = (r) => fin(normLimit(r, mag, zen)), hits = found(mine, pool, 3, mag ? tol : { ...tol, scale: 0.25 }, nl);
  zen = mag && zenMode(mine, hits);
  const me = nl(mine[0] ?? {});
  return result(mine[0], hits, () => {
    const groups = new Map(), add = (r, v, isMe) => {
      const g = groups.get(rigKey(r.rig)) ?? { name: rigName(r.rig), vals: [], me: null };
      if (isMe) g.me = v; else g.vals.push(v);
      groups.set(rigKey(r.rig), g);
    };
    hits.forEach((x) => add(x.r, nl(x.r)));
    if (me != null) add(mine[0], me, true);
    const rows = [...groups.values()].map((g) => ({ ...g, med: quant([...g.vals, ...(g.me != null ? [g.me] : [])].sort((a, b) => a - b), 0.5) }))
      .sort((a, b) => (mag ? b.med - a.med : a.med - b.med));
    const L = 200, sc = axis(rows.flatMap((g) => [...g.vals, ...(g.me != null ? [g.me] : [])]), L, W - PAD, !mag);
    const body = rows.map((g, i) => {
      const y = 24 + i * 30, s = [...g.vals].sort((a, b) => a - b);
      return `<g class="rig">` + text(PAD, y + 4, g.name) + `<line class="ax" x1="${L}" x2="${W - PAD}" y1="${y}" y2="${y}"/>`
        + (s.length >= 3 ? `<line class="med" x1="${fx(sc.at(quant(s, 0.5)))}" x2="${fx(sc.at(quant(s, 0.5)))}" y1="${y - 10}" y2="${y + 10}"/>` : "")
        + g.vals.map((v) => `<circle class="pt" cx="${fx(sc.at(v))}" cy="${y}" r="4"/>`).join("")
        + (g.me != null ? `<circle class="mine" cx="${fx(sc.at(g.me))}" cy="${y}" r="6"/>` : "") + "</g>";
    }).join("");
    const h = 24 + rows.length * 30 + 20;
    return frame(h, lab, body + text(L, h - 4, show(sc.lo), "tick") + text(W - PAD, h - 4, show(sc.hi), "tick end"));
  });
}
