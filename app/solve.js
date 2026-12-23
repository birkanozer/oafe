// Adjust > Align (#alSolve, adjust.js's third sub-tab): the automatic alignment. The readiness row (clock, site, home,
// stars, camera, tracking), the optics advice, one button for the whole run, its stages as a list, an optional test on a bright star, Solve and sync here, and the Camera and focus
// settings (empty = Auto: Iris chooses).
// The run: autofocus (POST /api/focus/auto, the focus motor only) from here, then Iris's own automatic alignment job
// (POST /api/cam/solve {"polar":true,"auto":true,"align":true}: solve at home, turn RA, solve again, correct ALT/AZ until
// under 3', Go home, DEC off the pole, solve, set the true home, Go home). Every mount move of the run is Iris's, so
// hw/Solve's STOP rules hold (any client's STOP, the LCD's STOP, a client's move). Both jobs carry a lease: they stop when
// this page stops reading their status (a phone that locks), and hiding the page (lock, app switch, close) stops them at once; another page of the app does not.
import { t, getLang, errText } from "./text.js";
import { link, send } from "./lx.js";
import { $, notify, S, L, on, emit, el, fillGrid, fmtDeg, getJson, postJson, stopMark, stopped, lockText, sleep, lingering, ask } from "./ui.js";
import { watching, refusedText } from "./prime.js";
import { wantPush } from "./push.js";
import * as A from "./astro.js";
import { BODIES, position, rank } from "./align.js";
import { MS_REPLY, setTarget } from "./point.js";
import { getOptics, useMeasured, presetName, post as postOptics } from "./optics.js";
import { utcNow } from "./cam.js";
import { adjustSub } from "./adjust.js";
import { confirmSite } from "./setup.js";

const shown = () => S.page === "adjust" && adjustSub() === "align"; // Adjust's Align tab is in front

let st = null; // GET /api/cam/solve
const status = () => st;
let job = ""; // what this page runs now: "run", "test", "sync" ("" none)
// The automatic run: m (stop mark), cur (the stage the page is in before Iris's job), linked (Iris's job
// started), af {state, text}, first {alt, az} (the first polar error), end "done"|"failed", at (failed stage), err.
let run = null;
let cat = null, cam = null, opt = null; // GET /api/catalog, /api/cam, /api/optics: the readiness row and the advice
let testMsg = ""; // the bright-star test: where it goes, then its result
let readyKey = "", idleTimer = 0;
const busy = () => !!st && ["exposing", "solving", "moving"].includes(st.state);
const amin = (v) => (v < 0 ? "−" : "") + Math.abs(v).toFixed(1) + "′";
const total = (a, z) => Math.hypot(a, z).toFixed(1) + "′";
const sgn = (m) => (m >= 0 ? "+" : "−") + (Math.abs(m) / 60).toFixed(2) + "°";
const AF_ERR = { nostar: "afNostar", saturated: "afSaturated", nominimum: "afNominimum", frame: "afFrame" };

// The Camera and focus settings: an empty field is Auto (left out of the POST: Iris chooses), a typed one is sent.
function camFields() {
  const out = {}, exp = $("slvExp").value.trim(), gain = $("slvGain").value.trim(), radius = +$("slvRadius").value;
  if (exp !== "") {
    if (!(+exp >= 0.01 && +exp <= 26)) return null;
    out.exp = Math.round(+exp * 1000) / 1000;
  }
  if (gain !== "") out.gain = +gain; // the dropdown's x1..x8; empty is Auto
  if (!(radius >= 0.5 && radius <= 10)) return null;
  out.radius = Math.round(radius * 10) / 10;
  return out;
}
function afFields() {
  const out = {}, r = $("alAfRange").value.trim(), s = $("alAfStep").value.trim();
  if (r !== "") {
    if (!Number.isInteger(+r) || +r < 1 || +r > 100000) return null;
    out.range = +r;
  }
  if (s !== "") {
    if (!Number.isInteger(+s) || +s < 1 || (out.range && +s > out.range)) return null;
    out.step = +s;
  }
  return out;
}

