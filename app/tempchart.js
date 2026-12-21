// The Temperatures card's chart (GET /api/temps: {step, now, up, chip[], cam[]}, oldest first, null = no reading), as an
// inline SVG string and the now / min / max of each line. Pure: no DOM, so a test can run it under node. Colours come from
// the page's classes (style.css .tc1 .tc2 .tg .tt), never from here.
const num = (v) => typeof v === "number" && isFinite(v) ? v : null;
export const f1 = (v) => v == null ? "--" : v.toFixed(1);

// -> {svg, stats: [{key: "chip"|"cam", now, min, max}]} (the camera line only when it has a reading), or null with no
// samples. `lang` formats the clock labels (local time when d.now is a clock, else "-Nh" from uptime), `nowWord` ends the axis.
export function tempChart(d, lang, nowWord) {
  const lines = [["chip", (d.chip || []).map(num)], ["cam", (d.cam || []).map(num)]].filter(([, a]) => a.some((v) => v != null));
  const n = Math.max(0, ...lines.map(([, a]) => a.length)), step = d.step > 0 ? d.step : 10;
  if (!lines.length) return null;
  const all = lines.flatMap(([, a]) => a.filter((v) => v != null));
  let lo = Math.floor(Math.min(...all)), hi = Math.ceil(Math.max(...all));
  if (hi - lo < 4) { lo = Math.floor((lo + hi) / 2 - 2); hi = lo + 4; }
  const W = 320, H = 150, L = 32, R = 8, T = 8, B = 20;
  const X = (i) => (L + (W - L - R) * i / Math.max(n - 1, 1)).toFixed(1), Y = (v) => (T + (H - T - B) * (1 - (v - lo) / (hi - lo))).toFixed(1);
  const at = (i) => { // the label under sample i
    const s = (n - 1 - i) * step;
    if (!s) return nowWord;
    if (d.now > 0) return new Date((d.now - s) * 1000).toLocaleTimeString(lang, { hour: "2-digit", minute: "2-digit" });
    return "-" + (s >= 3600 ? +(s / 3600).toFixed(1) + "h" : s >= 60 ? Math.round(s / 60) + "min" : s + "s");
  };
  let g = "";
  for (const v of [lo, (lo + hi) / 2, hi]) g += `<line class="tg" x1="${L}" x2="${W - R}" y1="${Y(v)}" y2="${Y(v)}"/><text class="tt" x="${L - 4}" y="${+Y(v) + 3}" text-anchor="end">${+v.toFixed(1)}</text>`;
  for (const [i, a] of [[0, "start"], [(n - 1) >> 1, "middle"], [n - 1, "end"]]) g += `<text class="tt" x="${a === "start" ? L : a === "end" ? W - R : X(i)}" y="${H - 5}" text-anchor="${a}">${at(i)}</text>`;
  for (const [key, a] of lines) { // a gap where null; a lone point is a dot (round caps)
    let p = "", gap = true;
    a.forEach((v, i) => { p += v == null ? "" : (gap ? `M${X(i)} ${Y(v)}L` : "L") + X(i) + " " + Y(v); gap = v == null; });
    g += `<path class="${key === "chip" ? "tc1" : "tc2"}" d="${p}"/>`;
  }
  const stats = lines.map(([key, a]) => { const v = a.filter((x) => x != null); return { key, now: a[a.length - 1], min: Math.min(...v), max: Math.max(...v) }; });
  return { svg: `<svg viewBox="0 0 ${W} ${H}" width="100%" aria-hidden="true">${g}</svg>`, stats };
}
