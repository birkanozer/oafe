// Align page (section "start"), the Solve & sync, Polar alignment and Advanced cards: plate solve (POST/GET
// /api/cam/solve: a short RAW exposure solved on the bridge), Sync, Set home from solve (near home only: the Drive's
// :XHC says so first), Solve + GoTo again (re-centre on the Robin's own target), and polar alignment (solve, RA turns,
// solve again; then the knobs, Correct ALT / AZ, or the Link's automatic loop). The solves take their own exposures:
// start.js stops Easy start's live view when another card opens.
import { t, errText } from "./text.js";
import { send } from "./lx.js";
import { $, S, on, emit, ask, fillGrid, getJson, postJson, stopMark, stopped } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import * as A from "./astro.js";
import { setTarget } from "./point.js";
import { getOptics, useMeasured } from "./optics.js";

let st = null, timer = 0, posting = ""; // posting: "alt"/"az" while that Correct POST is on its way
// Set home from solve: home = {key (the solve it was asked for), code, ra, dec} from the Drive's :XHC (the shifts in
// arc-minutes); homeSync: the last Sync button was Set home (the Sync row then names it).
let home = null, homeAsk = "", homeSync = false;
const busy = () => !!st && ["exposing", "solving", "moving"].includes(st.state);
const utcNow = () => new Date().toISOString().replace(/[-:]/g, "").replace(/\.\d+Z$/, "Z");
const amin = (v) => Math.abs(v).toFixed(1) + "′";

function body(extra) {
  const exp = +$("slvExp").value, gain = +$("slvGain").value, radius = +$("slvRadius").value;
  if (!(exp >= 0.01 && exp <= 50) || !Number.isInteger(gain) || gain < 1 || gain > 16 || !(radius >= 0.5 && radius <= 10)) return null;
  return { exp: Math.round(exp * 1000) / 1000, gain, radius: Math.round(radius * 10) / 10, time: utcNow(), ...extra };
}

// The polar card's line, from the status alone (a reload or a push mid-run shows the same): a Correct ALT/AZ move
// first (it leaves "polar" and the loop's round fields as the run before left them), then the step of a run (the
// loop's round k of n first), the end. A failed "busy" comes only from the ALT/AZ gate: the mount is moving (a POST's
// 409 busy, another job, keeps "Link busy").
const STEPS = { first: "paFirst", moving: "paMoving", second: "paSecond", refresh: "slvExposing", correcting: "paCorrecting" };
function polarText() {
  const s = st.state, loop = st.polarRounds > 0, step = STEPS[st.polar];
  if (s === "failed") return t("paFailed", errText(st.error === "busy" ? "mountMoving" : st.error));
  if (s === "moving" && !step) return t("paCorrMoving"); // Correct ALT or AZ
  if (s === "done" && !st.ra && (st.altDone || st.azDone)) return t("paCorrDone"); // a move clears the solve
  if (step && busy()) return !loop ? t(step) : st.polarRound ? t("paRound", st.polarRound, st.polarRounds, t(step)) : t("paAutoFirst", t(step));
  if (s === "done" && loop && st.polar === "done") return t("paAutoDone");
  return "";
}

