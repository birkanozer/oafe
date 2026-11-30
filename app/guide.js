// Autoguiding on the bridge (GET/POST /api/guide): calibrate, guide from the imaging session's frames or the bridge's own
// short exposures, the RMS and a small graph of the last offsets (arcsec, RA and DEC).
import { t, errText } from "./text.js";
import { $, S, on, emit, getJson, postJson } from "./ui.js";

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
    : g.calibrated ? t("gdCalInfo", g.angle.toFixed(0), g.rateRa.toFixed(1), g.rateDec.toFixed(1), Math.round(g.backlash), g.scale.toFixed(2))
    : t("gdNoCal");
  $("gdRms").textContent = g.history.length ? t("gdRms", g.rms.ra.toFixed(2), g.rms.dec.toFixed(2), g.rms.total.toFixed(2)) : "";
  graph();
  const s = g.set;
  val("gdAggrRa", s.aggrRa);
  val("gdAggrDec", s.aggrDec);
  val("gdMinPx", s.minPx);
  val("gdMaxMs", s.maxMs);
  val("gdDecMode", s.decMode);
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
$("gdStart").onclick = () => {
  const source = $("gdSource").value;
  if (source === "loop" && exp() == null) return void ($("gdMsg").textContent = t("gdExpBad"));
  post(source === "loop" ? { start: true, source, exp: exp() } : { start: true, source }, 202);
};
$("gdStop").onclick = () => post({ stop: true }, 200);
for (const [id, key, int] of [["gdAggrRa", "aggrRa"], ["gdAggrDec", "aggrDec"], ["gdMinPx", "minPx"], ["gdMaxMs", "maxMs", true]])
  $(id).onchange = (e) => {
    const v = +e.target.value;
    post({ [key]: int ? Math.round(v) : Math.round(v * 100) / 100 }, 200);
  };
$("gdDecMode").onchange = (e) => post({ decMode: e.target.value }, 200);

on("page", (p) => {
  clearInterval(timer);
  if (p !== "camera") return;
  load();
  let n = 0;
  timer = setInterval(() => { if (!document.hidden && (running() || ++n % 3 === 0)) load(); }, 2000); // 2 s while guiding
});
on("show", () => { if (S.page === "camera") load(); });
on("lang", () => { if (S.page === "camera") render(); });
