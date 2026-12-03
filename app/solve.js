// Camera page: plate solve (POST/GET /api/cam/solve: a short RAW exposure solved on the bridge), Sync, Solve + GoTo
// again (re-centre on the Robin's own target), and polar alignment (solve, RA turns, solve again; then the knobs).
import { t, errText } from "./text.js";
import { send } from "./lx.js";
import { $, S, on, fillGrid, getJson, postJson, stopMark, stopped } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import * as A from "./astro.js";
import { setTarget } from "./point.js";
import { getOptics, useMeasured } from "./optics.js";

let st = null, timer = 0, altRun = -1; // altRun: the polar result Correct ALT was sent for
const busy = () => !!st && ["exposing", "solving", "moving"].includes(st.state);
const utcNow = () => new Date().toISOString().replace(/[-:]/g, "").replace(/\.\d+Z$/, "Z");
const amin = (v) => Math.abs(v).toFixed(1) + "′";

function body(extra) {
  const exp = +$("slvExp").value, gain = +$("slvGain").value;
  if (!(exp >= 0.01 && exp <= 50) || !Number.isInteger(gain) || gain < 1 || gain > 16) return null;
  return { exp: Math.round(exp * 1000) / 1000, gain, time: utcNow(), ...extra };
}

function render() {
  const b = busy();
  $("slvGo").disabled = $("slvRegoto").disabled = $("paGo").disabled = b;
  $("slvStop").hidden = !b;
  $("slvSync").disabled = b || !st || st.state !== "done" || !st.ra;
  $("paAgain").disabled = b || !st || st.polarAlt === undefined;
  $("paAlt").disabled = b || !st || st.polarAlt === undefined || st.altDone || altRun === st.polarRun; // once per result
  // The measured scale differs from the optics' by 1-30 % (more: likely solved with other optics): offer to correct
  // the camera lens setting with it.
  const o = getOptics(), dev = st && st.ra && o ? Math.abs(st.scale / o.scale - 1) : 0;
  $("slvUseScale").hidden = b || o?.mode !== "afocal" || !(dev > 0.01 && dev < 0.3);
  $("slvUseScale").textContent = st && st.scale ? t("optUseMeasured", st.scale.toFixed(3)) : "";
  if (!st) return;
  const s = st.state;
  $("slvMsg").textContent = s === "exposing" ? t("slvExposing") : s === "solving" ? t("slvSolving")
    : s === "moving" ? t("paMoving") : s === "failed" ? t("slvFailed", errText(st.error), st.stars)
    : s === "done" && st.ra ? t("slvDone", st.matched, st.stars) : "";
  const rows = [];
  if (st.ra) {
    rows.push([t("ra"), st.ra, "help_ra"], [t("dec"), st.dec, "help_dec"],
      [t("slvRot"), st.rot.toFixed(1) + "°" + (st.mirror ? " " + t("slvMirror") : ""), "help_slvRot"],
      [t("slvScale"), st.scale.toFixed(3) + "″/px", "help_slvScale"], [t("slvRms"), st.rms.toFixed(1) + "″", "help_slvRms"]);
    if (st.dRa !== undefined) rows.push([t("slvOff"), "RA " + st.dRa.toFixed(1) + "′ · Dec " + st.dDec.toFixed(1) + "′", "help_slvOff"]);
  }
  if (st.sync !== "idle") rows.push([t("slvSync"), t("sync_" + st.sync) + (st.syncError ? " (" + errText(st.syncError) + ")" : ""), "help_slvSyncRow"]);
  fillGrid($("slvGrid"), rows);
  if (st.polar) {
    const step = { first: "paFirst", moving: "paMoving", second: "paSecond", refresh: "slvExposing", failed: "", done: "" }[st.polar];
    $("paMsg").textContent = step ? t(step) : st.polar === "failed" ? t("slvFailed", errText(st.error), st.stars) : "";
  }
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
// The Link's push while the Camera page is open. Only shown: a run's own wait (settle) reads GET, so a push built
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
  if (!b) return void ($(msgId).textContent = t("slvInvalid"));
  const r = await postJson("/api/cam/solve", b);
  if (r.status !== 202) return void ($(msgId).textContent = t("fail", errText(r.j.error ?? r.status)));
  load();
  return true;
}

$("slvGo").onclick = () => start({}, "slvMsg");
$("slvUseScale").onclick = () => useMeasured(st.scale).then(render);
$("slvStop").onclick = () => postJson("/api/cam/solve", { stop: true }).then(load);
$("slvSync").onclick = async () => {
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
$("paGo").onclick = () => {
  const s = site(), angle = +$("paAngle").value;
  if (!s) return;
  if (!(Math.abs(angle) >= 15 && Math.abs(angle) <= 90)) return void ($("paMsg").textContent = t("paBadAngle"));
  $("paAdvice").textContent = "";
  start({ polar: true, angle, ...s }, "paMsg");
};
$("paAgain").onclick = () => {
  const s = site();
  if (s) start({ polar: true, refresh: true, ...s }, "paMsg");
};
// ALT motor by the measured error: the bridge sends the firmware's :MAL (arcmin, clamped to 120'; positive raises) once
// per polar result ("polarRun"), then "Solve again" shows the rest.
$("paAlt").onclick = async () => {
  const run = st.polarRun, a = Math.max(-120, Math.min(120, -st.polarAlt));
  altRun = run; // one tap per result, also while the reply is on its way
  render();
  const r = await postJson("/api/cam/solve", { alt: true, run });
  if (r.status !== 202) {
    if (r.j.error !== "altused") altRun = -1; // not sent: the button comes back
    render();
    return void ($("paMsg").textContent = t("fail", errText(r.j.error ?? r.status)));
  }
  $("paMsg").textContent = t("paAltSent", amin(a));
  load();
};

on("page", (p) => {
  clearTimeout(timer);
  wantPush("solve", p === "camera");
  if (p === "camera") load();
});
on("lang", () => { if (S.page === "camera") render(); });
