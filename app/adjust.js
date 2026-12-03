// Adjust: axis tabs, the LCD's step lists (:XCA), one-step moves (:MX), the hold-to-move pad (:Me/:Mw/:Mn/:Ms, released
// with the matching :Qe/:Qw/:Qn/:Qs so tracking keeps running), the bridge focuser (hold: :F+#/:F-# released with :FQ# over
// the socket, so the bridge stops it if the phone goes; taps and Go: /api/focus; autofocus) and Options.
import { t } from "./text.js";
import { link, onLink, send, stop, holdActive } from "./lx.js";
import { $, S, L, on, ask, el, fetchApi, getJson, postJson } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import * as A from "./astro.js";

const ORDER = [0, 1, 2, 4, 3]; // display order RA DEC AZ ALT Focus; ids are the firmware's (docs/lx200-extensions.md)
const NAMES = { 0: "RA", 1: "DEC", 2: "AZ", 4: "ALT", 3: "Focus" };
const RATES = [["RG", "rGuide"], ["RC", "rCenter"], ["RM", "rFind"], ["RS", "rMax"]];
let want = 0, axis = 0, sel = {}, focus = null, focusPoll = 0, af = null, afPoll = 0;

// :XCA<id># -> {letter, fitted, spd, def, sizes}
function parseXca(s) {
  const m = /^([a-z]),([01]),(-?[\d.]+),(\d)\|([\d,]+)$/.exec(s || "");
  return m && { letter: m[1], fitted: m[2] === "1", spd: +m[3], def: +m[4], sizes: m[5].split(",").map(Number) };
}
on("linkUp", async () => {
  const steps = [];
  for (const id of [0, 1, 2, 3, 4]) steps[id] = parseXca(await send(":XCA" + id + "#"));
  S.steps = steps;
  renderAdjust();
});

const bridgeFocus = () => axis === 3 && focus;
const fitted = (id) => (id === 3 && focus) || (S.steps[id] && S.steps[id].fitted);
const sizeOf = () => {
  const st = S.steps[axis];
  return st ? st.sizes[sel[axis] ?? st.def] : 0;
};
function sizeLabel(s, spd) {
  if (!spd) return String(s);
  const d = s / Math.abs(spd);
  return s + " (" + (d >= 1 ? d.toFixed(1) + "°" : d * 60 >= 1 ? (d * 60).toFixed(1) + "′" : Math.round(d * 3600) + "″") + ")";
}

function renderAdjust() {
  if (S.page !== "adjust") return;
  axis = fitted(want) ? want : ORDER.find(fitted) ?? want; // the chosen tab, or the first fitted until it shows up
  $("adTabs").replaceChildren(...ORDER.filter(fitted).map((id) =>
    el("button", { type: "button", class: id === axis ? "on" : null, onclick: () => { release(); want = id; renderAdjust(); } }, NAMES[id])));
  const st = S.steps[axis];
  $("adSteps").replaceChildren(...(st ? st.sizes : []).map((s, i) =>
    el("button", { type: "button", class: i === (sel[axis] ?? st.def) ? "on" : null, onclick: () => { sel[axis] = i; renderAdjust(); } },
      sizeLabel(s, st.spd))));
  const canMove = bridgeFocus() ? !focus.moving : link.up && L.axis(axis) && !L.moving();
  $("adMinus").disabled = $("adPlus").disabled = !canMove || !st;
  $("adLock").textContent = !link.up ? t("connDown") : bridgeFocus() || L.axis(axis) ? (L.moving() ? t("adMoving") : "") : t("adLocked");
  $("adPadBox").hidden = !(axis === 0 || axis === 1);
  $("adFocus").hidden = !bridgeFocus();
  const rate = $("adRate");
  if (!rate.options.length) RATES.forEach(([c], i) => rate.append(el("option", { value: c, selected: i === 1 }, "")));
  RATES.forEach(([, k], i) => (rate.options[i].textContent = t(k)));
  // A held button stays enabled while its own jog shows as moving (disabling it would end the capture).
  for (const b of $("adPad").children)
    b.disabled = held ? held.dir !== b.dataset.dir : !link.up || !L.axis("ew".includes(b.dataset.dir) ? 0 : 1) || L.moving();
  for (const b of [$("fcIn"), $("fcOut")]) b.disabled = held ? held.btn !== b : !link.up;
  if (bridgeFocus()) renderFocus();
  // Options
  const xu = S.xu;
  $("adSyncT").disabled = !(xu && xu.target && L.goto()) || L.moving();
  $("adHomeRD").disabled = $("adHomeAll").disabled = !L.idle();
  $("adHomeAA").disabled = !L.idle() || !(fitted(2) || fitted(4));
  $("adGoHome").disabled = !link.up || !L.noFault();
}

const say = (k, ...a) => ($("adMsg").textContent = k ? t(k, ...a) : "");

