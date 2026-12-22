// The home page's sky: the stars around Polaris, facing north. Not tracked, two hours (30 degrees) of turning draw arcs;
// tracked, they are points and the constellations show. Nothing is drawn while nothing changes.
import { init, t } from "./text.js";

const $ = (id) => document.getElementById(id);
const RAD = Math.PI / 180, ARC = 30, GROW = 5000, SHRINK = 1100; // degrees, ms, ms
// [RA h, Dec deg, magnitude]; each figure is lines through its stars by index
const FIGURES = [
  [[[2.53, 89.26, 2], [17.54, 86.59, 4.4], [16.77, 82.04, 4.2], [15.73, 77.79, 4.3], [16.29, 75.76, 5], [15.35, 71.83, 3], [14.85, 74.16, 2.1]], [0, 1, 2, 3, 4, 5, 6, 3]],
  [[[13.79, 49.31, 1.9], [13.4, 54.93, 2.2], [12.9, 55.96, 1.8], [12.26, 57.03, 3.3], [11.9, 53.69, 2.4], [11.03, 56.38, 2.4], [11.06, 61.75, 1.8]], [0, 1, 2, 3, 4, 5, 6, 3]],
  [[[0.15, 59.15, 2.3], [0.68, 56.54, 2.2], [0.95, 60.72, 2.2], [1.43, 60.24, 2.7], [1.91, 63.67, 3.4]], [0, 1, 2, 3, 4]],
  [[[21.31, 62.59, 2.5], [21.48, 70.56, 3.2], [23.66, 77.63, 3.2], [22.83, 66.2, 3.5], [22.18, 58.2, 3.4]], [0, 1, 2, 3, 4, 0]],
  [[[17.94, 51.49, 2.2], [17.51, 52.3, 2.8], [17.54, 55.18, 4.9], [17.89, 56.87, 3.7], [19.21, 67.66, 3.1], [17.15, 65.71, 3.2], [16.4, 61.51, 2.7],
    [16.03, 58.57, 4], [15.42, 58.97, 3.3], [14.07, 64.38, 3.7], [12.56, 69.79, 3.9], [11.52, 69.33, 3.8]], [3, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11]],
];
const stars = [...FIGURES.flatMap((f) => f[0]), [5.28, 46, 0.1], [20.69, 45.28, 1.3], [18.62, 38.78, 0], [3.41, 49.86, 1.8]]; // Capella, Deneb, Vega, Mirfak
let seed = 7;
const rnd = () => (seed = (seed * 48271) % 2147483647) / 2147483647;
for (let i = 0; i < 420; i++) stars.push([rnd() * 24, 90 - 85 * Math.sqrt(rnd()), 4.6 + 1.6 * rnd()]); // faint filling, not real stars

const still = matchMedia("(prefers-reduced-motion: reduce)");
let tracking = false, arc = 0, raf = 0;

function draw() {
  const c = $("sky"), g = c.getContext("2d"), w = c.clientWidth, h = c.clientHeight, d = Math.min(devicePixelRatio || 1, 2);
  if (c.width !== Math.round(w * d) || c.height !== Math.round(h * d)) { c.width = Math.round(w * d); c.height = Math.round(h * d); }
  g.setTransform(d, 0, 0, d, 0, 0);
  g.clearRect(0, 0, w, h);
  const wide = getComputedStyle(c).position === "absolute";
  const cx = w * (wide ? 0.7 : 0.5), cy = h * 0.5, k = (wide ? Math.min(h * 0.62, w * 0.36) : Math.min(w, h) * 0.58) / 42; // px per degree
  // Facing north, a larger right ascension is clockwise and the sky turns counterclockwise.
  const at = ([ra, dec]) => [(90 - dec) * k, (ra * 15 - 150) * RAD - Math.PI / 2];
  const shown = 1 - arc / ARC;
  if (shown > 0) {
    g.strokeStyle = `rgba(221,68,68,${0.5 * shown})`;
    g.lineWidth = 1;
    for (const [s, line] of FIGURES) {
      g.beginPath();
      for (const i of line) { const [r, a] = at(s[i]); g.lineTo(cx + r * Math.cos(a), cy + r * Math.sin(a)); }
      g.stroke();
    }
  }
  g.lineCap = "round";
  for (const s of stars) {
    const [r, a] = at(s), size = Math.max(0.9, 4.6 - 0.75 * s[2]), x = cx + r * Math.cos(a);
    const veil = wide ? Math.min(1, Math.max(0.12, (x - w * 0.36) / (w * 0.2))) : 1; // dark behind the text
    g.globalAlpha = veil * Math.min(1, Math.max(0.3 + 0.3 * shown, 1.25 - 0.16 * s[2]));
    g.strokeStyle = s[2] < 3 ? "#ff7a6a" : "#dd4444";
    g.lineWidth = size * (0.65 + 0.95 * shown); // a tracked star gathers its light in one point
    g.beginPath();
    g.arc(cx, cy, r, a - arc * RAD, a + 1e-3);
    g.stroke();
  }
  g.globalAlpha = 1;
}

function run() {
  cancelAnimationFrame(raf);
  const from = arc, to = tracking ? 0 : ARC, ms = still.matches ? 0 : tracking ? SHRINK : GROW;
  let t0 = 0;
  const step = (now) => {
    t0 ||= now;
    const p = ms ? Math.min(1, (now - t0) / ms) : 1;
    arc = from + (to - from) * (tracking ? 1 - (1 - p) ** 3 : p);
    draw();
    if (p < 1) raf = requestAnimationFrame(step);
  };
  raf = requestAnimationFrame(step);
}

function text() {
  $("track").textContent = tracking ? t("hoTrackOff") : t("hoTrackOn");
  $("skyNote").textContent = tracking ? t("hoSkyOn") : t("hoSkyOff");
}

await init(text);
text();
$("track").onclick = () => { tracking = !tracking; text(); run(); };
new ResizeObserver(draw).observe($("sky"));
run();