// ---- readiness ----
// [{k, ok, fix: text, or [label, action] (one tap fixes it), or [label, "#page"]}]; the button stays locked until every
// item is ticked.
function readiness() {
  const xu = S.xu, lock = (xu && xu.lock) || "", s = S.site;
  const clock = L.clock() && lock !== "c";
  // A v0.20 Motus says whether a site was set since this boot; the stored one is offered as one tap.
  const site = !!s && (xu && xu.siteSet != null ? xu.siteSet : lock !== "s");
  const home = L.home() && lock !== "h";
  return [
    { k: "alRdClock", ok: clock, fix: [t("alFixClock"), () => emit("pushTime")] },
    { k: "alRdSite", ok: site, fix: s ? [t("lkSiteUse", fmtDeg(s.lat, 2), fmtDeg(s.lonEast, 2)), useSite] : [t("alFixSiteSet"), "#settings"] },
    { k: "alRdHome", ok: home, fix: t("alFixHome") },
    { k: "alRdStars", ok: !!cat && !!cat.present, fix: [t("alFixStars"), "#settings"] },
    { k: "alRdCam", ok: !!cam && !!cam.ok, fix: t("alFixCam") },
    // Tracking on before the run, by the user: the page never turns it on between the run's stages (an LCD STOP there
    // must end the run, not be undone). While a job runs the mount moves and tracks again by itself.
    { k: "alRdTrack", ok: !!xu && (xu.state === 1 || !!job), fix: [t("alFixTrack"), startTracking] },
  ];
}
async function startTracking() {
  if (lingering()) return; // just after a STOP: a second tap starts nothing (the bar waits the same time)
  notify("trackStart", (await send(":MT1#")) === "1" ? "" : lockText() || refusedText());
  render();
}
// Motus's stored site sent back (setup.js, as the banner's one tap): Motus counts it as set since this boot.
async function useSite() {
  notify("site", (await confirmSite()) ? "" : refusedText());
  render();
}
function renderReady() {
  const items = readiness();
  // Rebuilt only when it changes (:XU comes every second: a button replaced under a finger loses the tap).
  const key = [t("alRdClock"), ...items.map((it) => it.ok + "/" + (typeof it.fix === "string" ? it.fix : it.fix[0]))].join("|");
  if (key === readyKey) return items.every((it) => it.ok);
  readyKey = key;
  $("alReady").replaceChildren(...items.map((it) => el("li", { class: it.ok ? "ok" : "no" },
    el("span", { class: "mk", "aria-hidden": "true" }, it.ok ? "✓" : "✗"), el("span", null, t(it.k) + (it.ok ? "" : ":")),
    it.ok ? null : typeof it.fix === "string" ? el("span", { class: "fix" }, it.fix)
      : typeof it.fix[1] === "string" ? el("a", { class: "hbtn", href: it.fix[1] }, it.fix[0])
      : el("button", { type: "button", onclick: it.fix[1] }, it.fix[0]))));
  return items.every((it) => it.ok);
}

// ---- optics advice: the preset whose field suits the solver (about 1 deg across, 0.7-3"/px) ----
const FIELD = 1, SCALE_LO = 0.7, SCALE_HI = 3;
function advice() {
  const o = opt;
  if (!o) return { text: "" };
  if (!o.tel) return { text: t("alOptNoTel") };
  const prime = o.camMode === "prime" || o.mode === "prime";
  const list = o.presets.map((p, i) => [p, i]).filter(([p]) => (p.e < 0) === prime);
  if (!list.length) return { text: t("alOptNone") };
  const fits = list.filter(([p]) => p.scale >= SCALE_LO && p.scale <= SCALE_HI && p.fovW >= FIELD / 2 && p.fovW <= FIELD * 2.5);
  if (!fits.length) return { text: t(list.every(([p]) => p.fovW < FIELD / 2 || p.scale < SCALE_LO) ? "alOptNarrow" : "alOptWide") };
  const score = ([p]) => Math.abs(Math.log(p.fovW / FIELD)) + 0.3 * p.warn.length;
  const [p, i] = fits.reduce((a, b) => (score(b) < score(a) ? b : a));
  const b = o.barlows[p.b];
  const name = p.n || [p.e < 0 ? t("alOptPrime") : t("alOptEye", o.eyes[p.e][0]),
    p.b < 0 ? t("alOptNoBarlow") : b < 1 ? t("optReducer", b) : t("alOptBarlow", b)].join(", ");
  const text = t("alOptUse", name, p.fovW.toFixed(2), p.scale.toFixed(1));
  return { text: text + (i === o.active ? " " + t("alOptInUse") : ""), use: i === o.active ? -1 : i, p };
}
function renderOptics() {
  const a = advice(), b = $("alUsePreset");
  $("alOptics").textContent = a.text;
  b.hidden = !(a.use >= 0) || !!job;
  if (a.use >= 0) {
    b.textContent = t("alOptSwitch", presetName(a.p));
    b.onclick = async () => {
      if (await postOptics({ preset: a.use })) opt = (await getJson("/api/optics")) || opt;
      render();
    };
  }
}

