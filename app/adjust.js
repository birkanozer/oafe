// Adjust: sub-tabs Step (exact moves), Hold (press to move), Align (the automatic alignment, solve.js: emit "adsub") and
// Check (the motor load check, mntcheck.js),
// one speed bar for Step and Hold, Go home and Set home.
// Step: axis tabs, the LCD's angle step lists (:XCI) moved by :XCM at the bar's rate (a v0.19 Motus: its :XCA step lists
// and :MX), the position from home (:GX#, :XGAA#), Set home for the axis (:XHP<id>#) and Iris focuser's rows (taps
// and Go: /api/focus; autofocus). Hold: the 3x3 pad (RA/DEC: :Me/:Mw/:Mn/:Ms released with the matching :Qe/:Qw/:Qn/:Qs
// so tracking keeps running; AZ/ALT: the :XCR hold run released with :XSQ) and the focuser (:F+#/:F-# released with
// :FQ#), one button held at a time (the page's one held-run slot: release, pointer cancel, a page change, hide, blur,
// STOP, a lost socket and a sub-tab change all end it).
import { t } from "./text.js";
import { link, onLink, send, stop, holdActive } from "./lx.js";
import { $, S, L, lockText, on, emit, ask, notify, el, fetchApi, getJson, postJson, stopMark, runStart, runSeen, runOpen, runOwn, runEnd } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import { autofocusView } from "./cam.js";
import { getOptics } from "./optics.js";
import { watching, refusedText } from "./prime.js";
import { parseXci, sizeText, offText, parseGx, parseAa, stepsToDeg, stepCmd, holdPlan, PAD, raCounterSign } from "./axes.js";

const ORDER = [0, 1, 2, 4, 3]; // display order RA DEC AZ ALT Focus; ids are the firmware's (docs/lx200-extensions.md)
const NAMES = { 0: "RA", 1: "DEC", 2: "AZ", 4: "ALT", 3: "Focus" };
const RATE_KEYS = ["rGuide", "rCenter", "rFind", "rMax"];
const STEP_HELP = ["help_adStep0", "help_adStep1", "help_adStep2", "help_adStep3", "help_adStep4"]; // by axis id
let want = 0, axis = 0, sel = {}, focus = null, focusPoll = 0, af = null, afPoll = 0;
let sub = "step", rate = 1; // the sub-tab; the speed bar (0..3 Guide, Centre, Find, Max), shared by every move
let ang = [], angles = false, loaded = false; // :XCI per axis id; Motus answers :XCI (v0.20); the lists were read
let pos = {}, lockSeen = null; // steps from home by axis id (:GX#, :XGAA#); whether :XU had its lock field last time

// :XCA<id># -> {letter, fitted, spd, def, sizes}
function parseXca(s) {
  const m = /^([a-z]),([01]),(-?[\d.]+),(\d)\|([\d,]+)$/.exec(s || "");
  return m && { letter: m[1], fitted: m[2] === "1", spd: +m[3], def: +m[4], sizes: m[5].split(",").map(Number) };
}
async function loadLists() {
  const steps = [], a = [];
  for (const id of [0, 1, 2, 3, 4]) steps[id] = parseXca(await send(":XCA" + id + "#"));
  for (const id of [0, 1, 2, 3, 4]) a[id] = parseXci(await send(":XCI" + id + "#")); // a v0.19 Motus: "#"
  S.steps = steps;
  ang = a;
  angles = a.some(Boolean);
  loaded = true;
  renderAll();
}
on("linkUp", loadLists);
// A Motus update ends without the socket dropping: the lock field (v0.20) coming or going reads the lists again.
on("xu", () => {
  const has = !!(S.xu && S.xu.lock);
  if (lockSeen !== null && has !== lockSeen && link.up) loadLists();
  lockSeen = has;
  renderAll();
});