async function step(sign) {
  const s = sizeOf();
  if (!s) return;
  say("");
  if (bridgeFocus()) {
    const r = await postJson("/api/focus", { move: sign * s });
    if (!r.j.ok) say("fail", r.j.error ?? r.status);
    return loadFocus();
  }
  const r = await send(":MX" + S.steps[axis].letter + (sign < 0 ? "-" : "") + s + "#");
  if (r !== "1") say("refused");
}
$("adMinus").onclick = () => step(-1);
$("adPlus").onclick = () => step(1);

// ---- hold-to-move ----
let held = null; // {dir} for the mount, {focus: true, btn} for the focuser
// stop() drops a start still queued in the page, so the release never overtakes it; it stays owed until it is proven
// sent, so holdActive(null) cannot lose it.
function release() {
  if (!held) return;
  const h = held;
  held = null;
  holdActive(null);
  if (h.focus) stop(":FQ#");
  else {
    stop(":Q" + h.dir + "#");
    send(":RS#"); // back to the full rate for step moves (a GoTo sets it itself)
  }
  renderAdjust();
}
function holdable(btn, start) {
  btn.addEventListener("pointerdown", (e) => {
    if (btn.disabled || held) return;
    e.preventDefault();
    try { btn.setPointerCapture(e.pointerId); } catch (x) { /* no capture: pointerup on the button still releases */ }
    start();
  });
  for (const ev of ["pointerup", "pointercancel", "lostpointercapture"]) btn.addEventListener(ev, release);
  btn.addEventListener("contextmenu", (e) => e.preventDefault());
}
// A hold-to-move pad button (data-dir n/w/e/s) at the rate rate() gives; the Easy start page uses it too (one held
// run for the whole page: a page change, blur, hide or STOP releases it).
export function jogButton(b, rate) {
  holdable(b, () => {
    held = { dir: b.dataset.dir };
    holdActive([":Q" + b.dataset.dir + "#"]);
    send(":" + rate() + "#");
    send(":M" + b.dataset.dir + "#");
  });
}
export const jogHeld = () => (held && !held.focus ? held.dir : null);
for (const b of $("adPad").children) jogButton(b, () => $("adRate").value);
// :F+# runs in (toward 0), :F-# out, as the firmware. Full rate first: the rate is the motor's one setting, shared with
// taps, Go and autofocus, and full is its default.
for (const [id, run] of [["fcIn", ":F+#"], ["fcOut", ":F-#"]])
  holdable($(id), () => {
    held = { focus: true, btn: $(id) };
    holdActive([":FQ#"]);
    send(":F4#");
    send(run);
  });
addEventListener("blur", release);
on("hide", release);
on("stop", () => { held = null; holdActive(null); });
on("page", (p) => {
  if (p !== "adjust") release();
});
// lx.js has made the held run's stop owed for the reconnect (it stays owed until proven sent, then never again).
onLink((up) => {
  if (!up && held) {
    held = null;
    holdActive(null);
  }
  renderAdjust();
});

// ---- focuser (bridge: GET/POST /api/focus) ----
async function loadFocus() {
  showFocus(await getJson("/api/focus"));
}
function showFocus(f) {
  const had = !!focus;
  focus = f && typeof f.pos === "number" ? f : null;
  if (had !== !!focus) renderAdjust();
  else if (bridgeFocus()) renderFocus();
}
function renderFocus() {
  $("fcPos").textContent = focus.pos + " / " + focus.max + (focus.moving ? " → " + focus.target : "");
  $("fcTarget").max = focus.max;
  if (document.activeElement !== $("fcBacklash")) $("fcBacklash").value = focus.backlash ?? 0;
  $("adMinus").disabled = $("adPlus").disabled = focus.moving;
  renderAf();
}
$("fcTo").onsubmit = async (e) => {
  e.preventDefault();
  const n = parseInt($("fcTarget").value, 10);
  if (isNaN(n)) return;
  const r = await postJson("/api/focus", { to: n });
  say(r.j.ok ? "" : "fail", r.j.error ?? r.status);
  loadFocus();
};
$("fcBacklash").onchange = async (e) => {
  const n = parseInt(e.target.value, 10);
  if (!(n >= 0 && n <= 2000)) return say("invalidNum");
  const r = await postJson("/api/focus", { backlash: n });
  say(r.j.ok ? "" : "fail", r.j.error ?? r.status);
  loadFocus();
};
$("fcZero").onclick = async () => {
  if (!(await ask(t("fcZeroAsk"), t("fcZero")))) return;
  const r = await postJson("/api/focus", { zero: true });
  say(r.j.ok ? "" : "fail", r.j.error ?? r.status);
  loadFocus();
};

// ---- autofocus (bridge: /api/focus/auto) ----
$("afForm").onsubmit = async (e) => {
  e.preventDefault();
  const range = parseInt($("afRange").value, 10), stepN = parseInt($("afStep").value, 10);
  // The bridge's limits: step <= range <= 100000 and 5..41 positions in the sweep (it answers 400 invalid otherwise).
  const n = Math.floor(range / stepN) + 1;
  if (!(stepN > 0 && stepN <= range && range <= 100000 && n >= 5 && n <= 41)) return say("afInvalid");
  const r = await postJson("/api/focus/auto", { start: true, range, step: stepN });
  if (!r.j.ok) $("adMsg").textContent = afErr(r.j.error ?? r.status);
  else say("");
  loadAf();
};
$("afStop").onclick = async () => {
  await postJson("/api/focus/auto", { stop: true });
  loadAf();
};
// Bridge codes for the autofocus (POST errors and the run's error) -> text.
const AF_ERR = { invalid: "afInvalid", busy: "afBusy", off: "afOff", nocam: "afNocam", stopped: "afStopped",
  interrupted: "afInterrupted", nostar: "afNostar", saturated: "afSaturated", nominimum: "afNominimum", frame: "afFrame" };
