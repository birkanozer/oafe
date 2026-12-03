// Autoguiding on the bridge (GET/POST /api/guide): calibrate, guide from the imaging session's frames or the bridge's own
// short exposures, the RMS and a small graph of the last offsets (arcsec, RA and DEC), and the opt-in polar correction
// from the guide drift ("polarFix": ALT/AZ nudges between frames, at most 20' per Link boot) with its state.
import { t, errText } from "./text.js";
import { $, S, on, emit, getJson, postJson } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import { link, send } from "./lx.js";

let g = null, timer = 0;
const running = () => !!g && ["calibrating", "guiding", "lost"].includes(g.state);
const val = (id, v) => { if (document.activeElement !== $(id)) $(id).value = v; };
const N = 60; // graph slots, as the bridge keeps

function graph() {
  const h = (g && g.history) || [];
  const m = Math.max(2, ...h.flat().map(Math.abs)); // full scale, arcsec
  const pts = (k) => h.map((p, i) => ((N - h.length + i) * 240 / (N - 1)).toFixed(1) + "," + (40 - (p[k] / m) * 38).toFixed(1)).join(" ");
  $("gdRa").setAttribute("points", pts(0));
  $("gdDec").setAttribute("points", pts(1));
  $("gdScale").textContent = "±" + m.toFixed(1) + "″";
}

// The measured DEC backlash (ms of guide pulse) as DEC slew microsteps for the Robin's decbl row: the guide rate in px/s
// times the scale in arcsec/px is the pulse rate in arcsec/s (the bridge's own assumed DEC guide rate), then the mount's
// steps per degree. null without a calibration, the rows or a value.
function blSteps() {
  const bl = S.rows.find((r) => r.key === "decbl"), st = S.rows.find((r) => r.key === "decsteps");
  if (!g || !g.calibrated || !bl || !st || !(g.backlash > 0)) return null;
  const n = Math.round(g.backlash / 1000 * g.rateDec * g.scale / 3600 * (st.value / 10 ** st.dec));
  // the calibration measures at most one 5 s pulse: at that ceiling the real backlash is larger (measure it by hand)
  return n > 0 ? { row: bl, n: Math.min(n, bl.max), clamped: g.backlash >= 4990 } : null;
}

function render() {
  const r = running();
  const loop = r && (g.state === "calibrating" || g.source === "loop");
  if (loop !== !!S.guideLoop) { S.guideLoop = loop; emit("guide"); } // the camera page pauses its live view
  $("gdCal").disabled = !g || r;
  $("gdStart").disabled = !g || r || !g.calibrated;
  $("gdStop").hidden = !r;
  if (!g) return void ($("gdMsg").textContent = t("noBridge"));
  const l = g.last;
  $("gdMsg").textContent =
    g.state === "calibrating" ? t("gdCalibrating", Math.max(1, Math.min(g.step, 6)))
    : g.state === "guiding" && l ? t("gdGuiding", t(g.source === "loop" ? "gdLoop" : "gdSession"), l.dx.toFixed(1), l.dy.toFixed(1), l.raMs, l.decMs, l.stars)
    : g.state === "guiding" ? t("gdWaiting")
    : g.state === "lost" ? t("gdLost", l ? l.stars : 0)
    : g.state === "failed" ? t("gdFailed", errText(g.error))
    : g.calibrated ? t("gdCalInfo", g.angle.toFixed(0), g.rateRa.toFixed(1), g.rateDec.toFixed(1), Math.round(g.backlash), g.scale.toFixed(2), (g.calScale ?? 0).toFixed(2))
    : t("gdNoCal");
  const b = blSteps();
  $("gdBlApply").hidden = !b || r;
  if (b) $("gdBlApply").textContent = t(b.clamped ? "gdBlAtLeast" : "gdBlApply", b.n);
  $("gdBlApply").disabled = !!b && b.clamped;
  $("gdRms").textContent = g.history.length ? t("gdRms", g.rms.ra.toFixed(2), g.rms.dec.toFixed(2), g.rms.total.toFixed(2)) : "";
  graph();
  const s = g.set;
  val("gdAggrRa", s.aggrRa);
  val("gdAggrDec", s.aggrDec);
  val("gdMinPx", s.minPx);
  val("gdMaxMs", s.maxMs);
  val("gdDecMode", s.decMode);
  $("gdPfix").checked = !!s.polarFix;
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
  g = await getJson("/api/guide");
  render();
}

async function post(body, ok) {
  const r = await postJson("/api/guide", body);
  if (r.status !== ok) $("gdMsg").textContent = t("fail", errText(r.j.error ?? r.status));
  else setTimeout(load, 500);
  return r.status === ok;
}

const exp = () => {
  const e = +$("gdExp").value;
  return e >= 0.1 && e <= 10 ? Math.round(e * 10) / 10 : null;
};
$("gdCal").onclick = () => {
  if (exp() == null) return void ($("gdMsg").textContent = t("gdExpBad"));
  post({ calibrate: true, exp: exp() }, 202);
};
$("gdStart").onclick = async () => {
  // The row sits under the session: while a session is imaging it guides from its frames (the Link refuses its own
  // exposures then); without one, as Guide from (Advanced) says.
  const ses = await getJson("/api/cam/session");
  const source = ses && ["exposing", "saving"].includes(ses.state) ? "session" : $("gdSource").value;
  if (source === "loop" && exp() == null) return void ($("gdMsg").textContent = t("gdExpBad"));
  post(source === "loop" ? { start: true, source, exp: exp() } : { start: true, source }, 202);
};
$("gdStop").onclick = () => post({ stop: true }, 200);
// The docked STOP ends guiding on the Link's arbiter; this also covers a WebSocket that is down (as planes.js).
on("stop", () => { if (running()) postJson("/api/guide", { stop: true }); });
// One tap: the measured DEC backlash into the Robin's DEC backlash row (GoTos, jogs; the guide pulses already use it).
$("gdBlApply").onclick = async () => {
  const b = blSteps();
  if (!b || b.clamped || !link.up) return;
  const ok = (await send(":XCS" + b.row.id + "," + b.n + "#")) === "1";
  if (ok) { b.row.value = b.n; emit("rows"); }
  $("gdMsg").textContent = ok ? t("gdBlApplied", b.n) : t("refusedRow", b.row.min, b.row.max);
};
for (const [id, key, int] of [["gdAggrRa", "aggrRa"], ["gdAggrDec", "aggrDec"], ["gdMinPx", "minPx"], ["gdMaxMs", "maxMs", true]])
  $(id).onchange = (e) => {
    const v = +e.target.value;
    post({ [key]: int ? Math.round(v) : Math.round(v * 100) / 100 }, 200);
  };
$("gdDecMode").onchange = (e) => post({ decMode: e.target.value }, 200);
$("gdPfix").onchange = (e) => post({ polarFix: e.target.checked }, 200); // stored on the Link, off by default

// The Link's push while the Camera page is open: the same body as GET (its 503 "off" body: no guider, as load()).
on("push:guide", (b) => {
  g = b && b.ok === false ? null : b;
  render();
});
on("page", (p) => {
  clearInterval(timer);
  wantPush("guide", p === "camera");
  if (p !== "camera") return;
  load();
  let n = 0;
  timer = setInterval(() => { if (!document.hidden && !pushed("guide") && (running() || ++n % 3 === 0)) load(); }, 2000); // 2 s while guiding
});
on("show", () => { if (S.page === "camera") load(); });
on("lang", () => { if (S.page === "camera") render(); });
