// What the calculator page (calc.html) works out by itself, without the DOM: the setup picked at first, the object list
// and its order, and when a session starts. The model is reach.js; tools/tests/test_pages_calc.py runs this file.
import * as M from "./reach.js";

const MIN = 60000, QUARTER = 15 * MIN, DAY = 24 * 3600e3;

// The list's type buttons: the model's groups in each.
export const KINDS = { all: [M.GAL, M.NEB, M.GLOB, M.OCL], neb: [M.NEB], gal: [M.GAL], clu: [M.GLOB, M.OCL] };

// Objects of a type setup c (a combos entry with its count) reaches on the planned night, and the setup that reaches the
// most of all (the first of equals).
export const reached = (c, kind = "all") => KINDS[kind].reduce((s, g) => s + c.cnt.cnt[g][0], 0);
export const bestSetup = (combos) => combos.reduce((b, c, i) => (reached(c) > reached(combos[b]) ? i : b), 0);

// The orders of the list; equals go brightest first.
const mag = (r) => r.ob.mag ?? 99;
const easy = (r) => (!r.ok || r.n == null || r.n > M.K.maxFrames ? Infinity : r.n);
const ORDERS = { easy: (a, b) => easy(a) - easy(b), mag: () => 0, up: (a, b) => b.up - a.up };

const plain = (s) => s.toLowerCase().replace(/\s+/g, "");

// Object ob (k: its index into objs) on night (darkMinutes; null: no site, no Moon): { k, ob, n (frames for a clear result
// under the night's Moon, null: cannot be told), up (minutes above 30 deg in the dark), ok (M.fits; true without a night),
// tryIt }. tryIt: a nebula the model does not reach: the catalog has one mean for the whole of it, or none, and its bright
// parts may show all the same.
export function judge(p, o, ob, night, k) {
  const n0 = M.neededFrames(p, o, ob), ok = !night || M.fits(p, o, ob, n0, night, k), up = night ? night.mins[k] : 0;
  const n = night ? M.neededFrames(p, o, ob, night.moon[k]) : n0;
  return { k, ob, ok, n, up, tryIt: ob.group === M.NEB && (n == null || n > M.K.maxFrames) };
}

// judge's rows. Without a search: what fits night, then the nebulae worth trying that are up. With a search q: every
// object with that name. Both of one type (KINDS), those worth trying last, brightest first. Without a night: only a search.
export function list(p, o, objs, night, q, order, kind = "all") {
  const find = plain(q), rows = [];
  objs.forEach((ob, k) => {
    if (!KINDS[kind].includes(ob.group)) return;
    if (find ? !plain(ob.name + "|m" + ob.m + "|" + ob.common).includes(find) : !night) return;
    const r = judge(p, o, ob, night, k);
    if (find || r.ok || (r.tryIt && r.up)) rows.push(r);
  });
  return rows.sort((a, b) => a.tryIt - b.tryIt || (!a.tryIt && ORDERS[order](a, b)) || mag(a) - mag(b)); // Infinity - Infinity is NaN: equal
}

// The night of site { lat, lon, y, m, d } starts at local solar noon, as the model's nights (ms, UTC).
const noon = (s) => Date.UTC(s.y, s.m - 1, s.d, 12) - s.lon / 15 * 3600e3;

// When to start on ob that night (ms, UTC): in the first stretch above 30 deg in the dark that holds need ms, else in the
// longest one; its first quarter hour, or its first minute when it has none. null when ob is never up in the dark.
export function start(site, ob, need) {
  const t0 = Math.ceil(noon(site) / MIN) * MIN, all = [];
  let w = null;
  for (let t = t0; t < t0 + DAY; t += MIN) {
    const s = M.skyAt(20, ob.ra, ob.dec, site.lat, site.lon, t / DAY + 2440587.5);
    if (s.alt < M.K.minAlt || s.sunAlt > M.K.sunAlt) { w = null; continue; }
    if (!w) all.push(w = { from: t });
    if (w.from % QUARTER && t % QUARTER === 0) w.from = t;
    w.ms = t - w.from;
  }
  return (all.find((x) => x.ms >= need) ?? all.sort((a, b) => b.ms - a.ms)[0])?.from ?? null;
}

// The moment (ms, UTC) this device's clock shows h:m in that night.
export function at(site, h, m) {
  const d = new Date(noon(site));
  if (d.setHours(h, m, 0, 0) < noon(site)) d.setDate(d.getDate() + 1);
  return d.getTime();
}