// ---- the stages ----
// Iris's step -> stage row: 1 solve at home, 2 turn RA and solve again, 4 correct ALT/AZ, 5 the true home, 6 back
// home (row 3, the polar error, is the first measurement's value).
const AT = { none: 1, first: 1, moving: 2, second: 2, done: 4, failed: 4, refresh: 4, correcting: 4, homing: 5, decturn: 5, homesolve: 5, return: 6 };
const NAMES = ["agAf", "agHome", "agTurn", "agPolar", "agCorrect", "agTrue", "agBack"];
function exposing() {
  if (!st) return "";
  if (st.state === "exposing") return st.exp ? t("agExposing", +st.exp.toFixed(2), st.gain) : t("slvExposing");
  return st.state === "solving" ? t("slvSolving") : "";
}
// Where the run is (or failed): the page's own stage until Iris's job started, then Iris's step.
function curStage() {
  if (!run.linked || !st || !st.polar) return run.cur;
  return st.state === "failed" ? AT[st.polarAt || "none"] || 1 : AT[st.polar] || 1;
}
// [[mark, class, value]] per stage: from the run and Iris's status (a reload mid-run shows Iris's part).
function stages() {
  const st = run && run.final ? run.final : status(); // the run's own end stays shown after another solve
  const out = NAMES.map(() => ["·", "", ""]);
  if (!run) return out;
  const MK = { ok: "✓", fail: "✗", run: "▸", skip: "–" };
  const set = (i, cls, val) => (out[i] = [MK[cls] || "·", cls, val]);
  if (run.af) set(0, run.af.state, run.af.text);
  const linked = run.linked && st && st.polar;
  if (!linked) {
    if (run.end === "failed") set(run.at, "fail", errText(run.err));
    return out;
  }
  const failed = st.state === "failed", done = st.state === "done";
  const at = run.end === "failed" && !failed ? run.at : failed ? AT[st.polarAt || "none"] || 1 : done ? 7 : AT[st.polar] || 1;
  const why = run.err === "lease" ? errText("lease") : failed ? errText(st.error) : run.end === "failed" ? errText(run.err) : "";
  if (st.polarAlt !== undefined && !run.first && st.polar !== "first") run.first = { alt: st.polarAlt, az: st.polarAz };
  for (let i = 1; i < 7; i++) if (i !== 3) set(i, i < at ? "ok" : i === at ? (why ? "fail" : "run") : "", i === at ? why : "");
  if (run.first) set(3, "ok", total(run.first.alt, run.first.az) + " (ALT " + amin(run.first.alt) + " · AZ " + amin(run.first.az) + ")");
  if (at > 4 && st.polarAlt !== undefined) set(4, "ok", total(st.polarAlt, st.polarAz));
  if (why) return out;
  if (at === 1 || at === 2) set(at, "run", st.polar === "moving" ? t("agTurning") : exposing());
  if (at === 4) set(4, "run", [st.polarRound ? t("agRound", st.polarRound, st.polarRounds) : "",
    st.polarAlt !== undefined ? total(st.polarAlt, st.polarAz) : "", st.polar === "refresh" ? exposing() : ""].filter(Boolean).join(" · "));
  if (at === 5) set(5, "run", st.polar === "homing" ? t("agGoHome") : st.polar === "decturn" ? t("agDecTurn") : exposing() || t("agSetHome"));
  if (at > 5) set(5, "ok", st.homeRa !== undefined ? t("agShift", sgn(st.homeRa), sgn(st.homeDec)) : "");
  if (at === 6) set(6, "run", t("agGoHome"));
  if (done) set(6, "ok", t("agAtHome"));
  return out;
}
function renderStages() {
  $("alStages").replaceChildren(...stages().map(([mk, cls, val], i) => el("li", { class: cls },
    el("span", { class: "mk", "aria-hidden": "true" }, mk), el("span", { class: "name" }, t(NAMES[i])), el("span", { class: "val" }, val))));
}

