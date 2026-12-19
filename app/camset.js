// Settings › Camera: the Frame presets (GET/POST /api/cam/darks: the exposure x gain list the session's Frame preset
// picker and Create dark frames share, frames per master dark, which presets have their master dark) and Guiding
// (GET/POST /api/guide: one calibration per camera position, each calibrated only while the camera sits there; the
// guide settings, the settle time, Guide automatically and Centre after every GoTo) and the camera temperature sensor
// (GET/POST /api/cam "ntc"). Read while the tab is open.
import { t, errText, getLang } from "./text.js";
import { link, send } from "./lx.js";
import { $, S, on, emit, el, getJson, postJson, gainOpt } from "./ui.js";
import { darkCheck, makeDarks } from "./ses.js";
import { utcNow } from "./cam.js";

let darks = null, g = null, ntc = null, sub = "", timer = 0, wasRunning = false;
const shown = () => S.page === "settings" && sub === "cam" && !document.hidden;
// A periodic refresh must not move a field under the user's finger.
const val = (id, v) => { if (document.activeElement !== $(id) && v !== undefined) $(id).value = v; };

// ---- Frame presets ----
function renderDarks() {
  if (!darks) return void ($("darkSum").textContent = t("noBridge"));
  val("darkPairs", darks.pairs);
  val("darkFrames", darks.frames);
  const pairs = (darks.pairs || "").split(",").map((p) => p.trim()).filter(Boolean), have = (darks.chk && darks.chk.have) || "";
  const marks = have.length === pairs.length, miss = marks ? pairs.filter((p, i) => have[i] === "0") : [];
  $("darkSum").textContent = !marks ? "" : t("darkSum", pairs.length, pairs.length - miss.length) + (miss.length ? t("darkSumNo", miss.join(", ")) : "");
  const run = darks.state === "running";
  $("darkMake").hidden = run;
  $("darkStop").hidden = !run;
  if (run) $("darkMsg").textContent = t("darkRunSet", darks.made, darks.todo);
  else if (wasRunning) // the run ended while the tab was open
    $("darkMsg").textContent = darks.state === "done" ? t("darkDone", darks.made, darks.skipped)
      : darks.state === "stopped" ? t("darkStopped", darks.made) : t("darkFailed", darks.made, errText(darks.error));
  wasRunning = run;
}
async function setDarks(body) {
  const r = await postJson("/api/cam/darks", body);
  $("darkMsg").textContent = r.status === 200 ? "" : r.status === 400 ? t("darkBadPairs") : t("fail", errText(r.j.error ?? r.status));
  if (r.status !== 200) return;
  darks = r.j;
  $("darkPairs").value = darks.pairs; // a blank list came back as the defaults
  $("darkFrames").value = darks.frames;
  await checkDarks(); // a new list has no marks yet
}
$("darkPairs").onchange = (e) => setDarks({ pairs: e.target.value });
$("darkFrames").onchange = (e) => setDarks({ frames: +e.target.value });
// The "no dark yet" marks: one check of the card (a master may have been deleted in Images meanwhile).
async function checkDarks() {
  if (await darkCheck(null)) darks = (await getJson("/api/cam/darks")) || darks;
  renderDarks();
}
$("darkMake").onclick = async () => {
  $("darkMake").disabled = true;
  try {
    await makeDarks($("darkMsg"), darks ? darks.frames : 30);
  } finally {
    $("darkMake").disabled = false;
  }
  load();
};
$("darkStop").onclick = async () => {
  const r = await postJson("/api/cam/session", { stop: true }); // a dark run is the camera's session job
  if (r.status !== 200) $("darkMsg").textContent = t("fail", errText(r.j.error ?? r.status));
  load();
};

