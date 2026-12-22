// Adjust > Check's pure part: the comparison with the baseline and the graph, one axis's load profile (GET /api/mount/check), both directions and the baseline (dashed), x in
// degrees from the start, binding spots marked, as an inline SVG string. A higher line is more load (StallGuard counts
// fall as load rises, so the y axis runs downwards). Pure: no DOM (tools/tests/test_app_mntcheck.py). Colours: style.css.
const BINS = 32, STEPS = 256; // 32 bins of 8 full steps per leg

// One direction's mean: the load against the baseline's in percent (+ = more load: the counts fall), else the counts.
export function loadText(sg, base) {
  if (sg == null) return "-";
  if (!base) return String(sg);
  const p = Math.round((base - sg) / base * 100);
  return (p > 0 ? "+" : p < 0 ? "−" : "±") + Math.abs(p) + "\u00a0%";
}
// Whether this run is the one saved as the baseline for axis i (0 RA, 1 DEC): its verdict is the older baseline's.
export const isBaseRun = (run, base, i) => !!(run.prof && base && base.prof) && [2 * i, 2 * i + 1].every((l) => run.prof[l] === base.prof[l]);
// What a run's axis is compared with: null when the baseline does not apply (no baseline, verdicts 5-7, or the run is
// the baseline itself); prof is null when Iris's record no longer fits Motus's rows.
export function refFor(run, base, i) {
  if (!base || run.v[i] > 4 || isBaseRun(run, base, i)) return null;
  const sg = [base.sg[2 * i], base.sg[2 * i + 1]];
  return sg[0] || sg[1] ? { sg, prof: base.prof ? [base.prof[2 * i], base.prof[2 * i + 1]] : null } : null;
}

// A leg's 64 hex digits (an "n,slack," prefix is skipped): SG/2 per bin, FF = empty -> 32 x counts|null, else null.
export function profBins(s) {
  const h = String(s || "").split(",").pop();
  if (!/^[0-9a-f]{64}$/i.test(h)) return null;
  return Array.from({ length: BINS }, (_, i) => { const v = parseInt(h.slice(2 * i, 2 * i + 2), 16); return v === 255 ? null : v * 2; });
}
// legs, base: [+ leg, - leg] as hex (either may be missing); fpd: full steps per degree (about 110); spots: degrees from
// the start. -> svg, "" with nothing measured.
export function loadChart(legs, base, fpd, spots) {
  const deg = STEPS / fpd;
  if (!(deg > 0 && isFinite(deg))) return "";
  const now = [0, 1].map((i) => profBins(legs && legs[i])), ref = [0, 1].map((i) => profBins(base && base[i]));
  const nums = (a) => a.flatMap((b) => (b || []).filter((v) => v != null));
  if (!nums(now).length) return "";
  const all = nums(now).concat(nums(ref));
  let lo = Math.floor(Math.min(...all) / 10) * 10, hi = Math.ceil(Math.max(...all) / 10) * 10;
  if (hi - lo < 20) { lo = Math.max(0, lo - 10); hi = lo + 20; }
  const W = 320, H = 140, L = 32, R = 8, T = 8, B = 20;
  const X = (d) => (L + (W - L - R) * d / deg).toFixed(1), Y = (v) => (T + (H - T - B) * (v - lo) / (hi - lo)).toFixed(1);
  let g = "";
  for (const v of [lo, (lo + hi) / 2, hi]) g += `<line class="tg" x1="${L}" x2="${W - R}" y1="${Y(v)}" y2="${Y(v)}"/><text class="tt" x="${L - 4}" y="${+Y(v) + 3}" text-anchor="end">${v}</text>`;
  for (const [d, a] of [[0, "start"], [deg / 2, "middle"], [deg, "end"]]) g += `<text class="tt" x="${X(d)}" y="${H - 5}" text-anchor="${a}">${d.toFixed(1)}°</text>`;
  for (const d of spots || []) if (d >= 0 && d <= deg) g += `<line class="mcSpot" x1="${X(d)}" x2="${X(d)}" y1="${T}" y2="${H - B}"/>`;
  const path = (bins, back, cls) => { // the - leg travels back: its bin 0 is at the far end
    let p = "", gap = true;
    bins.forEach((v, i) => {
      const d = (i + 0.5) * deg / BINS;
      p += v == null ? "" : (gap ? `M${X(back ? deg - d : d)} ${Y(v)}L` : "L") + X(back ? deg - d : d) + " " + Y(v);
      gap = v == null;
    });
    return p && `<path class="${cls}" d="${p}"/>`;
  };
  ref.forEach((b, i) => { if (b) g += path(b, i, (i ? "mcR" : "mcF") + " mcBase"); });
  now.forEach((b, i) => { if (b) g += path(b, i, i ? "mcR" : "mcF"); });
  return `<svg viewBox="0 0 ${W} ${H}" width="100%" aria-hidden="true">${g}</svg>`;
}