function render() {
  const b = busy();
  if (b !== !!S.solveBusy) { S.solveBusy = b; emit("solve"); } // Easy start's live view waits for the Link's exposures
  $("slvGo").disabled = $("slvRegoto").disabled = $("paGo").disabled = $("paAuto").disabled = b;
  $("slvStop").hidden = $("paStop").hidden = !b; // each card its own Cancel
  $("slvSync").disabled = b || !st || st.state !== "done" || !st.ra;
  checkHome();
  const key = st && typeof st.raDeg === "number" ? st.raDeg + "," + st.decDeg : "";
  const near = !b && !!st && st.state === "done" && !!home && home.key === key;
  $("slvHome").hidden = !near || home.code !== 1 || (homeSync && st.sync === "ok");
  // Near home but not usable from here: say what to change (start tracking, DEC 15-30 deg off home, the GoTo side; a
  // southern site is refused: the mount's position and GoTo maths disagree there).
  const hint = !near ? "" : home.code === 6 ? "hometrack" : home.code === 3 ? "homepole"
    : home.code === 5 ? (S.site && S.site.lat < 0 ? "homesouth" : "homeside") : "";
  $("slvHomeHint").hidden = !hint;
  if (hint) $("slvHomeHint").textContent = errText(hint);
  $("paAgain").disabled = b || !st || st.polarAlt === undefined;
  // Once per result: the Link's altDone / azDone (false again after a refusal that sent nothing), and no second tap
  // while the POST is on its way.
  $("paAlt").disabled = b || !st || st.polarAlt === undefined || st.altDone || !!posting;
  $("paAz").disabled = b || !st || st.polarAlt === undefined || st.azDone || !!posting;
  // The measured scale differs from the optics' by 1-30 % (more: likely solved with other optics): offer to correct
  // the camera lens setting with it.
  const o = getOptics(), dev = st && st.ra && o ? Math.abs(st.scale / o.scale - 1) : 0;
  $("slvUseScale").hidden = b || o?.mode !== "afocal" || !(dev > 0.01 && dev < 0.3);
  $("slvUseScale").textContent = st && st.scale ? t("optUseMeasured", st.scale.toFixed(3)) : "";
  if (!st) return;
  const s = st.state;
  // A polar run or move reads on the Solve card too (its Cancel is there as well), its end only on the polar card.
  $("slvMsg").textContent = st.polar ? (b ? polarText() : "")
    : s === "exposing" ? t("slvExposing") : s === "solving" ? t("slvSolving")
    : s === "failed" ? t("slvFailed", errText(st.error), st.stars)
    : s === "done" && st.ra ? t("slvDone", st.matched, st.stars) : "";
  const rows = [];
  if (st.ra) {
    rows.push([t("ra"), st.ra, "help_ra"], [t("dec"), st.dec, "help_dec"],
      [t("slvRot"), st.rot.toFixed(1) + "°" + (st.mirror ? " " + t("slvMirror") : ""), "help_slvRot"],
      [t("slvScale"), st.scale.toFixed(3) + "″/px", "help_slvScale"], [t("slvRms"), st.rms.toFixed(1) + "″", "help_slvRms"]);
    if (st.dRa !== undefined) rows.push([t("slvOff"), "RA " + st.dRa.toFixed(1) + "′ · Dec " + st.dDec.toFixed(1) + "′", "help_slvOff"]);
  }
  if (st.sync !== "idle") rows.push([t(homeSync ? "slvHome" : "slvSync"), t("sync_" + st.sync) + (st.syncError ? " (" + errText(st.syncError) + ")" : ""), "help_slvSyncRow"]);
  fillGrid($("slvGrid"), rows);
  if (st.polar) $("paMsg").textContent = polarText();
  if (st.polarAlt !== undefined) {
    const a = st.polarAlt, z = st.polarAz;
    $("paAdvice").textContent = [a > 0 ? t("paLower", amin(a)) : t("paRaise", amin(a)),
      z > 0 ? t("paLeft", amin(z)) : t("paRight", amin(z))].join(" · ");
  }
}

async function load() {
  st = (await getJson("/api/cam/solve")) || st;
  render();
  clearTimeout(timer);
  if ((busy() || (st && st.sync === "busy")) && !pushed("solve")) timer = setTimeout(load, 1500);
}
// The Link's push while the Align page is open. Only shown: a run's own wait (settle) reads GET, so a push built
// before its POST can never pass for the run's result.
on("push:solve", (b) => {
  st = b;
  render();
});
// Waits for the run to end; resolves to the final status (null: no bridge, or a STOP since mark m).
async function settle(m) {
  for (;;) {
    await new Promise((ok) => setTimeout(ok, 1500));
    if (stopped(m)) return null;
    st = (await getJson("/api/cam/solve")) || st;
    render();
    if (!st || (!busy() && st.sync !== "busy")) return st;
  }
}

async function start(extra, msgId) {
  const b = body(extra);
  if (!b) return void ($(msgId).textContent = t("slvInvalid")); // the fields are in Advanced: the text says so
  const r = await postJson("/api/cam/solve", b);
  if (r.status !== 202) return void ($(msgId).textContent = t("fail", errText(r.j.error ?? r.status)));
  load();
  return true;
}