// ---- the pointing model card (st.pm, firmware/iris/src/core/Pointing.hpp pmBody) ----
const PM_TERMS = { A: "IH, ID", B: "IH, ID, MA, ME", C: "IH, ID, CH, NP, MA, ME" };
function renderPm() {
  const pm = st && st.pm;
  $("pmCard").hidden = !pm; // an Iris before the model
  if (!pm) return;
  const fit = pm.state === "fit", off = pm.state === "off", w = watching(), terms = PM_TERMS[pm.group] || "";
  $("pmState").textContent = off ? t("pmOffLine") : fit ? t(pm.on ? "pmOnLine" : "pmLoading")
    : pm.state === "collect" ? t("pmCollect", pm.points) : t(pm.why === "cap" ? "pmWhy_cap" : "pmWhy_worse");
  $("pmStill").hidden = !pm.on || fit; // Motus still corrects until Iris sends :XPC# between jobs
  const rows = [[t("pmPoints"), fit ? t("pmPointsVal", pm.points, pm.used) : pm.points],
    [t("pmPos"), t(pm.pos === "finder" ? "posFinderT" : "posEyepieceT")]];
  if (fit) rows.push([t("pmTerms"), terms, "help_pmTerms"], [t("pmRms"), pm.rms0.toFixed(1) + "′ → " + pm.rms1.toFixed(1) + "′", "help_pmRms"]);
  if (fit && (pm.sides === 1 || pm.sides === 2)) rows.push([t("pmSides"), t(pm.sides === 1 ? "pmSide1" : "pmSide2"), "help_pmSides"]);
  fillGrid($("pmGrid"), rows);
  $("pmToggle").textContent = t(off ? "pmBtnOn" : "pmBtnOff");
  $("pmToggle").disabled = $("pmClear").disabled = w || !link.up;
  $("pmMsg").textContent = w ? t("msNotPrime") : "";
}
async function pmAct(a) {
  if (a === "clear" && !(await ask(t("pmAsk"), t("pmClear")))) return;
  const r = await postJson("/api/cam/solve", { pm: a });
  notify("pmTitle", r.status === 200 || r.status === 202 ? "" : t("fail", errText(r.j.error ?? r.status)));
  await load();
}
$("pmToggle").onclick = () => pmAct(st && st.pm && st.pm.state === "off" ? "on" : "off");
$("pmClear").onclick = () => pmAct("clear");

