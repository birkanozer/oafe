// Camera page: the Imaging session card and the Last stack card (POST/GET /api/cam/session: long RAW exposures to the
// card, stacked on Iris; GET/POST /api/cam/darks: the Frame presets list and its master darks). A session is a Frame
// preset (exposure x gain from the darks list, "· no dark yet" from its check marks), Auto x2/x4 (a probe frame
// locks the exposure) or Advanced (any exposure, frames, gain, target). Before a preset without a dark the dark box
// offers to make it; after Auto or Advanced Iris's darkAdvice offers it. Moon (x1, m23): Iris meters the disc
// at the start and shoots 50 or 100 frames (1 from the camera button); no dark, no dither. The last choice is kept per phone. When the
// mount's target is an object the active optics preset can reach (point.js planFor, m22), its ready-made session is the
// picker's first option: a Custom body with the plan's frames, dither on over 20 frames, through the same dark box.
import { t, errText, getLang, framesText } from "./text.js";
import { getOptics } from "./optics.js";
import { $, notify, S, on, emit, el, ask, getJson, postJson, stopMark, stopped, sleep, runFile, runTarget, runAuto, fetchBlob, darkCheck, runStart, runOpen, runEnd, stopCam } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import { stopLoop, holdLoop, closeSet, utcNow, sesBusy, targetOf } from "./cam.js";
import { watching } from "./prime.js";
import { commonName } from "./catalog.js";
import { openView, savesByShare } from "./images.js";
import { planFor, HINT, dur } from "./point.js";
import { PLAN, pairsOf, fitsCard, haveOf as marksOf } from "./reachplan.js";

let ses = null, darks = null, cam = null, timer = 0, said = null, custom = null, checked = "";
const kMoonRefusals = ["nomoon", "moonedge", "moonbig"];
const msText = (s) => +(s * 1000).toPrecision(3); // seconds as milliseconds, 3 digits: 0.00455 -> 4.55
const darkRunning = () => !!ses && ses.pairs > 0;
const sesRunning = () => !!ses && (["metering", "exposing", "saving"].includes(ses.state) || darkRunning());
const minutes = (secs) => Math.max(1, Math.ceil(secs / 60));
// Session estimate (m01 bench): a frame takes max(exposure, save + calibration, ~4.7 s with a master dark), the stack
// 50 s + 5 s a frame, the RAW setup, master prep and settle ~70 s. Dark runs: core/Darks.
const kFrameMinS = 4.7, kStackFrameS = 5, kFixedS = 70 + 50, kMoonFrameS = 1.3; // a Moon frame: save only, no master
const gbOf = (n) => Math.max(0.1, (n * 2.4) / 1000).toFixed(1); // 2.4 MB per binned RAW frame
const store = (k, v) => { try { localStorage.setItem(k, v); } catch (e) { /* not kept */ } };
const stored = (k) => { try { return localStorage.getItem(k); } catch (e) { return null; } };