// ---- Guiding ----
const POS = [["eyepiece", "posEyepiece"], ["finder", "posFinder"]];
function calRow([pos, name]) {
  const c = g.cals && g.cals[pos], here = g.position === pos, calib = g.state === "calibrating";
  const d = c && c.present && c.date ? new Date(c.date) : null;
  const when = d && !isNaN(d) ? d.toLocaleString(getLang(), { month: "short", day: "numeric", hour: "2-digit", minute: "2-digit" }) : "-";
  const meta = [c && c.present ? t("gdPosCal", when, c.scale.toFixed(2)) : t("gdPosNone")];
  if (c && c.present && c.rotated) meta.push(t("gdRotated")); // a plate solve saw the camera turned since
  if (!here) meta.push(t("gdPosAway", t(name)));
  return el("li", { class: "frow" },
    el("div", { class: "name" }, t(name === "posFinder" ? "posFinderT" : "posEyepieceT"), el("span", { class: "meta" }, meta.join(" · "))),
    el("div", { class: "acts" }, el("button", { type: "button", disabled: !here || calib, onclick: calibrate }, t("gdCal"))));
}
// The measured DEC backlash (ms of guide pulse) as DEC slew microsteps for the Drive's decbl row: the guide rate in px/s
// times the scale in arcsec/px is the pulse rate in arcsec/s, then the mount's steps per degree. null without a
// calibration, the rows or a value.
function blSteps() {
  const bl = S.rows.find((r) => r.key === "decbl"), st = S.rows.find((r) => r.key === "decsteps");
  if (!g || !g.calibrated || !bl || !st || !(g.backlash > 0)) return null;
  const n = Math.round(g.backlash / 1000 * g.rateDec * g.scale / 3600 * (st.value / 10 ** st.dec));
  // the calibration measures at most its first South (9.999 s since v0.22): at that ceiling the real backlash is
  // larger (measure it by hand); an older calibration's 5 s ceiling is not told apart from a real 5 s
  return n > 0 ? { row: bl, n: Math.min(n, bl.max), clamped: g.backlash >= 9990 } : null;
}
let calKey = "";
function renderGuide() {
  const off = !g;
  for (const id of ["gdAutoS", "gdCentreGoto", "gdExp", "gdGain", "gdAggrRa", "gdAggrDec", "gdMinPx", "gdMaxMs", "gdDecMode", "gdSettle"]) $(id).disabled = off;
  if (off) {
    $("gdCals").replaceChildren();
    calKey = "";
    return void ($("gdSetMsg").textContent = t("noBridge"));
  }
  const key = JSON.stringify([g.cals, g.position, g.state, getLang()]);
  if (key !== calKey) { // rebuilt only when it changes, so a tap on Calibrate is never lost to a redraw
    calKey = key;
    $("gdCals").replaceChildren(...POS.map(calRow));
  }
  if (g.state === "calibrating") $("gdSetMsg").textContent = t("gdCalibrating", Math.max(1, Math.min(g.step, 6)));
  else if (g.state === "failed" && g.error) $("gdSetMsg").textContent = t("fail", errText(g.error));
  else if (g.calibrated) $("gdSetMsg").textContent = t("gdCalInfo", g.angle.toFixed(0), g.rateRa.toFixed(1), g.rateDec.toFixed(1),
    Math.round(g.backlash), g.scale.toFixed(2), (g.calScale ?? 0).toFixed(2));
  else $("gdSetMsg").textContent = "";
  const b = blSteps();
  $("gdBlApply").hidden = !b || g.state === "calibrating";
  if (b) $("gdBlApply").textContent = t(b.clamped ? "gdBlAtLeast" : "gdBlApply", b.n);
  $("gdBlApply").disabled = !!b && b.clamped;
  const s = g.set;
  if (document.activeElement !== $("gdAutoS")) $("gdAutoS").checked = !!s.auto;
  if (document.activeElement !== $("gdCentreGoto")) $("gdCentreGoto").checked = !!s.centreGoto;
  val("gdExp", s.exp);
  val("gdGain", gainOpt(s.gain));
  val("gdAggrRa", s.aggrRa);
  val("gdAggrDec", s.aggrDec);
  val("gdMinPx", s.minPx);
  val("gdMaxMs", s.maxMs);
  val("gdDecMode", s.decMode);
  val("gdSettle", s.settle);
}
// A post's or the backlash button's answer goes to #gdPostMsg (kept until the next one); the poll writes only #gdSetMsg.
async function guidePost(body, ok = 200) {
  const r = await postJson("/api/guide", body);
  $("gdPostMsg").textContent = r.status === ok ? "" : t("fail", errText(r.j.error ?? r.status));
  setTimeout(load, 500);
  return r.status === ok;
}
// The stored loop exposure and gain are used; the date names the calibration (the phone's UTC).
const calibrate = () => guidePost({ calibrate: true, time: utcNow() }, 202);
// One tap: the measured DEC backlash into the Drive's DEC backlash row (GoTos, jogs; the guide pulses already use it).
$("gdBlApply").onclick = async () => {
  const b = blSteps();
  if (!b || b.clamped || !link.up) return;
  const ok = (await send(":XCS" + b.row.id + "," + b.n + "#")) === "1";
  if (ok) { b.row.value = b.n; emit("rows"); }
  $("gdPostMsg").textContent = ok ? t("gdBlApplied", b.n) : t("refusedRow", b.row.min, b.row.max);
};
$("gdAutoS").onchange = (e) => guidePost({ auto: e.target.checked });
$("gdCentreGoto").onchange = (e) => guidePost({ centreGoto: e.target.checked });
$("gdDecMode").onchange = (e) => guidePost({ decMode: e.target.value });
for (const [id, key, digits] of [["gdExp", "exp", 1], ["gdGain", "gain", 0], ["gdAggrRa", "aggrRa", 2], ["gdAggrDec", "aggrDec", 2],
  ["gdMinPx", "minPx", 2], ["gdMaxMs", "maxMs", 0], ["gdSettle", "settle", 0]])
  $(id).onchange = (e) => {
    const v = +e.target.value;
    if (e.target.value === "" || !isFinite(v)) return void ($("gdPostMsg").textContent = t("fail", errText("invalid")));
    guidePost({ [key]: Math.round(v * 10 ** digits) / 10 ** digits });
  };