const irisFocus = () => axis === 3 && focus;
// Iris focuser's own run (Go to, tap moves; not autofocus, a job with its Cancel): the mount bar offers STOP for it
// on every page, so it is watched (push, else a poll) until it ends wherever the page is.
export const focusMoving = () => !!focus && !!focus.moving && !(af && af.state === "running");
const fitted = (id) => (id === 3 && focus) || (S.steps[id] && S.steps[id].fitted);
// The selected axis's sizes: the angle list (v0.20), else the :XCA steps.
function list() {
  const a = angles && ang[axis];
  if (a) return { sizes: a.sizes, def: a.def, angle: true, label: (s) => sizeText(axis, s) };
  const st = S.steps[axis];
  return st && { sizes: st.sizes, def: st.def, angle: false, label: (s) => sizeLabel(s, st.spd) };
}
const selIdx = (l) => Math.min(sel[axis] ?? l.def, l.sizes.length - 1);
function sizeLabel(s, spd) {
  if (!spd) return String(s);
  const d = s / Math.abs(spd);
  return s + " (" + (d >= 1 ? d.toFixed(1) + "°" : d * 60 >= 1 ? (d * 60).toFixed(1) + "′" : Math.round(d * 3600) + "″") + ")";
}
const sign = (s) => (s > 0 ? "+" : "−");
// RA: + east (as RA + on both tabs and the LCD's Pos), so the counter is turned by the hemisphere.
const posText = (id) => {
  const d = fitted(id) ? stepsToDeg(pos[id], S.steps[id] && S.steps[id].spd) : null;
  return offText(d != null && id === 0 ? d * raCounterSign(S.site && S.site.lat) : d);
};
// Rebuilt only when it changes (a button replaced under a finger loses the tap; :XU comes every second).
function fill(box, key, make) {
  if (box._key === key) return;
  box._key = key;
  box.replaceChildren(...make());
}
const renderAll = () => {
  renderAdjust();
  renderPads();
};

export const adjustSub = () => sub;
function renderAdjust() {
  if (S.page !== "adjust") return;
  $("adRateBox").hidden = sub !== "step" && sub !== "hold"; // the speed bar is Step's and Hold's
  for (const b of $("adSub").children) {
    b.classList.toggle("on", b.dataset.sub === sub);
    b.setAttribute("aria-pressed", String(b.dataset.sub === sub));
  }
  for (const d of document.querySelectorAll("section[data-page=adjust] > div[data-sub]")) d.hidden = d.dataset.sub !== sub;
  axis = fitted(want) ? want : ORDER.find(fitted) ?? want; // the chosen tab, or the first fitted until it shows up
  fill($("adTabs"), ORDER.filter(fitted).join() + "/" + axis, () => ORDER.filter(fitted).map((id) =>
    el("button", { type: "button", class: id === axis ? "on" : null, "aria-pressed": String(id === axis),
      onclick: () => { release(); want = id; renderAdjust(); } }, NAMES[id])));
  const l = list(), at = l ? selIdx(l) : -1;
  fill($("adSteps"), axis + "/" + at + "/" + (l ? l.sizes.map(l.label).join() : ""), () => (l ? l.sizes : []).map((s, i) =>
    el("button", { type: "button", class: i === at ? "on" : null, "aria-pressed": String(i === at),
      onclick: () => { sel[axis] = i; renderAdjust(); } }, l.label(s))));
  const hk = STEP_HELP[axis]; // the Step size ? follows the axis
  if ($("adStepH").dataset.help !== hk) $("adStepH").dataset.help = hk;
  const nm = NAMES[axis];
  $("adMinus").textContent = nm + " −";
  $("adPlus").textContent = nm + " +";
  const canMove = link.up && (irisFocus() ? !focus.moving : L.axis(axis) && !L.moving());
  $("adMinus").disabled = $("adPlus").disabled = !canMove || !l;
  $("adLock").textContent = !link.up ? t("connDown") : sub === "step" && !irisFocus() && S.xu && !L.axis(axis) ? t("adLocked") :
    loaded && !angles ? t("adOldMotus") : "";
  $("adPosRow").hidden = axis === 3;
  $("adPos").textContent = posText(axis);
  $("adHomeAx").hidden = axis === 3; // Focus: its Set zero row (Iris reports the zero as the Focus home)
  $("adHomeAx").textContent = t("adHomeAx", nm);
  $("adHomeAx").disabled = !link.up || !L.idle() || !L.axis(axis);
  $("adFocus").hidden = !irisFocus();
  if (irisFocus()) renderFocus();
  // Hold: the readout (RA, DEC, ALT, AZ from home) and the focuser row
  fill($("adRead"), "r", () => [0, 1, 4, 2].map((id) => el("span", null, el("b", null, NAMES[id]), el("span", { "data-id": id }, "-"))));
  for (const v of $("adRead").querySelectorAll("[data-id]")) v.textContent = posText(+v.dataset.id);
  $("fcMm").textContent = !focus ? "-" : focus.perMm > 0 ? (focus.pos / focus.perMm).toFixed(2) + " mm" : String(focus.pos);
  for (const b of [$("fcIn"), $("fcOut")]) {
    b.disabled = held ? held.btn !== b : !link.up || !focus;
    b.classList.toggle("held", !!held && held.btn === b);
  }
  // Home: Go home waits for home on every counted axis (B1's lock); Set home with the mount at rest
  const hl = link.up ? lockText(true) : "";
  $("adGoHome").disabled = !link.up || !L.noFault() || !!hl || L.moving();
  $("adHomeLock").textContent = hl;
  $("adSetAll").disabled = !link.up || !L.idle();
}
export function adjustGo(s) {
  release();
  sub = s;
  renderAdjust();
  emit("adsub", sub);
}
for (const b of $("adSub").children) b.onclick = () => adjustGo(b.dataset.sub);
on("adgo", adjustGo); // the Camera page's link to Check (guide.js)

