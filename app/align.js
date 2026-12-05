// Alignment bodies and the pick for the bright-star test (solve.js). Pure (no DOM, no link): tools/align_check.html checks it.
// The stars are 50 bright, well-known ones from catalog.js (names only here, no second copy of their data), spread so
// that a few stand well up in any season from Turkey (36-42 N). BODIES also lists the Moon and the bright planets (astro.js);
// solve.js ranks the stars only.
import * as A from "./astro.js";
import { OBJECTS } from "./catalog.js";

export const ALIGN_STARS = [
  "Sirius", "Arcturus", "Vega", "Capella", "Rigel", "Procyon", "Betelgeuse", "Altair", "Aldebaran", "Antares",
  "Spica", "Pollux", "Fomalhaut", "Deneb", "Regulus", "Castor", "Bellatrix", "Alnilam", "Alioth", "Dubhe",
  "Mirfak", "Alkaid", "Alhena", "Hamal", "Diphda", "Mizar", "Alphard", "Rasalhague", "Kochab", "Schedar",
  "Caph", "Enif", "Markab", "Alpheratz", "Menkar", "Denebola", "Algol", "Nunki", "Kaus Australis", "Shaula",
  "Sabik", "Eltanin", "Algieba", "Alnitak", "Mintaka", "Saiph", "Adhara", "Wezen", "Alphecca", "Sadr",
];
// Typical magnitudes, enough to rank them (the real one varies by a magnitude or so); the Moon counts as the brightest.
const SKY = { moon: -12, venus: -4, jupiter: -2.3, mars: 0.5, saturn: 0.7 };

const byId = new Map(OBJECTS.map((o) => [o.id, o]));
// Names that do not resolve in catalog.js (a renamed row): left out, listed here for the check page.
export const MISSING = ALIGN_STARS.filter((n) => !byId.has(n));
// [{id, type: "star"|"moon"|"planet", mag, ra, dec (J2000, stars only), name, nameTr (stars only)}]
export const BODIES = [
  ...Object.entries(SKY).map(([id, mag]) => ({ id, type: id === "moon" ? "moon" : "planet", mag })),
  ...ALIGN_STARS.filter((n) => byId.has(n)).map((n) => ({ ...byId.get(n) })),
];

// Position of date (RA/Dec degrees) for the site.
export function position(b, jd, lat, lonEast) {
  return b.type === "star" ? A.precess(b.ra, b.dec, jd) : A.body(b.id, jd, lat, lonEast);
}

export const RULES = {
  altMargin: 5, // above the mount's minimum altitude by this much...
  altFloor: 20, // ...and never lower than this (haze, trees, refraction)
  sunSep: 30, // from the Sun (the firmware refuses a GoTo within 15)
  moonSep: 10, // from the Moon while it is up (glare)
  farSep: 60, // the second body at least this far from the first
  brightCap: -1.5, // brighter than this counts the same (Sirius, the planets and the Moon rank alike)
};

// The candidates now, best first: [{b, ra, dec, alt, az, ha, cost}]. ctx: {jd, lat, lonEast, minAlt, from (current
// pointing {ra, dec} of date, or null), awayFrom (the first body's {ra, dec}, or null)}. Cost, lower is better:
// 10 per magnitude (capped), 1 per 10 degrees of slew from `from`, 5 within 30 min of the meridian (the mount may take
// either side or turn soon), up to 5 below 30 degrees, 15 above Dec 75 (a sync there barely fixes RA).
export function rank(bodies, ctx) {
  const { jd, lat, lonEast, minAlt = 0, from = null, awayFrom = null } = ctx;
  const lst = A.lst(jd, lonEast), sun = A.sun(jd), moon = A.body("moon", jd, lat, lonEast);
  const moonUp = A.altAz(moon.ra, moon.dec, lat, lst).alt > 0;
  const floor = Math.max(minAlt + RULES.altMargin, RULES.altFloor);
  const out = [];
  for (const b of bodies) {
    const p = position(b, jd, lat, lonEast), h = A.altAz(p.ra, p.dec, lat, lst);
    if (h.alt < floor || A.separation(p.ra, p.dec, sun.ra, sun.dec) < RULES.sunSep) continue;
    if (b.id !== "moon" && moonUp && A.separation(p.ra, p.dec, moon.ra, moon.dec) < RULES.moonSep) continue;
    if (awayFrom && A.separation(p.ra, p.dec, awayFrom.ra, awayFrom.dec) < RULES.farSep) continue;
    const ha = A.norm360(lst - p.ra + 180) - 180;
    const cost = 10 * Math.max(b.mag, RULES.brightCap) + (from ? A.separation(p.ra, p.dec, from.ra, from.dec) / 10 : 0) +
      (Math.abs(ha) < 7.5 ? 5 : 0) + (h.alt < 30 ? (30 - h.alt) / 2 : 0) + (Math.abs(p.dec) > 75 ? 15 : 0);
    out.push({ b, ra: p.ra, dec: p.dec, alt: h.alt, az: h.az, ha, cost });
  }
  return out.sort((x, y) => x.cost - y.cost);
}

// The Sun's altitude now: above -6 the sky is still bright (twilight).
export function sunAlt(jd, lat, lonEast) {
  const s = A.sun(jd);
  return A.altAz(s.ra, s.dec, lat, A.lst(jd, lonEast)).alt;
}

// Compass hint: {dir: 0..7 (N, NE, E, SE, S, SW, W, NW), level: "low" | "high" | ""}.
export function compass(az, alt) {
  return { dir: Math.round(A.norm360(az) / 45) % 8, level: alt < 30 ? "low" : alt > 65 ? "high" : "" };
}

// Arc-minutes between two {ra, dec} (degrees).
export const offArcmin = (a, b) => A.separation(a.ra, a.dec, b.ra, b.dec) * 60;
