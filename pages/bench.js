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
// magnitude row appears only when some record has one (a file with the Link's SKYZP); the rest read ADU/s. `under`: the
// page's word for a FWHM under 2 of the cells it was measured on (measure.js), shown after the FWHM in px.
const ROWS = [["cmpMStars", "stars"], ["cmpMFwhmPx", "fwhmPx"], ["cmpMFwhmArcsec", "fwhmArcsec"], ["cmpMBg", "bg"],
  ["cmpMNoise", "noise"], ["cmpMSnr", "snr"], ["cmpMLimit", "limitAdus"], ["cmpMLimitMag", "faintMag"]];
export function measuresTable(recs, under = "undersampled") {
  return ROWS.filter(([, k]) => k !== "faintMag" || recs.some((r) => mval(r, k) != null)).map(([key, k]) => {
    const values = recs.map((r) => show(mval(r, k)) + (k === "fwhmPx" && r.meas?.undersampled && mval(r, k) != null ? ` (${under})` : ""));
    return { key, values, differs: new Set(values.filter((v) => v !== "-")).size > 1 };
  });
}

// A record from the index, or null: the shape the views read, nothing else is trusted.
const obj = (v) => v && typeof v === "object" && !Array.isArray(v);
function clean(r) {
  if (!obj(r) || r.meth !== METH || !obj(r.rig) || !obj(r.cond) || !obj(r.set)) return null;
  if (!Array.isArray(r.cond.sqmFlags)) r = { ...r, cond: { ...r.cond, sqmFlags: [] } };
  return r.rig.barlow == null ? { ...r, rig: { ...r.rig, barlow: 1 } } : r; // no Barlow is x1, as record.js keeps it
}
// The repository's records; a missing, empty or malformed index gives [] and the views use the user's own images.
export async function loadIndex(url) {
  try {
    const res = await fetch(url);
    if (!res.ok) return [];
    const list = await res.json();
    return Array.isArray(list) ? list.map(clean).filter(Boolean) : [];
  } catch (e) {
    return [];
  }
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

// Views 2 and 3 use one unit per graph: magnitudes when my image has one (the Link's SKYZP), and then only matches with
// one are drawn; else ADU/s over the gain (record.js perGain) for all.
const magMode = (mine) => mval(mine[0] ?? {}, "faintMag") != null;

// View 2, my rig with any settings: the limit against the total exposure (logarithmic), in magnitudes (linear) or in
// ADU/s over the gain (logarithmic), with the line a limit that improves as the square root of the exposure follows
// through my image (or the first match).
export function view2(mine, pool, tol, lab = {}) {
  const mag = magMode(mine), lim = (r) => (mag ? mval(r, "faintMag") : perGain(r));
  const pt = (r) => (lim(r) != null && r.set?.total > 0 ? { x: r.set.total, y: lim(r) } : null);
  const hits = found(mine, pool, 2, tol, pt), me = pt(mine[0] ?? {});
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
      + text(L - 4, T + 10, show(sy.hi), "tick end") + text(L - 4, B + T, show(sy.lo), "tick end") + text(PAD, T - 4, (mag ? lab.yMag : lab.y) ?? "", "ttl"));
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
  const mag = magMode(mine), nl = (r) => fin(normLimit(r, mag)), me = nl(mine[0] ?? {});
  const hits = found(mine, pool, 3, mag ? tol : { ...tol, scale: 0.25 }, nl);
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