// ---- Frame preset picker: the ready-made session, the darks list's pairs, then Auto x2/x4 ----
// The master dark marks of {exp, gain}: true, false, null (not known).
const haveOf = (exp, gain) => marksOf(pairsOf(darks && darks.pairs), darks && darks.chk && darks.chk.have, exp, gain);
// The target's ready-made session ({plan..., id}) when it has one, else null.
function readyOf() {
  const tg = targetOf(), p = tg && tg.id && darks ? planFor(tg, pairsOf(darks.pairs)) : null;
  return p && { ...p, id: tg.id };
}
const readyChoice = (r) => ({ kind: "ready", exp: r.exp, gain: r.gain, count: r.frames, target: r.id, have: haveOf(r.exp, r.gain), plan: r });
// Moon (x1): off when the active preset's field is too small for the disc (34' + margins); no optics set: on (Iris decides).
const kMoonField = 40;
const moonOff = () => { const o = getOptics(), s = o && o.fovW > 0 ? Math.min(o.fovW, o.fovH) * 60 : 0; return s && s < kMoonField ? o : null; };
const isMoon = () => $("sesPreset").value === "m:1";
const readyVal = (r) => "r:" + r.id + ":" + r.exp + "x" + r.gain + "x" + r.frames;
let readySeen = "", readyId = ""; // the ready option last offered; its target: a new target's is picked once (Start is the one tap)
function fillPresets() {
  const sel = $("sesPreset"), pairs = pairsOf(darks && darks.pairs), r = readyOf();
  const opts = pairs.map((p) => el("option", { value: "p:" + p.exp + "x" + p.gain },
    t("sesPresetOpt", p.exp, p.gain) + (haveOf(p.exp, p.gain) === false ? t("sesNoDark") : "")));
  if (r) opts.unshift(el("option", { value: readyVal(r) }, t("sesReady", r.id, r.exp, r.gain, r.frames) + (haveOf(r.exp, r.gain) === false ? t("sesNoDark") : "")));
  for (const g of [2, 4]) opts.push(el("option", { value: "a:" + g }, t("sesAuto", g)));
  const off = moonOff();
  opts.push(el("option", { value: "m:1", disabled: !!off }, off ? t("sesMoonSmall", Math.round(off.fovW * 60), Math.round(off.fovH * 60)) : t("sesMoon")));
  let cur = sel.value.startsWith("r:") ? "" : sel.value; // a ready option gone: back to the stored choice
  if (off && cur === "m:1") cur = "";
  const want = r && (r.id !== readyId || sel.value.startsWith("r:")) ? readyVal(r) : cur || stored("oac-ses-preset");
  readySeen = (r ? readyVal(r) : "") + (off ? "!" : "");
  readyId = r ? r.id : "";
  sel.replaceChildren(...opts);
  sel.value = want;
  if (sel.selectedIndex < 0 || sel.options[sel.selectedIndex].disabled) sel.selectedIndex = 0; // a stored choice no longer in the list: the first option
  syncShots();
}
// The Shots list follows the choice: 10 / 20 for light sessions, 50 / 100 for the Moon, each kept apart.
function syncShots() {
  const sel = $("sesShots"), m = isMoon(), vs = m ? ["50", "100"] : ["10", "20"];
  if (sel.dataset.m === String(m)) return;
  sel.dataset.m = String(m);
  sel.replaceChildren(...vs.map((v) => el("option", { value: v }, v)));
  sel.value = stored(m ? "oac-ses-moonshots" : "oac-ses-shots") === vs[1] ? vs[1] : vs[0];
  $("sesPreset").dataset.help = m ? "help_sesMoon" : "help_sesPreset";
}
syncShots();
// Dither between frames (v0.22, off by default): Iris's guider moves the star after every 3rd frame. Made here, so
// the card's markup stays as it is.
const dither = el("input", { id: "sesDither", type: "checkbox" });
dither.checked = stored("oac-ses-dither") === "1";
dither.onchange = () => store("oac-ses-dither", dither.checked ? "1" : "0");
$("sesLine").before(el("label", { class: "inline", "data-help": "help_sesDither" }, dither, " ", el("span", { "data-t": "sesDither" }, t("sesDither"))));
$("sesPreset").onchange = (e) => { if (!e.target.value.startsWith("r:")) store("oac-ses-preset", e.target.value); syncShots(); line(); };
$("sesShots").onchange = (e) => { store(isMoon() ? "oac-ses-moonshots" : "oac-ses-shots", e.target.value); line(); };

// The chosen session: {kind: "preset"|"ready"|"auto"|"moon"|"custom", exp, gain, count, target, have}; ready: plan too.
function choice() {
  const tg = targetOf(), target = tg ? tg.id : "";
  if (custom) return { kind: "custom", ...custom, target: custom.target || target };
  const v = $("sesPreset").value || "", count = +$("sesShots").value;
  if (v.startsWith("a:")) return { kind: "auto", gain: +v.slice(2), count, target };
  if (v === "m:1") return { kind: "moon", gain: 1, count };
  const r = v.startsWith("r:") ? readyOf() : null;
  if (r) return readyChoice(r);
  // a ready option whose plan is gone (until the next refill): the first preset
  const [exp, gain] = v.startsWith("r:") ? [(pairsOf(darks.pairs)[0] || {}).exp, (pairsOf(darks.pairs)[0] || {}).gain] : v.slice(2).split("x").map(Number);
  return { kind: "preset", exp, gain, count, target, have: haveOf(exp, gain) };
}