// The answer of an action as an alert box: who (an axis, or the button's text key), then the text key ("": none).
const say = (who, k, ...a) => notify(who, k === "refused" ? refusedText() : k ? t(k, ...a) : "", k === "done2");

async function step(sg) {
  const l = list();
  if (!l) return;
  const s = l.sizes[selIdx(l)], who = NAMES[axis];
  say(who, "");
  if (l.angle) { // v0.20: by the angle at the bar's rate (Focus: Iris answers :XCM3)
    const r = await send(stepCmd(axis, s, sg, rate));
    if (axis === 3) loadFocus();
    if (r !== "1") say(who, r === "" ? "adOldMotus" : "refused");
    return;
  }
  if (irisFocus()) {
    const r = await postJson("/api/focus", { move: sg * s });
    if (!r.j.ok) say(who, "fail", r.j.error ?? r.status);
    return loadFocus();
  }
  // :MX is signed counter steps: RA + is east, as :Me# (the counter goes down for it at northern sites)
  const d = axis === 0 ? sg * raCounterSign(S.site && S.site.lat) : sg;
  const r = await send(":MX" + S.steps[axis].letter + (d < 0 ? "-" : "") + s + "#");
  if (r !== "1") say(who, "refused");
}
$("adMinus").onclick = () => step(-1);
$("adPlus").onclick = () => step(1);

// ---- position from home: the LCD's Pos (:GX# RA/DEC steps, :XGAA# AZ|ALT steps), on this page only, one poll at a time ----
let posBusy = false;
async function pollPos() {
  // Not while a run is held: a poll would queue beside the run's commands (its :XSQ2#/:XSQ4# is STOP class at Iris and
  // goes first anyway).
  if (posBusy || held || S.page !== "adjust" || document.hidden || !link.up) return;
  posBusy = true;
  try {
    const g = parseGx(await send(":GX#"));
    // :XGAA# answers only with AZ or ALT fitted (else it would cost a reply cap)
    const a = fitted(2) || fitted(4) ? parseAa(await send(":XGAA#")) : null;
    pos = { ...(g || {}), ...(a || {}) };
  } finally {
    posBusy = false;
  }
  renderAdjust();
}
setInterval(pollPos, 1000);