// ---- render ----
function render() {
  S.autoRun = !!job; // the docked bar offers STOP while a job of this page runs (app.js)
  if (!shown()) return;
  // An Iris job still going that no wait of this page reads (after a STOP, a reload mid-run): poll until it ends.
  clearTimeout(idleTimer);
  if (!job && busy()) idleTimer = setTimeout(load, 1500);
  const b = busy();
  const ready = renderReady() && link.up;
  renderOptics();
  $("alGo").disabled = !ready || !!job || b || L.moving();
  $("alGo").textContent = t(run && run.end ? "alAgain" : "alGo");
  $("alStop").hidden = !job;
  $("slvGo").disabled = !!job || b || !link.up;
  $("alTest").hidden = !(run && run.end === "done") || (!!job && job !== "test");
  $("alTest").disabled = !!job || L.moving();
  $("alTestMsg").setAttribute("aria-live", job === "test" ? "polite" : "off"); // the result stays here to read; its alert box has announced it
  $("alTestMsg").textContent = testMsg;
  renderStages();
  renderPm();
  $("alMsg").textContent = job === "run" ? t("alRunning") : "";
  for (const id of ["slvExp", "alAfRange", "alAfStep"]) $(id).placeholder = t("auto");
  // The measured scale differs from the optics' by 1-30 % (more: likely solved with other optics): offer to correct
  // the camera lens setting with it. Iris's guide calibration uses the same 30 % (core/Optics kOpticsScaleOfferMax):
  // keep them in step.
  const o = getOptics(), dev = st && st.ra && o ? Math.abs(st.scale / o.scale - 1) : 0;
  $("slvUseScale").hidden = b || o?.mode !== "afocal" || !(dev > 0.01 && dev < 0.3);
  $("slvUseHint").hidden = $("slvUseScale").hidden;
  $("slvUseScale").textContent = st && st.scale ? t("optUseMeasured", st.scale.toFixed(3)) : "";
  const rows = [];
  if (st && st.ra && !st.polar && job !== "test") {
    rows.push([t("ra"), st.ra, "help_ra"], [t("dec"), st.dec, "help_dec"],
      [t("slvRot"), st.rot.toFixed(1) + "°" + (st.mirror ? " " + t("slvMirror") : ""), "help_slvRot"],
      [t("slvScale"), st.scale.toFixed(3) + "″/px", "help_slvScale"], [t("slvRms"), st.rms.toFixed(1) + "″", "help_slvRms"]);
    if (st.exp) rows.push([t("slvExp"), +st.exp.toFixed(2) + " s · ×" + st.gain, "help_slvExp"]);
  }
  fillGrid($("slvGrid"), rows);
}

// ---- Iris's status ----
async function load() {
  st = (await getJson("/api/cam/solve")) || st;
  render();
}
// Waits for Iris's job to end, reading GET every 1.5 s (with the job's "run" number that renews its lease; pushes and
// other phones do not). The final status, or null after a STOP since mark m or once the page left the job.
const leased = (url, r) => url + (r && r.j && r.j.run != null ? "?run=" + r.j.run : "");
async function settle(m, r) {
  for (;;) {
    await sleep(1500);
    if (stopped(m) || !job) return null;
    const s = await getJson(leased("/api/cam/solve", r));
    if (s) st = s;
    render();
    if (stopped(m) || !job) return null; // while the answer was on its way: this end is the user's own
    if (s && !["exposing", "solving", "moving"].includes(s.state) && s.sync !== "busy") return s;
  }
}
const site = () => S.site && { lat: Math.round(S.site.lat * 1e4) / 1e4, lon: Math.round(S.site.lonEast * 1e4) / 1e4 };
// A job POST; a STOP (or Cancel, or leaving) that landed while it was on its way may have reached Iris first, so the
// job is stopped again once it is accepted.
async function startJob(url, body, m) {
  const r = await postJson(url, body);
  if (r.status === 202 && (stopped(m) || !job)) postJson(url, { stop: true });
  return r;
}
// Every job this page started ends on Iris: the solve job (a mount move of it halts) and autofocus.
function stopJobs() {
  postJson("/api/cam/solve", { stop: true });
  postJson("/api/focus/auto", { stop: true });
}