// More than kLongFrames frames: the shooting and stacking time and the card space first. True = start.
const kLongFrames = 200;
export const longOk = (c) => c.count <= kLongFrames ||
  ask(t("sesLongAsk", c.count, dur(c.count * Math.max(c.exp, kFrameMinS)), dur(PLAN.stackS + c.count * kStackFrameS), gbOf(c.count)), t("sesStart"));

function line() {
  if (!darks) return void ($("sesLine").textContent = "", $("sesStart").textContent = t("sesStart"));
  const c = choice(), min = c.exp ? minutes(c.count * (Math.max(c.exp, kFrameMinS) + kStackFrameS) + kFixedS) : 0;
  $("sesPick").hidden = !!custom;
  $("sesShots").closest("label").hidden = c.kind === "ready"; // the plan sets frames and dither
  dither.closest("label").hidden = c.kind === "ready" || c.kind === "moon"; // the Moon is never dithered
  $("sesCustom").hidden = !custom;
  // The Start button says what it starts: "Start: 10 s, x2, 20 frames".
  const what = c.kind === "auto" ? t("sesAuto", c.gain) : c.kind === "moon" ? t("sesMoon") : c.exp ? c.exp + " s, x" + c.gain : "";
  $("sesStart").textContent = what ? t("sesStartWith", what + ", " + framesText(c.count)) : t("sesStart");
  if (custom) $("sesCustomText").textContent = t("sesCustomLine", c.exp, c.gain, c.count) + (c.target ? " · " + c.target : "");
  $("sesLine").textContent =
    c.kind === "moon" ? t("sesSumMoon", minutes(c.count * (kMoonFrameS + kStackFrameS) + kFixedS), gbOf(c.count))
    : c.kind === "auto" ? t("sesSumAuto", minutes(c.count * (20 + kStackFrameS) + kFixedS + 5)) // its 20 s worst case, + 5 s probe
    : c.kind === "custom" ? t("sesSumCustom", min, gbOf(c.count))
    : c.kind === "ready" ? [c.have === null ? "" : t(c.have ? "sesDarkReady" : "sesDarkMissing"), t("sesSumTime", min, gbOf(c.count)),
      c.plan.capped ? t("ptCapped", Math.floor(c.plan.snr)) : "", c.plan.hint ? t(HINT[c.plan.hint]) : "",
      t("ptEst", PLAN.label)].filter(Boolean).join(" · ")
    : (c.have === null ? "" : t(c.have ? "sesDarkReady" : "sesDarkMissing") + " · ") + t("sesSumTime", min, gbOf(c.count));
}

// ---- Render ----
function render() {
  const run = sesRunning(), busy = sesBusy(), ok = !!cam && cam.ok;
  $("sesForm").hidden = busy;
  $("sesRun").hidden = !busy;
  $("sesStart").hidden = $("sesAdv").hidden = busy;
  $("sesStart").disabled = $("sesQuick").disabled = !ok || !darks;
  $("sesQuick").hidden = $("sesStart").hidden || $("camEye").hidden; // the top shortcut mirrors Start (cam.js hides it too for the finder layout)
  $("sesStop").hidden = !busy; // also while stacking: a stop ends the stack (the frames stay)
  line();
  if (!ses) return;
  const id = ses.id, n = ses.count, k = ses.done, moon = ses.mode === "moon";
  if (busy) {
    $("sesState").textContent =
      darkRunning() ? (ses.pair === 0 ? t("darkStarting")
        : ses.state === "exposing" || ses.state === "saving" ? t("darkProgress", ses.pair, ses.pairs, ses.exp, ses.gain, k + 1, n)
        : ses.state === "stacking" ? t("darkStacking", ses.pair, ses.pairs) : t("darkNext", ses.pair, ses.pairs))
      : ses.state === "metering" ? t(moon ? "sesMeteringMoon" : "sesMetering")
      : moon && (ses.state === "exposing" || ses.state === "saving") ? t("sesMoonRun", msText(ses.exp), k + 1, n) + (ses.skipped ? t("sesMoonSkipped", ses.skipped) : "")
      : ses.state === "exposing" ? t("sesExposing", id, k + 1, n)
      : ses.state === "saving" ? t("sesSaving", id, k + 1, n)
      : t("sesStacking", id, framesText(k || ses.stacked));
    $("sesBar").max = n || 1;
    $("sesBar").value = ses.state === "stacking" ? n || 1 : k;
    $("sesSub").textContent = ses.exp > 0 && ses.state !== "stacking" ? t("sesLeft", minutes((n - k) * (moon ? kMoonFrameS : ses.exp + 2))) : "";
    // More than ~1 % of the last frame at 250 ADU or more (Iris says "over"): shorter exposure or less gain.
    $("sesOver").textContent = run && ses.over ? t("sesOver", ses.sat.toFixed(1)) : "";
  }
  // a Moon refusal (nothing was shot or written) is said as it is; a run that ended early with frames stacked (the
  // Moon lost, a frame or card error) is Done with the reason
  $("sesMsg").textContent = busy || said === id ? "" : endText(ses); // an end its alert has said is not said again
  renderStack();
}
const endText = (s) => s.state === "done" ? (s.error ? errText(s.error) : "")
  : s.state !== "failed" ? "" : kMoonRefusals.includes(s.error) ? errText(s.error) : t("sesFailed", s.id, errText(s.error), s.done);