// ---- the speed bar(s): one value for the Step moves, the pad and the focuser ----
const speeds = [];
export function mountSpeed(box) {
  box.setAttribute("role", "group");
  box.replaceChildren(...RATE_KEYS.map((k, i) => el("button", { type: "button", onclick: () => { rate = i; renderPads(); } })));
  speeds.push(box);
  renderPads();
}

// ---- hold-to-move: the 3x3 pad (Adjust > Hold) and the focuser ----
let held = null; // {btn, plan: axes.js holdPlan}
const pads = []; // {axes, lock, btns: [{b, id, sg}], mid}
// RA/DEC jog on any v0.20 or older Motus; AZ/ALT only with the v0.20 hold run.
const canHold = (id) => link.up && !L.moving() && L.axis(id) && (id < 2 || angles);
// A pad in box. axes: the ones it offers (the others grey in place); lock(): true while the host page wants it still.
export function mountPad(box, opts = {}) {
  const p = { axes: opts.axes || [0, 1, 2, 4], lock: opts.lock || (() => false), btns: [], mid: null };
  box.replaceChildren(...PAD.map((c) => {
    if (!c) return (p.mid = el("div", { class: "mid", "aria-live": "polite" }));
    const [id, sg] = c, b = el("button", { type: "button" }, el("span", { class: "ax" }, NAMES[id]), el("span", { class: "sg" }, sign(sg)));
    p.btns.push({ b, id, sg });
    holdable(b, () => startHold(b, id, sg));
    return b;
  }));
  pads.push(p);
  renderPads();
}
// Every pad and speed bar, wherever its page is (the buttons stay; only disabled and the classes change).
export function renderPads() {
  for (const p of pads) {
    let on = null;
    for (const x of p.btns) {
      const mine = !!held && held.btn === x.b;
      if (mine) on = x;
      x.b.disabled = held ? !mine : !p.axes.includes(x.id) || p.lock() || !canHold(x.id); // a held button stays enabled
      x.b.classList.toggle("held", mine);
    }
    p.mid.textContent = (on ? NAMES[on.id] + " " + sign(on.sg) + " / " : "") + t(RATE_KEYS[rate]);
    p.mid.classList.toggle("on", !!on);
  }
  for (const box of speeds) {
    box.setAttribute("aria-label", t("adSpeed"));
    [...box.children].forEach((b, i) => {
      b.textContent = t(RATE_KEYS[i]);
      b.classList.toggle("on", i === rate);
      b.setAttribute("aria-pressed", String(i === rate));
      b.disabled = !!held; // the run keeps the speed it started with
    });
  }
}
function startHold(btn, id, sg) {
  if (watching()) return; // a watching phone holds nothing: its release (:Qe#...) would stop the controlling phone's move
  // m15: while Motus's LCD moves (the banner), the pad starts nothing, so its release sends no :Qe# that would cut the
  // LCD's GoTo. The focuser (id 3) is Iris's motor and stays.
  if (id !== 3 && S.xu && S.xu.lcd) return;
  const plan = holdPlan(id, sg, rate), h = { btn, plan };
  held = h;
  say(NAMES[id], "");
  holdActive(plan.stops);
  for (const c of plan.start) {
    const r = send(c);
    // :XCR "0" refused (at the limit, not fitted, driver), "" a v0.19 Motus: nothing runs, the slot frees. No reply (null)
    // with the link up: it may run, so the slot stays until the release sends :XSQ.
    if (c.startsWith(":XCR")) r.then((x) => {
      if (x === "1" || x === null || held !== h) return; // this press's reply only (not a newer press of the same square)
      held = null;
      holdActive(null);
      say(NAMES[id], x === "" ? "adOldMotus" : "refused");
      renderAll();
    });
  }
  renderAll();
}
// stop() drops a start still queued in the page, so the release never overtakes it; it stays owed until it is proven
// sent, so holdActive(null) cannot lose it.
function release() {
  if (!held) return;
  const h = held;
  held = null;
  holdActive(null);
  h.plan.stops.forEach((c) => stop(c));
  h.plan.after.forEach((c) => send(c)); // back to the full rate (:RS#, :F4#) for step moves, Go to and autofocus
  renderAll();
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
mountPad($("adPad"));
mountSpeed($("adRate"));
holdable($("fcIn"), () => startHold($("fcIn"), 3, -1));
holdable($("fcOut"), () => startHold($("fcOut"), 3, 1));
addEventListener("blur", release);
on("hide", release);
on("stop", () => {
  held = null;
  holdActive(null);
  renderAll();
});
on("page", release); // a held run lives on its page and sub-tab only
// lx.js has made the held run's stop owed for the reconnect (it stays owed until proven sent, then never again).
onLink((up) => {
  if (!up && held) {
    held = null;
    holdActive(null);
  }
  renderAll();
});

// ---- focuser (Iris: GET/POST /api/focus) ----
async function loadFocus() {
  showFocus(await getJson("/api/focus"));
}
function showFocus(f) {
  const had = !!focus;
  focus = f && typeof f.pos === "number" ? f : null;
  if (S.page !== "adjust" && !focusMoving()) wantPush("focus", false);
  emit("focus");
  if (had !== !!focus || S.page === "adjust") renderAll();
  camAfShown();
}
function renderFocus() {
  $("fcPos").textContent = focus.pos + " / " + focus.max + (focus.moving ? " → " + focus.target : "");
  $("fcTarget").max = focus.max;
  if (document.activeElement !== $("fcBacklash")) $("fcBacklash").value = focus.backlash ?? 0;
  for (const [id, k] of [["fcTurn", "turnSteps"], ["fcGear", "gear"], ["fcMmTurn", "mmTurn"]])
    if (document.activeElement !== $(id) && typeof focus[k] === "number") $(id).value = focus[k];
  if (focus.moving) $("adMinus").disabled = $("adPlus").disabled = true;
  renderAf();
}
$("fcTo").onsubmit = async (e) => {
  e.preventDefault();
  const n = parseInt($("fcTarget").value, 10);
  if (isNaN(n)) return;
  await send(":F4#"); // the full rate: a Step move or a hold at a slower speed leaves the motor's one rate there
  const r = await postJson("/api/focus", { to: n });
  say(NAMES[3], r.j.ok ? "" : "fail", r.j.error ?? r.status);
  loadFocus();
};
$("fcBacklash").onchange = async (e) => {
  const n = parseInt(e.target.value, 10);
  if (!(n >= 0 && n <= 2000)) return say("fcBacklash", "invalidNum");
  const r = await postJson("/api/focus", { backlash: n });
  say("fcBacklash", r.j.ok ? "" : "fail", r.j.error ?? r.status);
  loadFocus();
};
// The focuser in mm (v0.20): stored on Iris, which hands the LCD its half steps per mm.
for (const [id, k, int] of [["fcTurn", "turnSteps", true], ["fcGear", "gear", false], ["fcMmTurn", "mmTurn", false]]) {
  $(id).onchange = async (e) => {
    const n = int ? parseInt(e.target.value, 10) : parseFloat(e.target.value);
    if (!(n >= (int ? 1 : 0.01) && n <= (int ? 100000 : 1000))) return say(id, "invalidNum"); // the field's id is its label's text key
    const r = await postJson("/api/focus", { [k]: int ? n : Math.round(n * 100) / 100 });
    say(id, r.j.ok ? "" : "fail", r.j.error ?? r.status);
    loadFocus();
  };
}
$("fcZero").onclick = async () => {
  if (!(await ask(t("fcZeroAsk"), t("fcZero")))) return;
  const r = await postJson("/api/focus", { zero: true });
  say("fcZero", r.j.ok ? "" : "fail", r.j.error ?? r.status);
  loadFocus();
};

// ---- autofocus (Iris: /api/focus/auto) ----
// One block (#afBox) for Adjust's Focus section and the Camera page's card (eyepiece, with an Iris focuser): moved to the
// page shown, so its ids stay single.
function placeAf() {
  const home = S.page === "camera" ? $("camAf") : $("adAf");
  if ($("afBox").parentNode !== home) home.append($("afBox"));
  camAfShown();
}
// The Camera page's card: with an Iris focuser, at the eyepiece only (the finder's focus is fixed).
function camAfShown() {
  $("camAf").hidden = !focus || (getOptics() || {}).position === "finder";
}
on("optics", camAfShown);
$("afForm").onsubmit = async (e) => {
  e.preventDefault();
  // Range and step from Align > Camera and focus settings; empty = Auto (Iris: from the focal ratio).
  const body = { start: true }, rs = $("alAfRange").value.trim(), ss = $("alAfStep").value.trim();
  if (rs !== "") body.range = +rs;
  if (ss !== "") body.step = +ss;
  const ok = (v) => v === undefined || (Number.isInteger(v) && v >= 1 && v <= 100000);
  if (!ok(body.range) || !ok(body.step) || (body.range && body.step && body.step > body.range)) return notify("afTitle", t("afInvalid"));
  notify("afTitle", "");
  const cam = S.page === "camera";
  if (cam) await autofocusView(true); // its frames are the live view's: the Frame loop gives the camera up
  await send(":F4#"); // as Go to
  const m = stopMark(), r = await postJson("/api/focus/auto", body);
  if (r.j.ok) runStart("af", m);
  else notify("afTitle", afErr(r.j.error ?? r.status));
  if (cam && !r.j.ok) autofocusView(false);
  loadAf();
};
$("afStop").onclick = async () => {
  runOwn("af");
  const r = await postJson("/api/focus/auto", { stop: true });
  if (!r.j.ok) runOwn("af", false);
  notify("afTitle", r.j.ok ? "" : afErr(r.j.error ?? r.status));
  loadAf();
};
// Iris codes for the autofocus (POST errors and the run's error) -> text.
const AF_ERR = { invalid: "afInvalid", busy: "afBusy", off: "afOff", nocam: "afNocam", stopped: "afStopped",
  interrupted: "afInterrupted", nostar: "afNostar", saturated: "afSaturated", nominimum: "afNominimum", frame: "afFrame" };
const afErr = (code) => (AF_ERR[code] ? t(AF_ERR[code]) : t("fail", code));
async function loadAf() {
  clearTimeout(afPoll);
  const asked = performance.now();
  try {
    const r = await fetchApi("/api/focus/auto", { cache: "no-store" });
    const j = await r.json().catch(() => null);
    af = r.ok ? j : j && j.error === "off" ? { state: "off" } : null; // 503 off: focus is off on Iris
  } catch (e) {
    af = null;
  }
  renderAf();
  const going = !!af && af.state === "running", end = af && !going && runEnd("af", asked);
  if (end) {
    if (af.state === "done") notify("afTitle", [t("af_done"), af.best != null ? t("afBest", af.best) : ""].filter(Boolean).join(" · "), true);
    else if (af.error && !end.own) notify("afTitle", afErr(af.error));
    if (!["adjust", "camera"].includes(S.page)) wantPush("af", false);
  }
  if (going ? !pushed("af") && (runOpen("af") || ["adjust", "camera"].includes(S.page)) : runOpen("af")) afPoll = setTimeout(loadAf, 1000);
}
// Iris's pushes while the Adjust page is open: the GET bodies (503 "off" bodies included).
on("push:focus", showFocus);
on("push:af", (j) => {
  af = j && j.error === "off" ? { state: "off" } : j && typeof j.state === "string" ? j : null;
  renderAf();
  if (runOpen("af") && !(af && af.state === "running")) loadAf(); // its end is read from an answer asked for now, not from a push
});
function renderAf() {
  const running = !!af && af.state === "running";
  if (running && !S.autoRun && !watching()) runSeen("af"); // the Align run says its own end
  S.af = af; // the Camera page holds its Frame loop off while a run goes (cam.js)
  emit("af");
  $("afStart").disabled = running || (!!af && af.state === "off");
  $("afStop").disabled = !running;
  $("afState").textContent = !af ? "" : af.state === "off" ? t("afOff") :
    t("af_" + af.state) + (af.best != null ? " · " + t("afBest", af.best) : "") + (af.error ? " · " + afErr(af.error) : "") +
    (running ? " · " + t("afSamples", (af.samples || []).length) : "");
  $("afState").hidden = !$("afState").textContent; // its "?" (the curve's help) rides on this line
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

// ---- Home ----
const clears = (k) => t(k) + (S.xu && S.xu.synced ? " " + t("clearsSync") : "");
// Set home for all, as the LCD's Set home all. v0.20 Motus: every axis (Focus
// included, its counter kept), "1"/"0"; an older Motus answers "" to it: RA/DEC and AZ/ALT as before.
$("adSetAll").onclick = async () => {
  const sayKey = (k) => say("adHomeAll", k);
  if (!(await ask(clears("askHomeAll"), t("adHomeAll")))) return;
  if (!L.idle()) return sayKey("homeStopFirst"); // tracking or moving: :XHPA# would answer 0 (the LCD's rule)
  const r = await send(":XHPA#");
  if (r === "1" || r === "0") return sayKey(r === "1" ? "done2" : "refused");
  const altAz = [2, 4].some((id) => S.steps[id] && S.steps[id].fitted);
  const a = (await send(":SHP#")) === "1", b = !altAz || (await send(":hZ#")) === "1";
  sayKey(a && b ? "done2" : "refused");
};
$("adHomeAx").onclick = async () => {
  const id = axis, nm = NAMES[id];
  const q = t("askHomeAx", nm) + (id < 2 && S.xu && S.xu.synced ? " " + t("clearsSync") : ""); // RA/DEC drop a Sync
  if (!(await ask(q, t("adHomeAx", nm)))) return;
  if (!L.idle()) return say(t("adHomeAx", nm), "homeStopFirst");
  const r = await send(":XHP" + id + "#"); // "1" set, "0" refused, "" a v0.19 Motus (no per-axis home)
  say(t("adHomeAx", nm), r === "1" ? "done2" : r === "" ? "adOldMotus" : "refused");
};
$("adGoHome").onclick = async () => {
  const no = watching() ? refusedText() : lockText(true); // :hP# has no reply: Iris drops a watching phone's, Motus (v0.20) a locked one
  notify("adGoHome", no);
  if (no) return;
  if (!(await ask(t("askGoHome"), t("adGoHome")))) return;
  await send(":hP#"); // silent: the LCD's Go home (ends idle at the markers); :XU and the bar show Homing
};

on("page", (p) => {
  wantPush("focus", p === "adjust" || focusMoving());
  wantPush("af", p === "adjust" || p === "camera" || runOpen("af"));
  placeAf();
  if (p === "camera") loadFocus().then(loadAf);
  clearInterval(focusPoll);
  focusPoll = setInterval(() => {
    if (!document.hidden && (p === "adjust" ? irisFocus() || sub === "hold" : focusMoving()) && !pushed("focus")) loadFocus();
  }, 1000);
  if (p !== "adjust") return;
  loadFocus().then(loadAf);
  renderAdjust();
  pollPos();
});
on("lang", renderAll);