$("slvGo").onclick = () => start({}, "slvMsg");
$("slvUseScale").onclick = () => useMeasured(st.scale, $("slvAdvMsg")).then(render);
$("slvStop").onclick = $("paStop").onclick = () => postJson("/api/cam/solve", { stop: true }).then(load);
// Near home? Asked once per solve result (:XHC with the solved RA in seconds of time and Dec in arc-seconds, JNow):
// "<code>,<raShift>,<decShift>", code 1 = it would be taken. No reply (a Drive before v0.19, or a busy moment): no
// button; the next solve asks again.
async function checkHome() {
  const key = st && st.state === "done" && typeof st.raDeg === "number" ? st.raDeg + "," + st.decDeg : "";
  if (!key || key === homeAsk || S.page !== "start") return;
  homeAsk = key;
  const ra = Math.round(st.raDeg * 240) % 86400, dec = Math.round(Math.max(-90, Math.min(90, st.decDeg)) * 3600);
  const f = ((await send(":XHC" + ra + "," + dec + "#")) || "").split(",").map(Number);
  home = f.length === 3 && f.every((x) => Number.isInteger(x)) ? { key, code: f[0], ra: f[1], dec: f[2] } : null;
  render();
}
const shift = (m) => (m >= 0 ? "+" : "") + (m / 60).toFixed(2) + "°";
$("slvHome").onclick = async () => {
  if (!home || !(await ask(t("askSlvHome", shift(home.ra), shift(home.dec)), t("slvHome")))) return;
  homeSync = true;
  const r = await postJson("/api/cam/solve", { sync: true, home: true });
  if (r.status !== 202) return void ($("slvMsg").textContent = t("fail", errText(r.j.error ?? r.status)));
  load();
};
// The docked STOP ends a run (the polar turn too) on the Link's arbiter; this also covers a WebSocket that is down.
on("stop", () => { if (busy()) postJson("/api/cam/solve", { stop: true }); });
$("slvSync").onclick = async () => {
  homeSync = false;
  const r = await postJson("/api/cam/solve", { sync: true });
  if (r.status !== 202) return void ($("slvMsg").textContent = t("fail", errText(r.j.error ?? r.status)));
  load();
};
// Re-centre: read the Robin's target, solve, sync to the solve, GoTo the target again. A STOP on the way ends it: no
// Sync, no GoTo after it.
$("slvRegoto").onclick = async () => {
  const m = stopMark(), halted = () => void ($("slvMsg").textContent = t("fail", errText("stopped")));
  const strip = (r) => (r || "").replace(/#$/, "");
  const ra = A.parseSexa(strip(await send(":Gr#"))), dec = A.parseSexa(strip(await send(":Gd#")));
  if (!(ra >= 0) || !(dec >= -90)) return void ($("slvMsg").textContent = t("noReply"));
  if (stopped(m) || !(await start({}, "slvMsg"))) return stopped(m) ? halted() : undefined;
  const s = await settle(m);
  if (stopped(m)) return halted();
  if (!s || s.state !== "done" || !s.ra) return;
  if (A.separation(ra * 15, dec, s.raDeg, s.decDeg) > 6) return void ($("slvMsg").textContent = t("slvFar"));
  homeSync = false;
  const r = await postJson("/api/cam/solve", { sync: true });
  const synced = r.status === 202 ? await settle(m) : null;
  if (stopped(m)) return halted();
  if (!synced || synced.sync !== "ok") return void ($("slvMsg").textContent = t("sync_failed"));
  const ok = await setTarget({ ra: ra * 15, dec }, m);
  const g = ok && !stopped(m) ? await send(":MS#") : null;
  if (stopped(m)) return halted();
  $("slvMsg").textContent = g === "0" ? t("slvRegotoOk") : t("ptRefused");
};

// ---- Polar alignment ----
function site() {
  if (S.site) return { lat: Math.round(S.site.lat * 1e4) / 1e4, lon: Math.round(S.site.lonEast * 1e4) / 1e4 };
  $("paMsg").textContent = t("wNoSite");
  return null;
}
// Start (one measurement) and Automatic (the Link's loop: measure, then Correct ALT + AZ and solve again until both
// are under 3', at most 5 rounds; it needs a tracking mount) take the same fields.
function polarRun(extra) {
  const s = site(), angle = +$("paAngle").value;
  if (!s) return;
  if (!(Math.abs(angle) >= 15 && Math.abs(angle) <= 90)) return void ($("paMsg").textContent = t("paBadAngle"));
  $("paAdvice").textContent = "";
  start({ polar: true, angle, ...s, ...extra }, "paMsg");
}
$("paGo").onclick = () => polarRun({});
$("paAuto").onclick = () => polarRun({ auto: true });
$("paAgain").onclick = () => {
  const s = site();
  if (s) start({ polar: true, refresh: true, ...s }, "paMsg");
};
// ALT / AZ motor by the measured error, once per polar result ("polarRun"): the bridge sends the firmware's :MAL / :MAZ
// (arcmin, clamped to 120') and waits until the motor stopped; then "Solve again" shows the rest.
async function correct(axis) {
  const run = st.polarRun;
  posting = axis;
  render();
  const r = await postJson("/api/cam/solve", { [axis]: true, run });
  posting = "";
  if (r.status !== 202) {
    render();
    return void ($("paMsg").textContent = t("fail", errText(r.j.error ?? r.status)));
  }
  load();
}
$("paAlt").onclick = () => correct("alt");
$("paAz").onclick = () => correct("az");

on("page", (p) => {
  clearTimeout(timer);
  wantPush("solve", p === "start");
  if (p === "start") load();
});
on("lang", () => { if (S.page === "start") render(); });