// The end of a session, dark run or re-stack this page started or saw running (ui.js's rule), said on whatever page is in
// front. Not the Sky test's own runs (bench.js); a watching phone only sees the card.
const followTill = {}; // kind -> until when an own start is followed here: a run can be over before the job list shows it
const following = new Set();
async function readEnd(kind) {
  if (following.has(kind)) return;
  following.add(kind);
  while (runOpen(kind)) {
    const asked = performance.now(), s = await getJson(kind === "dark" ? "/api/cam/darks" : "/api/cam/session");
    if (watching() || (s && kind !== "dark" && s.pairs > 0)) runEnd(kind, Infinity); // a dark run took the status over
    else if (s && !["running", "metering", "exposing", "saving", "stacking"].includes(s.state)) {
      const run = runEnd(kind, asked);
      if (run) sayEnd(kind, s, run.own);
    } else if (s && asked > (followTill[kind] || 0)) break; // the list tells when it is over
    if (runOpen(kind)) await sleep(1500);
  }
  following.delete(kind);
}
function follow(kind, m) {
  runStart(kind, m);
  followTill[kind] = performance.now() + 8000;
  readEnd(kind);
}
on("jobend", (kind) => {
  followTill[kind] = performance.now() + 8000; // an answer that still says "going" was asked for before the end: ask again
  readEnd(kind);
});
on("restack", () => follow("restack"));
function sayEnd(kind, s, own) {
  const ok = s.state === "stopped" || (s.state === "done" && !s.error), quiet = s.state === "idle" || (own && s.error === "stopped");
  if (kind !== "dark") {
    if (kind === "light" && runTarget(s.id) === "BENCH-NPS1") return;
    if (!quiet) said = s.id;
    if (ses && S.page === "camera") update(s);
  }
  if (quiet) return;
  if (kind === "dark") notify("jobDark", s.state === "done" ? t("darkDone", s.made, s.skipped) : ok ? t("darkStopped", s.made) : t("darkFailed", s.made, errText(s.error)), ok);
  else if (kind === "restack") notify("imRestack", ok ? t("imRestacked") : t("fail", errText(s.error || s.state)), ok);
  else notify("sesTitle", endText(s) || t("done2"), ok);
}