const afErr = (code) => (AF_ERR[code] ? t(AF_ERR[code]) : t("fail", code));
async function loadAf() {
  clearTimeout(afPoll);
  try {
    const r = await fetchApi("/api/focus/auto", { cache: "no-store" });
    const j = await r.json().catch(() => null);
    af = r.ok ? j : j && j.error === "off" ? { state: "off" } : null; // 503 off: focus is off on the bridge
  } catch (e) {
    af = null;
  }
  renderAf();
  if (af && af.state === "running" && S.page === "adjust" && !pushed("af")) afPoll = setTimeout(loadAf, 1000);
}
// The Link's pushes while the Adjust page is open: the GET bodies (503 "off" bodies included).
on("push:focus", showFocus);
on("push:af", (j) => {
  af = j && j.error === "off" ? { state: "off" } : j && typeof j.state === "string" ? j : null;
  renderAf();
});
function renderAf() {
  const running = !!af && af.state === "running";
  $("afStart").disabled = running || (!!af && af.state === "off");
  $("afStop").disabled = !running;
  $("afState").textContent = !af ? "" : af.state === "off" ? t("afOff") :
    t("af_" + af.state) + (af.best != null ? " · " + t("afBest", af.best) : "") + (af.error ? " · " + afErr(af.error) : "") +
    (running ? " · " + t("afSamples", (af.samples || []).length) : "");
  const pts = (af && af.samples) || [];
  const svg = $("afPlot");
  svg.toggleAttribute("hidden", pts.length < 2); // an SVG element has no .hidden property
  if (pts.length < 2) return;
  const xs = pts.map((p) => p[0]), ys = pts.map((p) => p[1]);
  const x0 = Math.min(...xs), x1 = Math.max(...xs), y0 = Math.min(...ys), y1 = Math.max(...ys);
  const X = (x) => 10 + (280 * (x - x0)) / (x1 - x0 || 1), Y = (y) => 110 - (100 * (y - y0)) / (y1 - y0 || 1);
  const ns = "http://www.w3.org/2000/svg", kids = [];
  const line = document.createElementNS(ns, "polyline");
  line.setAttribute("points", pts.map((p) => X(p[0]).toFixed(1) + "," + Y(p[1]).toFixed(1)).join(" "));
  kids.push(line);
  if (af.best != null) {
    const b = document.createElementNS(ns, "line");
    b.setAttribute("x1", X(af.best));
    b.setAttribute("x2", X(af.best));
    b.setAttribute("y1", 5);
    b.setAttribute("y2", 115);
    b.setAttribute("class", "best");
    kids.push(b);
  }
  svg.replaceChildren(...kids);
}

// ---- Options ----
const clears = (k) => t(k) + (S.xu && S.xu.synced ? " " + t("clearsSync") : "");
async function one(cmd) {
  const r = await send(cmd);
  return r === "1";
}
$("adSyncT").onclick = async () => {
  const x = S.xu;
  if (!x || !x.target) return;
  const ok = await one(":SY" + A.fmtDec(x.tgtDec / 3600) + "." + A.fmtRa(x.tgtRa / 240) + "#");
  say(ok ? "syncOk" : "refused", t("lastTarget"));
};
$("adHomeRD").onclick = async () => {
  if (await ask(clears("askHomeRD"), t("adHomeRD"))) say((await one(":SHP#")) ? "done2" : "refused");
};
$("adHomeAA").onclick = async () => {
  if (await ask(t("askHomeAA"), t("adHomeAA"))) say((await one(":hZ#")) ? "done2" : "refused");
};
$("adHomeAll").onclick = async () => {
  if (!(await ask(clears("askHomeAll"), t("adHomeAll")))) return;
  const a = await one(":SHP#"), b = !(fitted(2) || fitted(4)) || (await one(":hZ#"));
  say(a && b ? "done2" : "refused");
};
$("adGoHome").onclick = async () => {
  if (!(await ask(t("askGoHome"), t("adGoHome")))) return;
  await send(":hP#"); // silent: the LCD's Go home (ends idle at the markers); :XU shows Homing
  say("adHoming");
};

on("page", (p) => {
  wantPush("focus", p === "adjust");
  wantPush("af", p === "adjust");
  if (p !== "adjust") return clearInterval(focusPoll);
  say("");
  loadFocus().then(loadAf);
  clearInterval(focusPoll);
  focusPoll = setInterval(() => { if (!document.hidden && bridgeFocus() && !pushed("focus")) loadFocus(); }, 1000);
  renderAdjust();
});
on("xu", renderAdjust);
on("lang", renderAdjust);
