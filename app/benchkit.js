// The sky test (m21, plans/m21-sky-benchmark/design.md): the pure half of the Camera page's Sky test card (bench.js),
// tested under node (tools/tests/test_app_bench.py). Text keys only, no DOM.
import * as A from "./astro.js";
import { airmass, toZenith } from "./measure.js";

// The field NPS1: RA 12h40m, Dec +89° (J2000), 101' from Polaris; the GoTo takes it precessed to the date.
export const NPS1 = { ra: 190, dec: 89 };
export const fieldOfDate = (jd) => A.precess(NPS1.ra, NPS1.dec, jd);

// What the card shows before Start: [{k, lv}] (lv "ok" | "warn" | "no"; any "no" keeps Start off). c: {prime, clock,
// site, home (the Drive's setup lock, :XU# fields 15-17), lat (the site's, null unknown), stars (stars.bin on the card),
// scale (the optics preset's "/px), idle (no session, dark run, solve, autofocus or test running)}.
export function checks(c) {
  const lat = c.lat;
  const latK = lat == null ? ["bnRdNorth", "no"] : lat < 0 ? ["bnRdSouth", "no"] : lat < 20 ? ["bnRdLowLat", "no"]
    : lat < 35 ? ["bnRdHaze", "warn"] : ["bnRdNorth", "ok"];
  return [
    ["bnRdPrime", c.prime], ["alRdClock", c.clock], ["alRdSite", c.site], ["alRdHome", c.home],
    latK, ["alRdStars", c.stars], ["bnRdOptics", c.scale > 0], ["bnRdIdle", c.idle],
  ].map(([k, v]) => ({ k, lv: typeof v === "string" ? v : v ? "ok" : "no" }));
}
export const ready = (list) => list.every((x) => x.lv !== "no");

// The card's time line: the whole test (shooting and stacking by app/ses.js's model, plus GoTo, download, measuring).
export const minutesOf = (test) => (test === "long" ? 38 : 6);
export const REPEAT_MIN = 4.5; // the short test's one repeat when its stack has too few stars

// A test run's start (its folder name's UTC time) and its middle (count x exposure later by half): a Date, or null.
export function runMid(id) {
  const m = /_(?:auto)?([\d.]+)s_x\d+_n(\d+)_(\d{4})(\d\d)(\d\d)(\d\d)(\d\d)(\d\d)(?:-\d+)?$/.exec(id || "");
  if (!m) return null;
  const t0 = Date.UTC(+m[3], +m[4] - 1, +m[5], +m[6], +m[7], +m[8]);
  return new Date(t0 + (+m[1] * +m[2] * 1000) / 2);
}

// The field's altitude for a run, as its location mode lets it out (core/Sky SKYALT / SKYALTB): exact as is, Fuzzy and
// Latitude only the 10° band's middle, Off none (ruling 14: here the altitude gives the latitude back). site {lat,
// lonEast}; null without a site or a time.
export function altOf(id, loc, site) {
  const at = runMid(id);
  if (!at || !site || loc === "off") return null;
  const jd = A.jdOf(at), p = fieldOfDate(jd);
  const alt = A.altAz(p.ra, p.dec, site.lat, A.lst(jd, site.lonEast)).alt;
  return loc === "exact" ? alt : Math.floor(alt / 10) * 10 + 5;
}

// The result body's meas (POST /api/cam/bench, core/Bench's 12 keys) from measureFile's result and the stack's cards at
// the altitude altOf gave: raw values, then limmag and sqm at the zenith (null with no altitude). 6 significant digits.
export function resultOf(m, cards, alt) {
  const r6 = (v) => (typeof v === "number" && Number.isFinite(v) ? +v.toPrecision(6) : null);
  const sky = (cards || []).find((c) => c.key === "SKYMAG");
  const sqm = r6(sky && sky.value), limmag = r6(m.limit && m.limit.mag);
  const z = (v) => (v == null || alt == null ? null : r6(toZenith(v, alt)));
  return {
    stars: r6(m.stars), fwhm: r6(m.fwhmArcsec), fwhmpx: r6(m.fwhmPx), bg: r6(m.bg), noise: r6(m.noise), snr: r6(m.snr),
    lim: r6(m.limit && m.limit.adus), limmag, sqm, limz: z(limmag), sqmz: z(sqm), am: alt == null ? null : +airmass(alt).toFixed(2),
  };
}

// The limit a comparison uses: the zenith magnitude, else the raw one (a run with location Off), else none
// ("no magnitude this time": the limit in ADU/s only). -> {mag, zenith} | null
export function limitOf(r) {
  if (!r) return null;
  if (r.limz != null) return { mag: r.limz, zenith: true };
  return r.limmag != null ? { mag: r.limmag, zenith: false } : null;
}
export const noMag = (r) => !!r && r.limmag == null;
export const standard = (it) => !!it && !!it.bench && it.bench.end !== "tracking"; // tracking lost mid-batch: not standard
// Same optics preset, camera position and test version (the earlier tests a result compares with).
export const sameRig = (a, b) => !!a && !!b && a.optics === b.optics && a.bench.campos === b.bench.campos &&
  (a.bench.ver ?? 1) === (b.bench.ver ?? 1);

// Measures each test in order with measureOne(it) (download, measure, save); a failure is kept and the next test goes on
// (one run with no FITS must not block the older ones), unless stop(err) says the whole run ends there (a STOP or a page
// change aborting the download). onStep(i, n) before each. -> [{it, err}], the ones that failed.
export async function measureEach(todo, measureOne, stop = () => false, onStep = () => {}) {
  const failed = [];
  for (let i = 0; i < todo.length; i++) {
    onStep(i, todo.length);
    try {
      await measureOne(todo[i]);
    } catch (err) {
      failed.push({ it: todo[i], err });
      if (stop(err)) break;
    }
  }
  return failed;
}