// ---- the automatic run ----
// own: a STOP or Cancel from this page, which needs no alert.
function fail(err, own) {
  if (!run || run.end) return;
  const r = run;
  r.at = curStage();
  r.end = "failed";
  r.err = err;
  job = "";
  render();
  const say = () => { // Iris's own reason and stage once they are read
    const f = err !== "lease" && r.final && r.final.state === "failed" ? r.final : null;
    if (!own && r === run) notify("alAuto", t("alFailed", t(NAMES[f ? AT[f.polarAt || "none"] || 1 : r.at]), errText(f ? f.error : err)));
  };
  if (!r.linked || r.final) return say();
  setTimeout(async () => { // Iris's own end of its job (its STOP reason)
    await load();
    if (st && st.polar && !busy() && !r.final) r.final = st;
    render();
    say();
  }, 2500);
}
// Autofocus first (the focus motor only). True: go on.
async function autofocus(m) {
  const r = await startJob("/api/focus/auto", { start: true, lease: true, ...afFields() }, m);
  if (r.status === 503 && r.j.error === "off") return (run.af = { state: "skip", text: t("agAfOff") }), true;
  if (r.status !== 202) return fail(r.j.error ?? r.status), false;
  run.af = { state: "run", text: "" };
  render();
  for (;;) {
    await sleep(1500);
    if (stopped(m) || !job) return false;
    const a = await getJson(leased("/api/focus/auto", r)); // renews its lease
    if (stopped(m) || !job) return false;
    if (!a) continue;
    if (a.state === "running") {
      run.af.text = t("agAfSamples", a.samples.length);
      render();
      continue;
    }
    if (a.state === "done") return (run.af = { state: "ok", text: t("agAfBest", a.best) }), true;
    // A STOP or another focus move ends the run; no star in the centre, a flat curve or a clipped star leave the focus
    // where it was (Iris moves it back) and the run goes on: the solves tell whether it is good enough.
    if (a.error === "stopped" || a.error === "interrupted" || !AF_ERR[a.error]) return fail(a.error || "stopped"), false;
    run.af = { state: "skip", text: t("agAfKept", t(AF_ERR[a.error])) };
    return true;
  }
}
async function startRun() {
  const cf = camFields(), af = afFields(), s = site();
  if (!cf || !af || !s) return notify("alAuto", t("slvInvalid"));
  notify("alAuto", "");
  const m = stopMark();
  job = "run";
  run = { m, cur: 0, linked: false, af: null, first: null, end: "", at: 0, err: "" };
  st = null;
  testMsg = "";
  render();
  // Iris's interventions count before anything starts: the align POST sends it back ("since"), and Iris refuses
  // the run if a client stopped or moved the mount meanwhile (an LCD STOP shows as tracking off at its first gate).
  const s0 = await getJson("/api/cam/solve");
  if (!s0) return fail("network");
  const since = s0.iv || 0;
  if (!(await autofocus(m))) return void (stopped(m) && fail("stopped", true));
  run.cur = 1;
  if (stopped(m) || !job) return void fail("stopped", true);
  const r = await startJob("/api/cam/solve", { polar: true, auto: true, align: true, lease: true, since, ...s, time: utcNow(), ...cf }, m);
  if (stopped(m) || !job) return void fail("stopped", true);
  if (r.status !== 202) return fail(r.j.error ?? r.status);
  run.linked = true;
  const end = await settle(m, r);
  if (!end) return void fail("stopped", true);
  run.final = end;
  job = "";
  if (end.state === "done") {
    run.end = "done";
    notify("alAuto", t("alDone"), true);
  }
  else fail(end.error || "stopped");
  render();
}
$("alGo").onclick = startRun;
$("alStop").onclick = () => {
  stopJobs();
  if (job === "run") fail("stopped", true);
  job = "";
  render();
};