// The last finished light session: what, where, its stack and files under it (every other one: Images).
let stackKey = "", stackUrl = "";
// The stack JPEG in the page limiter's long lane (its body holds a socket; 10 min: a big stack on weak WiFi takes minutes),
// unless a newer session came meanwhile.
function showStack(path, key) {
  if (stackUrl) URL.revokeObjectURL(stackUrl);
  stackUrl = "";
  $("sesImg").removeAttribute("src");
  if (!path) return;
  fetchBlob("/api/cam/file?path=" + encodeURIComponent(path), 600000, undefined, true).then((u) => {
    if (u && key !== stackKey) URL.revokeObjectURL(u);
    else if (u) $("sesImg").src = stackUrl = u;
  }).catch((e) => { if (e && e.name === "AbortError" && key === stackKey) stackKey = ""; }); // STOP, another page: the next render fetches it again
}
function renderStack() {
  const end = ses.state === "done" || ses.state === "failed", dir = ses.dir || "";
  if (!end || !dir || !(ses.done > 0) || /\/DARKRUNS\/|^OAC\/DARKS\/RUNS\//.test(dir)) return; // kept as it was while the next one runs
  const key = [dir, ses.done, ses.stack, ses.fits, ses.exp, ses.gain].join("|");
  if (key === stackKey) return;
  stackKey = key;
  const tgt = runTarget(ses.id); // NT (no target) reads back as ""
  const moon = ses.mode === "moon";
  const name = moon ? t("sesMoonName") : S.goto && S.goto.id && S.goto.id === tgt ? S.goto.label : commonName(tgt, getLang()) || tgt || t("fsNoTarget");
  $("lsState").replaceChildren(el("b", null, name), " · " + (moon ? t("stLineMoon", msText(ses.exp), framesText(ses.done))
    : t(runAuto(ses.id) ? "stLineAuto" : "stLine", ses.exp, ses.gain, framesText(ses.done))), el("br"),
    el("span", { class: "path" }, "/" + dir + "/"));
  showStack(ses.stack, key);
  const link = (path, label) => el("a", { href: "/api/cam/file?path=" + encodeURIComponent(path), download: path.split("/").pop() }, label);
  $("sesFiles").replaceChildren(...[ses.stack && (savesByShare(ses.stack)
    ? el("button", { type: "button", onclick: () => openView(ses.stack) }, t("sesStackJpg")) : link(ses.stack, t("sesStackJpg"))), ses.fits && link(ses.fits, t("sesStackFits")),
    link(dir + "/" + runFile(ses.id, "txt"), "session.txt")].filter(Boolean));
  $("lsCard").hidden = false;
}

async function load() {
  [ses, darks] = await Promise.all([getJson("/api/cam/session"), getJson("/api/cam/darks")]);
  S.ses = ses;
  S.sesReady = !!darks; // the camera button needs the card's choice (cam.js)
  if (darks) fillPresets();
  render();
  emit("ses", ses);
  // The "no dark yet" marks need one check of the card after a list change (or an Iris boot): Iris's own task.
  if (darks && darks.chk && (darks.chk.have || "").length !== pairsOf(darks.pairs).length && checked !== darks.pairs) {
    checked = darks.pairs;
    if (await darkCheck(null)) {
      darks = (await getJson("/api/cam/darks")) || darks;
      fillPresets();
      render();
    }
  }
}

// ---- Dark frames: the box before a preset without a dark, and the advice after Auto / Advanced ----
// darkLater {exp, gain} (Later in the dark box) or {advice: true} (Auto, Advanced: Iris's darkAdvice), kept over a
// reload; "seen" once its session was seen running, with that session's id (Auto has none while metering), so only
// that session's end answers it: the status of the session before it, or of a later one, never does.
let darkLater = null, lightAfterDark = null;
try { darkLater = JSON.parse(stored("oac-darklater")); } catch (e) { /* none */ }
const keepLater = (v) => {
  darkLater = v;
  try { v ? localStorage.setItem("oac-darklater", JSON.stringify(v)) : localStorage.removeItem("oac-darklater"); } catch (e) { /* not kept */ }
};

// `light`: the session request that starts once this run is done (the "make it now" choice), else null. True when it started.
let darkWatch = false; // a start was accepted and its run not seen to end yet (a run can end before the page sees it)
async function runDarks(pair, light = null) {
  notify("jobDark", "");
  lightAfterDark = light;
  await stopLoop();
  const r = await postJson("/api/cam/darks", { start: true, ...pair, time: utcNow() }); // the time names the dark runs
  if (r.status !== 202) {
    holdLoop(0); // the Frame view comes back
    lightAfterDark = null;
    notify("jobDark", t("fail", errText(r.j.error ?? r.status)));
  } else {
    darkWatch = true;
    follow("dark");
  }
  if (S.page === "camera") setTimeout(load, 500);
  return r.status === 202;
}

// Settings › Camera's Create dark frames: every Frame preset without a master dark, after the lens-cap confirm. Its
// progress shows there (camset.js) and on the Camera page's session card.
export async function makeDarks(frames) {
  notify("jobDark", "");
  const c = await darkCheck(null);
  if (!c) return notify("jobDark", t("fail", errText("timeout")));
  if (!c.todo) return notify("jobDark", t("darkAllThere", c.skip), true);
  const q = t("darkAsk", c.todo, minutes(c.secs), gbOf(c.todo * frames)) + (c.skip ? t("darkAskSkip", c.skip) : "");
  if (await ask(q, t("darkCapOn"))) await runDarks(null);
}

// The Sky test's missing master darks (the test's own pairs, hw/Darks "bench"; c: its darkCheck answer), after the
// lens-cap confirm. Its progress shows on the session card as any dark run.
export async function benchDarks(test, c) {
  if (await ask(t("bnDarkAsk", c.todo, minutes(c.secs)), t("darkCapOn"))) await runDarks({ bench: test });
}

// A dark run ended (the session status lost "pairs"): what waits for it ("jobend" says how it went).
let darkEnding = false;
async function darkEnded() {
  if (darkEnding) return;
  darkEnding = true;
  try {
    const d = (await getJson("/api/cam/darks")) || darks;
    if (!d || d.state === "running") return; // not over yet: the next status asks again
    darks = d;
    fillPresets();
    darkWatch = false;
    const light = lightAfterDark;
    lightAfterDark = null;
    if (light && d.state === "done" && (await ask(t("darkThenLight"), t("sesStart")))) startSession({ ...light, time: utcNow() });
  } finally {
    darkEnding = false;
  }
}

// After a session: the dark for {exp, gain}, with the cap on. A check that gets no answer (409, timeout) keeps the
// offer for one more try at the next status; one ask at a time (statuses keep coming meanwhile).
let laterAsking = false;
async function darkLaterAsk(d) {
  if (laterAsking) return;
  laterAsking = true;
  try {
    const c = await darkCheck({ exp: d.exp, gain: d.gain });
    if (!c && darkLater && !darkLater.retried) return void keepLater({ ...darkLater, retried: true });
    keepLater(null);
    const m = stopMark();
    // The advice of a session with a temperature step names it, and which other master was subtracted (d.used: only when it differs).
    const used = d.used === "notemp" ? t("darkUsedNone") + " " : d.used ? t("darkUsedGap", d.used.slice(1) + " °C", d.gap) + " " : "";
    if (c && c.todo && (await ask(used + t(d.temp ? "darkLaterAskT" : "darkLaterAsk", d.exp, d.gain, minutes(c.secs), d.temp && d.temp.slice(1) + " °C"), t("darkCapOn"))) && !stopped(m))
      runDarks({ exp: d.exp, gain: d.gain });
  } finally {
    laterAsking = false;
  }
}

async function startSession(body) {
  notify("sesTitle", "");
  shotRun = false; // the camera button sets it again after its own start
  $("sesStart").disabled = $("sesQuick").disabled = true;
  await stopLoop(); // the Frame loop holds the camera
  const m = stopMark(), r = await postJson("/api/cam/session", body);
  if (r.status !== 202) {
    holdLoop(0);
    notify("sesTitle", t("fail", errText(r.j.error ?? r.status)));
  } else follow("light", m);
  setTimeout(load, 500);
  return r.status === 202;
}

// The target's common name for the session text: the built-in catalog's English one, else the GoTo's; only plain ASCII
// that says more than the id (Iris refuses anything else).
function nameOf(id) {
  const n = commonName(id, "en") || (id && S.goto && S.goto.id === id ? S.goto.name : "");
  return n && n !== id && /^[\x20-\x7e]{1,40}$/.test(n) && !/["\\]/.test(n) ? n : "";
}
// The session body for choice `c` with `count` frames.
const moonBody = (count) => ({ moon: true, count, time: utcNow(), tz: -new Date().getTimezoneOffset(), name: "Moon" }); // Iris sets gain 1 and the target
const bodyOf = (c, count) => c.kind === "moon" ? moonBody(count) : ({ ...(c.kind === "auto" ? { auto: true } : c.kind === "preset" ? { preset: true, exp: c.exp } : { exp: c.exp }),
  gain: c.gain, count, time: utcNow(), tz: -new Date().getTimezoneOffset(), // the session text's local times
  ...(c.target ? { target: c.target } : {}), ...(nameOf(c.target) ? { name: nameOf(c.target) } : {}),
  // a ready-made session dithers by its frame count (over 20), not by the stored checkbox
  ...(count > 1 && (c.kind === "ready" ? count > 20 : dither.checked) ? { dither: true } : {}) });
// NT (the name's) and FIELD (the FITS card's) both mean "no target" and are no target name, whatever it came from
const noTargetName = (s) => ["NT", "FIELD"].find((n) => (s || "").toUpperCase() === n);

$("sesStart").onclick = async () => {
  const c = choice();
  const reserved = noTargetName(c.target);
  if (reserved) return notify("sesTitle", t("sesTargetNt", reserved));
  if (c.kind === "moon") return void (await startSession(bodyOf(c, c.count))); // no dark box, no dark advice
  if (c.kind !== "preset" && c.kind !== "ready") return void ((await longOk(c)) && (await startSession(bodyOf(c, c.count))) && keepLater({ advice: true }));
  $("sesStart").disabled = $("sesQuick").disabled = true;
  if (!(await startWithDark(c))) render();
};
$("sesQuick").onclick = () => $("sesStart").click(); // the same handler, the same asks
// A preset or ready-made session c: for a ready-made one the card's free space first (a plan that does not fit is
// shortened, after a confirm; none fits: a note), then the dark box (make it now, later, or go without), then the
// start. True when the session started, "dark" when its dark run started first (the
// session follows it, after the uncap ask on the Camera page), false when nothing did; a STOP meanwhile starts nothing.
async function startWithDark(c) {
  const m = stopMark();
  if (c.kind === "ready") {
    const sd = await getJson("/api/sd"), fit = sd && sd.present ? fitsCard(c.plan, sd.freeMB) : null;
    if (fit && !fit.frames) return void notify("sesTitle", t("sesReadyFull"));
    if (fit && fit.shortened && !(await ask(t("sesReadyFit", fit.frames, c.count), t("sesStart")))) return false;
    if (fit) c.count = fit.frames;
  }
  if (!(await longOk(c))) return false;
  const body = bodyOf(c, c.count);
  // No master dark for this preset, or a check that got no answer (409, timeout: said, never skipped): make it now,
  // later, or go without.
  const chk = c.have ? { todo: 0 } : await darkCheck({ exp: c.exp, gain: c.gain });
  let later = false;
  if (!chk || chk.todo) {
    const a = chk ? await ask(t("darkNeed", c.exp, c.gain), t("darkNow", minutes(chk.secs)), t("darkLater"), t("darkSkip"))
      : await ask(t("darkChkFail", c.exp, c.gain), t("darkNowAny"), t("darkLater"), t("darkSkip"));
    if (a === true) return !stopped(m) && (await runDarks({ exp: c.exp, gain: c.gain }, body)) && "dark";
    if (a === "alt") later = true;
    else if (a !== "no") return false; // Escape, STOP or another box over it: nothing starts
  }
  if (stopped(m)) return false;
  const ok = await startSession(body);
  if (ok && later) keepLater({ exp: c.exp, gain: c.gain });
  return ok;
}
// The Arrived card's Start on Point (point.js, after this phone's GO): the target's ready-made session, as the picker's.
on("ready:start", async (done) => {
  darks = darks || (await getJson("/api/cam/darks"));
  const r = darks && readyOf();
  if (!r) return done(false);
  done(await startWithDark(readyChoice(r)));
});
// The camera button: a single shot is a light session of one frame with the card's choice (no dark box, no advice);
// it shows on the session card as any session.
let shooting = false; // a tap's start is under way (stopLoop can take seconds): a second tap starts nothing
let shotRun = false;  // the last start was a single shot: its status never takes up or answers a dark offer (update)
$("camSave").onclick = async () => {
  const c = darks && choice();
  if (!c || shooting) return;
  if (noTargetName(c.target)) return notify("sesTitle", t("sesTargetNt", noTargetName(c.target)));
  shooting = true;
  if (await startSession(bodyOf(c, 1))) shotRun = true;
  setTimeout(() => { shooting = false; }, 1500); // until the session status disables the button
};
$("sesStop").onclick = async () => {
  const r = await stopCam();
  notify("sesTitle", r.status === 200 ? "" : t("fail", errText(r.j.error ?? r.status)));
  setTimeout(load, 500);
};

// ---- Advanced: the custom form in an overlay ----
$("sesAdv").onclick = () => {
  closeSet(false);
  $("sesTarget").placeholder = (targetOf() || {}).id || "";
  $("sesAdvBox").hidden = false;
  $("sesExp").focus();
};
const advClose = () => {
  $("sesAdvBox").hidden = true;
  $("sesAdv").focus({ preventScroll: true });
};
$("sesAdvX").onclick = advClose;
document.addEventListener("keydown", (e) => { if (e.key === "Escape" && !$("sesAdvBox").hidden) advClose(); });
$("sesAdvOk").onclick = () => {
  const exp = +$("sesExp").value, count = +$("sesCount").value, gain = +$("sesGain").value, target = $("sesTarget").value.trim().toUpperCase();
  if (!(exp >= 0.01 && exp <= 26) || !Number.isInteger(count) || count < 1 || count > 999 ||
      !/^[A-Z0-9-]{0,16}$/.test(target))
    return notify("sesCustomT", t("sesInvalid"));
  if (noTargetName(target)) return notify("sesCustomT", t("sesTargetNt", noTargetName(target)));
  notify("sesCustomT", "");
  custom = { exp: Math.round(exp * 1000) / 1000, count, gain, target }; // ponytail: kept for this page visit only
  advClose();
  line();
};
$("sesBack").onclick = () => {
  custom = null;
  line();
};

// A new status (the 3 s poll, or Iris's push while this page is open).
function update(s2) {
  const wasDark = darkRunning();
  ses = s2;
  S.ses = ses;
  render();
  emit("ses", ses);
  const shot = shotRun && !!ses && ses.count === 1; // its status, running or ended, until the next start
  if ((wasDark || darkWatch) && !darkRunning()) darkEnded();
  else if (shot) return; // an earlier session's dark offer waits for that session, never for a shot
  else if (darkLater && ses && sesRunning() && !darkRunning() && (!darkLater.seen || (!darkLater.id && ses.id)))
    keepLater({ ...darkLater, seen: true, id: ses.id || "" });
  else if (darkLater && darkLater.seen && ses && ["done", "failed"].includes(ses.state)) {
    // Only that session's own end (the one this phone started), and only when it made all its frames: a failed or
    // cancelled one drops the offer. A status with no id, or another session's, leaves the offer as it is.
    if (!ses.id || ses.id !== darkLater.id) return;
    const whole = ses.state === "done" && ses.done === ses.count;
    if (!whole) keepLater(null);
    else if (darkLater.advice) ses.darkAdvice ? darkLaterAsk(ses.darkAdvice) : keepLater(null);
    else darkLaterAsk(darkLater);
  }
}
on("cam", (c) => { cam = c; if (S.page === "camera") render(); });
on("push:ses", (s2) => update(s2));
on("page", (p) => {
  clearInterval(timer);
  wantPush("ses", p === "camera");
  if (p !== "camera") return void ($("sesAdvBox").hidden = true);
  load();
  timer = setInterval(async () => {
    if (document.hidden || pushed("ses")) return;
    const s2 = await getJson("/api/cam/session");
    if (s2) update(s2);
  }, 3000);
});
on("show", () => { if (S.page === "camera") load(); });
on("render", line); // app.js render() resets data-t texts; Start has none, line() sets it
on("lang", () => { if (S.page === "camera") { stackKey = ""; if (darks) fillPresets(); render(); } });
// The ready-made option follows the target, the active preset and the object catalog (read on Point).
const refill = () => {
  if (S.page !== "camera" || !darks || sesBusy()) return;
  const r = readyOf();
  if ((r ? readyVal(r) : "") + (moonOff() ? "!" : "") !== readySeen) { fillPresets(); line(); }
};
on("xu", refill);
on("optics", refill);
on("reach", refill);
