// The Camera page's Guiding card (GET/POST /api/guide). Guiding has no Start button: with Guide automatically on, the
// Iris guides during every imaging session (eyepiece) or whenever the mount tracks (finder), pauses during every move
// and resumes after the settle time. The card shows why it is or is not guiding (auto.state / auto.reason), the camera
// position's calibration, the RMS, a graph of the last offsets (arcsec, RA and DEC) with time marks, and the opt-in polar
// correction from the guide drift ("polarFix": ALT/AZ nudges between frames, at most 20' per Iris boot) with its state.
// Calibrating and the guide settings live in Settings › Camera.
import { t, errText, getLang } from "./text.js";
import { $, S, on, emit, el, getJson, postJson, notify } from "./ui.js";
import { pushed, wantPush } from "./push.js";

let g = null, timer = 0;
const N = 60; // graph slots, as Iris keeps
const running = () => !!g && ["calibrating", "guiding", "lost"].includes(g.state);

// Why a pause, a wait or Keep centred's state (core/Guide GuideAuto, core/Frame keepStatus): a reason token as text.
export function reasonText(r) {
  const k = "gr_" + String(r || "").replace(/-/g, "_");
  return r && t(k) !== k ? t(k) : errText(r);
}

function stateText() {
  const a = g.auto;
  if (!a) return "-"; // an Iris before automatic guiding
  const r = a.reason, l = g.last;
  switch (a.state) {
    case "off": return t("ga_off");
    case "calibrating": return t("ga_calibrating");
    case "nocamera": return t("ga_nocamera");
    case "nocal": return t("ga_wait", reasonText(r === "scale" ? "scale" : "nocal"));
    case "waiting": return t("ga_wait", reasonText(r));
    case "paused": return t("ga_paused", reasonText(r));
    case "nosession": return t("ga_nosession");
    case "live": return t("ga_live");
    case "failed": return t("ga_failed", errText(r));
    default: return l ? t("ga_guiding", l.stars, l.raMs, l.decMs) : t("gdWaiting");
  }
}

function calText() {
  const pos = g.position === "finder" ? "finder" : "eyepiece", c = g.cals && g.cals[pos];
  const name = t(pos === "finder" ? "posFinder" : "posEyepiece");
  if (!c) return "-";
  if (!c.present) return t("gdCalNone", name);
  const d = c.date ? new Date(c.date) : null;
  const when = d && !isNaN(d) ? d.toLocaleString(getLang(), { month: "short", day: "numeric", hour: "2-digit", minute: "2-digit" }) : "-";
  return t("gdCalOn", name, when, c.scale.toFixed(2)) + (c.rotated ? " · " + t("gdRotated") : ""); // a plate solve saw the camera turned
}

// Time marks under the graph from Iris's measured sample spacing ("period", s; the samples sit in the 60 slots,
// newest at the right): whole minutes as far as the samples reach back, at most three, spaced so no two labels (and
// "now") touch: 1 min apart for a short period, 2, 5, 10... for a long one (10 s samples: one mark at −5 min); else one
// mark at the oldest sample with the span it covers when it sits clear of "now"; none before two samples (or from a
// Iris without "period").
const GAP = 0.22; // the least distance between two marks, a share of the graph's width
function axis() {
  const p = g.period || 0, n = g.history.length, full = (N - 1) * p, covered = (n - 1) * p;
  const step = p > 0 ? [1, 2, 5, 10, 15, 30, 60].find((m) => (m * 60) / full >= GAP) : 0;
  let marks = [];
  for (let k = 3; step && k >= 1; k--) if (k * step * 60 <= covered) marks.push([1 - (k * step * 60) / full, t("gdAxisMin", k * step)]);
  if (!marks.length && p > 0 && n > 1 && covered / full >= GAP) marks = [[1 - covered / full, t("gdAxisS", Math.round(covered))]];
  const key = getLang() + marks.map((m) => m.join()).join("|");
  if ($("gdAxis").dataset.k === key) return;
  $("gdAxis").dataset.k = key;
  $("gdMarks").replaceChildren(...marks.map(([x]) => {
    const l = document.createElementNS("http://www.w3.org/2000/svg", "line");
    for (const [k, v] of [["x1", x * 240], ["x2", x * 240], ["y1", 0], ["y2", 80], ["stroke-dasharray", "2 3"]]) l.setAttribute(k, v);
    return l;
  }));
  const span = (x, s) => {
    const e = el("span", null, s), pc = (x * 100).toFixed(1) + "%";
    e.style.left = pc;
    e.style.transform = "translateX(-" + pc + ")"; // the left mark left-aligned, now right-aligned, the rest centred
    return e;
  };
  $("gdAxis").replaceChildren(...marks.map(([x, s]) => span(x, s)), span(1, t("gdAxisNow")));
}