// ---- Camera temperature sensor (GET/POST /api/cam "ntc": On/Off, the thermistor's B and R25, the divider resistor) ----
function renderNtc() {
  for (const id of ["ntcOn", "ntcB", "ntcR25", "ntcRf"]) $(id).disabled = !ntc;
  if (!ntc) return;
  if (document.activeElement !== $("ntcOn")) $("ntcOn").checked = !!ntc.on;
  val("ntcB", ntc.b);
  val("ntcR25", ntc.r25);
  val("ntcRf", ntc.rf);
}
async function ntcPost(body, again) {
  const r = await postJson("/api/cam", { ntc: body });
  // 409 guiding: finder guiding gives the camera to Live first (as cam.js's settings do); once more after that.
  if (r.status === 409 && r.j.error === "guiding" && !again) return void setTimeout(() => ntcPost(body, true), 2500);
  $("ntcMsg").textContent = r.status === 202 ? "" : r.status === 400 ? t("ntcBad") : t("fail", errText(r.j.error ?? r.status));
  setTimeout(load, 400);
}
$("ntcOn").onchange = (e) => ntcPost({ on: e.target.checked });
for (const [id, key] of [["ntcB", "b"], ["ntcR25", "r25"], ["ntcRf", "rf"]])
  $(id).onchange = (e) => {
    const v = +e.target.value;
    if (e.target.value === "" || !isFinite(v)) {
      $("ntcMsg").textContent = t("ntcBad");
      return void setTimeout(load, 0); // the field goes back to the stored value
    }
    ntcPost({ [key]: v });
  };

// ---- page life ----
async function load() {
  const [d, b, c] = await Promise.all([getJson("/api/cam/darks"), getJson("/api/guide"), getJson("/api/cam")]);
  darks = d || darks;
  g = b && b.ok === false ? null : b;
  ntc = (c && c.ntc) || ntc;
  renderDarks();
  renderGuide();
  renderNtc();
}
function follow() {
  clearInterval(timer);
  if (S.page !== "settings" || sub !== "cam") return;
  wasRunning = false;
  load().then(checkDarks);
  // ponytail: HTTP every 2 s (a calibration's steps, a dark run's count), no push subscription from Settings; upgrade:
  // wantPush("guide"/"ses") here once a second module may own a topic.
  timer = setInterval(() => { if (shown()) load(); }, 2000);
}
on("sub", (s) => { sub = s; follow(); }); // also on opening Settings (setup.js sends the shown tab)
on("page", (p) => { if (p !== "settings") clearInterval(timer); });
on("show", () => { if (shown()) load(); });
on("lang", () => { calKey = ""; if (S.page === "settings" && sub === "cam") { renderDarks(); renderGuide(); renderNtc(); } });