// ---- Test on a bright star: GoTo the best star that is up now, solve there, how far off the GoTo landed ----
async function waitSlew(m) {
  for (let i = 0, still = 0; i < 240; i++) {
    await sleep(500);
    if (stopped(m) || !job) return false;
    still = L.moving() ? 0 : still + 1;
    if (i > 4 && still >= 4) return true;
  }
  return false;
}
$("alTest").onclick = async () => {
  const cf = camFields(), s = S.site;
  if (!cf || !s) return notify("alTest", cf ? t("lkSite") : t("slvInvalid"));
  const minAlt = (S.rows.find((x) => x.key === "minalt") || { value: 0 }).value;
  const best = rank(BODIES.filter((b) => b.type === "star"), { jd: A.jdOf(new Date()), lat: s.lat, lonEast: s.lonEast, minAlt })[0];
  if (!best) return notify("alTest", t("esNone"));
  notify("alTest", "");
  const m = stopMark(), name = getLang() === "tr" ? best.b.nameTr : best.b.name;
  const end = (k, ...a) => { // a result stays on the card too; "alTestStopped" is a STOP or Cancel from here
    const ok = k === "alTestOff";
    testMsg = ok ? t(k, ...a) : "";
    if (k !== "alTestStopped" || (job && !stopped(m))) notify("alTest", t(k, ...a), ok);
    job = "";
    render();
  };
  job = "test";
  testMsg = t("alTestGoing", name);
  render();
  if (!(await setTarget(position(best.b, A.jdOf(new Date()), s.lat, s.lonEast), m))) return end(stopped(m) ? "alTestStopped" : "ptRefused");
  const g = await send(":MS#");
  if (g !== "0") return end(g && MS_REPLY[g] ? MS_REPLY[g] : "ptRefused");
  if (!(await waitSlew(m))) return end("alTestStopped");
  const r = await startJob("/api/cam/solve", { lease: true, time: utcNow(), ...cf }, m);
  if (r.status !== 202) return end("fail", errText(r.j.error ?? r.status));
  const sv = await settle(m, r);
  if (!sv) return end("alTestStopped");
  if (sv.state !== "done" || sv.dRa === undefined) return end("slvFailed", errText(sv.error), sv.stars);
  end("alTestOff", name, total(sv.dRa, sv.dDec), amin(sv.dRa), amin(sv.dDec));
};

// ---- Solve and sync here: a plain solve, then the Sync to it (no polar alignment needed) ----
$("slvGo").onclick = async () => {
  const cf = camFields();
  if (!cf) return notify("slvGo", t("slvInvalid"));
  const m = stopMark();
  const end = (text, ok) => { // "": a STOP or Cancel from here
    $("slvMsg").textContent = "";
    if (text) notify("slvGo", text, ok);
    job = "";
    render();
  };
  job = "sync";
  notify("slvGo", "");
  $("slvMsg").textContent = t("slvExposing");
  render();
  const r = await startJob("/api/cam/solve", { lease: true, time: utcNow(), ...cf }, m);
  if (r.status !== 202) return end(t("fail", errText(r.j.error ?? r.status)));
  const sv = await settle(m, r);
  if (!sv) return end("");
  if (sv.state !== "done" || !sv.ra) return end(t("slvFailed", errText(sv.error), sv.stars));
  if (stopped(m) || !job) return end("");
  const y = await postJson("/api/cam/solve", { sync: true });
  if (y.status !== 202) return end(t("fail", errText(y.j.error ?? y.status)));
  const sy = await settle(m);
  if (!sy) return end("");
  const ok = sy.sync === "ok";
  end(ok ? t("slvSynced", sv.matched, sv.stars) : t("sync_failed") + (sy.syncError ? " (" + errText(sy.syncError) + ")" : ""), ok);
};
$("slvUseScale").onclick = () => useMeasured(st.scale).then(render);

// ---- STOP, hiding the page ----
// The docked STOP ends every job of this page on Iris too (also when the WebSocket is down).
on("stop", () => { if (job || busy()) stopJobs(); });
// A phone that locks or a page that is hidden must not leave the run going: its jobs stop now (the lease is the backstop
// when this POST does not make it out).
on("hide", () => {
  if (!job) return;
  stopJobs();
  if (job === "run") fail("lease");
  else notify(job === "test" ? "alTest" : "slvGo", t("fail", errText("lease")));
  job = "";
});

async function enter() {
  [st, cat, cam, opt] = await Promise.all(["/api/cam/solve", "/api/catalog", "/api/cam", "/api/optics"].map(getJson));
  render();
}
function front() {
  wantPush("solve", shown());
  if (shown() && !job) enter();
}
on("page", front);
on("adsub", front);
on("linkUp", () => { if (shown() && !job) enter(); });
on("show", () => { if (shown() && !job) enter(); });
on("xu", () => { if (shown()) render(); });
on("site", render);
on("prime", render);
on("lang", render);
// Iris's push while the Align tab is open: shown only (a job's own wait reads GET).
on("push:solve", (b) => {
  if (job) return;
  st = b;
  render();
});