function graph() {
  const h = (g && g.history) || [];
  const m = Math.max(2, ...h.flat().map(Math.abs)); // full scale, arcsec
  const pts = (k) => h.map((p, i) => ((N - h.length + i) * 240 / (N - 1)).toFixed(1) + "," + (40 - (p[k] / m) * 38).toFixed(1)).join(" ");
  $("gdRa").setAttribute("points", pts(0));
  $("gdDec").setAttribute("points", pts(1));
  $("gdScale").textContent = "±" + m.toFixed(1) + "″";
}

function render() {
  $("gdAuto").disabled = $("gdPfix").disabled = !g;
  const hint = S.mountMotus !== false && !!g && g.mountHint === "raPeriod"; // the guiding watch (m20)
  $("gdMount").hidden = !hint;
  $("gdMountText").textContent = hint ? t("gdMount_raPeriod") : "";
  if (!g) {
    $("gdState").textContent = t("noIris");
    $("gdCal").textContent = $("gdRms").textContent = "-";
    return;
  }
  $("gdState").textContent = stateText();
  $("gdCal").textContent = calText();
  $("gdRms").textContent = g.history.length ? t("gdRms", g.rms.ra.toFixed(2), g.rms.dec.toFixed(2), g.rms.total.toFixed(2)) : "-";
  graph();
  axis();
  if (g.set.auto !== undefined) $("gdAuto").checked = !!g.set.auto;
  $("gdPfix").checked = !!g.set.polarFix;
  $("gdDrift").textContent = driftText(g.drift);
}

// The drift correction's state: what it does now, then the corrections and the night's budget used. off, idle,
// collecting, due, nudging have a line of their own; budget, nomotor, noclock, nosite, diverging (off for this run)
// are the error texts.
function driftText(d) {
  if (!d || d.state === "off") return "";
  const now = ["idle", "collecting", "due", "nudging"].includes(d.state)
    ? t("gdPf_" + d.state, d.samples, Math.round(d.windowS / 60)) : t("gdPfOff", errText(d.state));
  const parts = [now];
  if (d.nudges) parts.push(t("gdPfDone", d.nudges, d.used.toFixed(1), d.lastAlt.toFixed(1), d.lastAz.toFixed(1)));
  return parts.join(" · ");
}

async function load() {
  const b = await getJson("/api/guide");
  g = b && b.ok === false ? null : b;
  render();
}

async function post(body) {
  const r = await postJson("/api/guide", body);
  notify("gdTitle", r.status === 200 ? "" : t("fail", errText(r.j.error ?? r.status)));
  setTimeout(load, 500);
}
$("gdAuto").onchange = (e) => post({ auto: e.target.checked }); // stored on Iris, on by default
$("gdPfix").onchange = (e) => post({ polarFix: e.target.checked }); // stored on Iris, off by default
$("gdMountGo").onclick = () => emit("adgo", "check"); // the link itself goes to #adjust
// The docked STOP ends guiding on Iris's arbiter; this also covers a WebSocket that is down.
on("stop", () => { if (running()) postJson("/api/guide", { stop: true }); });

// Iris's push while the Camera page is open: the same body as GET (its 503 "off" body: no guider, as load()).
on("push:guide", (b) => {
  g = b && b.ok === false ? null : b;
  render();
});
on("page", (p) => {
  clearInterval(timer);
  wantPush("guide", p === "camera");
  if (p !== "camera") return;
  load();
  timer = setInterval(() => { if (!document.hidden && !pushed("guide")) load(); }, 3000);
});
on("show", () => { if (S.page === "camera") load(); });
on("lang", () => { if (S.page === "camera") render(); });
