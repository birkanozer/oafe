// Camera page: the camera status (GET/POST /api/cam), the image with its overlays, Frame / Live, the view settings
// sheet and the Framing card (the camera button's single shot is a session of one frame: ses.js). Frame (finder: Guide view) is Iris's loop of short RAW exposures
// (GET/POST /api/cam/frame): each comes as a stretched grey preview (?img=1, fetched when "frame" changes, one at a
// time); the status GET (1 s, ?run= renews the loop's 15 s lease, ?centre= a leased Centre on target) carries the
// histogram, Keep centred, Centre on target and the nudge result. Live is the MJPEG stream (GET /stream on
// the page's own origin, one viewer). The loop and the stream are stopped whenever this page is left or hidden. The imaging
// session and the last stack are ses.js, guiding guide.js, the optics dropdown optics.js.
import { t, errText } from "./text.js";
import { pid } from "./pid.js";
import { $, notify, S, on, emit, getJson, postJson, fetchBlob, sleep, gainOpt, liveView } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import { getOptics } from "./optics.js";
import { reasonText } from "./guide.js";
import * as A from "./astro.js";

let cam = null, f = null, mode = "frame", zoom = 1, timer = 0, ticks = 0;
let run = 0, centreRun = 0, startAt = 0, starting = false, polling = false;
let streaming = false, liveTries = 0, liveTimer = 0, fetching = false, shown = 0, viewed = false;
let noteMsg = "", lastNudgeErr = "", centreOld = null, centreSaid = null, held = null, nudgeAt = 0;
const img = $("camImg");
const showing = () => S.page === "camera" && !document.hidden;
const camOk = () => !!cam && cam.ok;
const finder = () => (getOptics() || {}).position === "finder";
// An imaging session or a dark run holds the camera (S.ses: ses.js); "metering" (Auto's probe frame) counts as running.
export const sesBusy = () => !!S.ses && (["metering", "exposing", "saving", "stacking"].includes(S.ses.state) || S.ses.pairs > 0);
// The phone's UTC time for file names and DATE-OBS: "20261129T210304Z".
export const utcNow = () => new Date().toISOString().replace(/[-:]/g, "").replace(/\.\d+Z$/, "Z");

// Frame exposure and gain, kept per phone (Iris's loop takes them at start and on every change).
const fset = { exp: 2, gain: 8 };
try { Object.assign(fset, JSON.parse(localStorage.getItem("oac-frame")) || {}); } catch (e) { /* defaults */ }
fset.gain = gainOpt(fset.gain); // a gain kept before the x8 cap (x16) shows as x8
for (const [id, k, d] of [["frExp", "exp", "2"], ["frGain", "gain", "8"]]) {
  $(id).value = String(fset[k]);
  if ($(id).selectedIndex < 0) $(id).value = d;
  fset[k] = +$(id).value;
}

// ---- Frame loop ----
// Autofocus (adjust.js's card, on this page too) decodes the live view's frames: no Frame loop while it runs.
const afBusy = () => !!S.af && S.af.state === "running";
async function startFrame() {
  if (starting || mode !== "frame" || !showing() || !camOk() || sesBusy() || afBusy() || Date.now() < startAt) return;
  starting = true;
  stopStream();
  const r = await postJson("/api/cam/frame", { start: true, exp: fset.exp, gain: fset.gain, keep: $("frKeep").checked });
  starting = false;
  // A refusal is tried again later: soon for live / busy (Live or finder guiding hands the camera over), else in 10 s.
  startAt = Date.now() + (r.status === 202 ? 3000 : ["live", "busy"].includes(r.j.error) ? 2500 : 10000);
  if (r.status === 202 && (!showing() || mode !== "frame")) return void postJson("/api/cam/frame", { stop: true }); // left meanwhile
  if (r.status === 202) run = r.j.run || run; // the note goes when a frame comes (poll)
  else noteMsg = t("camLoopFail", errText(r.j.error ?? r.status));
  renderView();
}
// Ends the loop and waits until the camera is free (a session or a dark run is refused "busy" while it runs). The loop
// stays off for 15 s, until the job's status shows it running (then sesBusy keeps it off); holdLoop(0) after a refusal.
export const holdLoop = (ms) => { startAt = Date.now() + ms; };
export async function stopLoop() {
  run = 0;
  holdLoop(15000);
  await postJson("/api/cam/frame", { stop: true });
  // The loop ends after its current exposure (up to 10 s) and the sensor's teardown: wait up to exp x 3 + 5 s.
  const end = Date.now() + ((f && f.exp) || 10) * 3000 + 5000;
  while (Date.now() < end) {
    const s = await getJson("/api/cam/frame");
    if (!s || s.loop === "off" || s.loop === "failed") return;
    await sleep(250);
  }
}

async function poll() {
  if (polling) return;
  polling = true;
  const q = [];
  if (run && mode === "frame") q.push("run=" + run);
  if (centreRun) q.push("centre=" + centreRun);
  const s = await getJson("/api/cam/frame" + (q.length ? "?" + q.join("&") : ""));
  polling = false;
  if (!s || !showing()) return;
  f = s;
  if (s.loop === "running" && mode === "frame") {
    run = s.run;
    if (s.frame > 0) noteMsg = "";
  } else if (s.loop === "off" || s.loop === "failed") {
    if (run && s.loop === "failed") {
      noteMsg = t("camLoopFail", errText(s.error));
      startAt = Math.max(startAt, Date.now() + 10000); // a loop that fails on its own: try again later, not every 3 s
    }
    run = 0;
    startFrame(); // the lease ran out, Live or a session ended it: back on while Frame is shown
  }
  const c = s.centre;
  if (centreRun && c && c.seq !== centreOld && !["exposing", "solving", "moving", "settling"].includes(c.state)) { // this page's own Centre ended
    centreRun = 0;
    centreSaid = c.seq;
    notify("frCentre", centreText(c), c.state === "done");
  }
  const ne = (s.nudge && s.nudge.error) || "";
  if (ne && ne !== lastNudgeErr && Date.now() - nudgeAt < 5000) notify("frTitle", t("frNudgeFail", errText(ne))); // this page's nudge, not an old one
  lastNudgeErr = ne;
  // Iris's Keep centred, while its loop runs at the eyepiece (at the finder it stays off: guiding does that job)
  if ($("frKeep") !== document.activeElement && s.loop === "running" && s.keep && !finder()) $("frKeep").checked = !!s.keep.on;
  frameImg();
  renderView();
  renderHist();
}

// Fetched as a blob, so the shown picture stays until the next one is here: a 204 (the previous preview still being sent,
// or none yet) or a 503 keeps it, and the next frame tries again.
let blobUrl = "";
async function frameImg() {
  if (mode !== "frame" || fetching || !f || f.loop !== "running" || !(f.frame > 0) || f.frame === shown) return;
  fetching = true;
  shown = f.frame;
  try {
    const u = await fetchBlob("/api/cam/frame?img=1");
    if (u && mode !== "frame") URL.revokeObjectURL(u);
    else if (u) {
      img.src = u;
      if (blobUrl) URL.revokeObjectURL(blobUrl);
      blobUrl = u;
    }
  } catch (e) {
    /* the next frame */
  }
  fetching = false;
}

// One frame for Point's Arrived card and Camera view: the loop for its first preview, then off (no Keep centred).
// ponytail: the Camera page's frame exposure and gain (oac-frame); no own picker for Point.
// -> {url (a blob URL; the caller revokes it), exp, gain} or {error}.
export async function oneFrame() {
  const r = await postJson("/api/cam/frame", { start: true, exp: fset.exp, gain: fset.gain, keep: false });
  if (r.status !== 202) return { error: r.j.error ?? r.status };
  try {
    for (let i = 0; i < 40; i++) { // the longest frame exposure (10 s) plus the start and a slow preview
      await sleep(1000);
      const s = await getJson("/api/cam/frame?run=" + (r.j.run || 0));
      if (s && (s.loop === "off" || s.loop === "failed")) return { error: s.error || "stopped" };
      if (!s || !(s.frame > 0)) continue;
      const u = await fetchBlob("/api/cam/frame?img=1").catch(() => null);
      if (u) return { url: u, exp: +s.exp, gain: s.gain };
    }
    return { error: "timeout" };
  } finally {
    if (S.page !== "camera") postJson("/api/cam/frame", { stop: true }); // Open in Camera meanwhile: the page's own loop now
  }
}

// ---- Live ----
function startStream() {
  if (mode !== "live" || streaming || !showing() || !camOk() || sesBusy()) return;
  streaming = true;
  viewed = false;
  liveView(true);
  img.src = "/stream?id=" + pid + "&" + Date.now(); // control only (Iris's prime rule)
}
function stopStream() {
  clearTimeout(liveTimer);
  if (!streaming) return;
  streaming = false;
  liveView(false);
  img.removeAttribute("src"); // aborts the request, so Iris frees its one viewer slot
}
img.onload = () => { if (mode === "live") liveTries = 0; };
img.onerror = () => {
  if (mode !== "live" || !streaming) return;
  streaming = false;
  liveView(false);
  // The Frame loop and finder guiding give the camera up after one refused stream request: try again for ~20 s.
  if (++liveTries < 10) liveTimer = setTimeout(startStream, 2000);
  else { noteMsg = t("camNoStream"); renderView(); }
};

// Autofocus from this page: the view goes to Live (the Frame loop hands the camera over first), so its sweep is seen;
// on false (the run ended, or its start was refused) back to the view it came from.
let afFrom = "";
export async function autofocusView(on) {
  if (on) {
    afFrom = mode;
    return setMode("live");
  }
  const m = afFrom;
  afFrom = "";
  if (!m) return;
  if (S.page === "camera") return setMode(m);
  mode = m; // ended while another page showed: the Camera page opens in the view the run started from
}
async function setMode(m) {
  if (m === mode) return;
  mode = m;
  zoom = 1;
  liveTries = 0;
  noteMsg = "";
  stopStream();
  img.removeAttribute("src");
  shown = 0;
  if (m === "live") {
    if (run) await stopLoop(); // the clean hand-over: the stream gets the camera at once
    startStream();
  } else {
    startAt = 0;
    startFrame();
  }
  renderView();
  if (!$("vset").hidden) openSet();
}
for (const b of $("camMode").querySelectorAll("button")) b.onclick = () => setMode(b.dataset.m);
$("camZoomB").onclick = () => { // zoom 1/2/4x on the crosshair (Frame at the eyepiece): the whole image is the button
  if (mode !== "frame" || finder()) return;
  zoom = zoom === 4 ? 1 : zoom * 2;
  renderView();
};

// ---- Render ----
const stretchK = () => 1 + ((+$("frStretch").value - 1) / 99) * 3; // white point 255/k of the preview (page side)
function renderView() {
  const o = getOptics(), fin = finder(), live = mode === "live", c = f && f.centre;
  const busy = sesBusy(), cBusy = !!c && ["exposing", "solving", "moving", "settling"].includes(c.state);
  $("camEye").hidden = fin;
  $("sesQuick").hidden = fin || $("sesStart").hidden;
  for (const b of $("camMode").querySelectorAll("button")) {
    const sel = b.dataset.m === mode;
    b.classList.toggle("on", sel);
    b.setAttribute("aria-pressed", String(sel));
    b.disabled = busy || (b.dataset.m === "frame" && afBusy());
  }
  $("camMode").querySelector("[data-m=frame]").textContent = t(fin ? "camGuideView" : "camFrame");
  $("camCog").hidden = fin && !live; // the finder's guide frames take the guide settings (Settings › Camera)
  img.style.setProperty("--z", live || fin ? 1 : zoom);
  $("camZoomB").hidden = live || fin;
  $("camZoomB").setAttribute("aria-label", t("camZoom", zoom));
  img.style.setProperty("--k", live || $("frAuto").checked ? 1 : stretchK());
  const tl = [];
  if (o && o.scale > 0) tl.push(t("camFov", o.fovW.toFixed(2), o.fovH.toFixed(2), o.scale.toFixed(2)) + (zoom > 1 && !live && !fin ? " · " + t("camZoom", zoom) : ""));
  // The target's distance from centre on every frame (Iris carries the last Centre's solve by the field's shift);
  // during a Centre's move, the solve's own offset.
  const going = f && f.loop === "running", off = going && typeof f.dist === "number" ? f.dist
    : c && typeof c.off === "number" && ["moving", "settling"].includes(c.state) ? c.off : null;
  if (!live && !fin && off !== null) tl.push(t("camOff", off.toFixed(1)));
  $("camTL").textContent = tl.join("\n");
  // Guide view (finder): the frame's brightest star boxed with its SNR (the guider matches the whole field; this is its
  // brightest star). Its position is in the 639x480 preview's pixels.
  const st = !live && fin && going && f.star, box = $("camStar");
  box.hidden = !st;
  if (st) {
    box.style.left = ((st.x + 0.5) / f.w) * 100 + "%";
    box.style.top = ((st.y + 0.5) / f.h) * 100 + "%";
    $("camStarSnr").textContent = t("camSnr", Math.round(st.snr));
  }
  $("camBL").textContent = !camOk() ? "" : (live ? cam.sensor + " · " + cam.width + "×" + cam.height + " · " + cam.fps + " fps"
    : f && f.loop === "running" ? cam.sensor + " · RAW · " + +f.exp + " s x" + f.gain + (f.preview === "big" ? " · " + t("camBig") : "") : cam.sensor)
    + (cam.ntc && cam.ntc.on ? " · " + (typeof cam.ntc.c === "number" ? cam.ntc.c.toFixed(1) : "--") + " °C" : "");
  $("camNote").textContent = busy ? t(S.ses.pairs > 0 ? "camDarkRun" : "camSession") : cam && !cam.ok ? t("camStarting") : noteMsg;
  // A single shot is a session: eyepiece only, like the session card (at the finder the automatic guide loop holds the camera).
  $("camSave").hidden = fin;
  $("camSave").disabled = !camOk() || busy || !S.sesReady;
  $("frCentre").disabled = cBusy || busy || live;
  for (const b of $("frNudge").querySelectorAll("button")) b.disabled = cBusy || busy;
  if (held && held.b.disabled) release();
  $("frMsg").textContent = c && c.seq === centreSaid ? "" : centreText(c); // an end its alert has said is not said again
  $("frKeepMsg").textContent = keepText(f && f.keep);
}

export function centreText(c) {
  if (!c || c.state === "idle") return "";
  const n = Math.max(1, c.round || 0), of = c.rounds || 3;
  switch (c.state) {
    case "exposing": case "solving": return t("ctRound", n, of);
    case "moving": case "settling": return t("ctMoving", n, of, (c.off || 0).toFixed(1));
    case "done": return t("ctDone", (c.off || 0).toFixed(1));
    case "skipped": return t("ctSkipped", c.error === "off" ? t("ctOffSkip") : errText(c.error)); // "off" elsewhere: a 503 body
    default: return t("ctFailed", c.error === "rounds" ? t("ctRounds") : c.error === "diverging" ? t("ctDiverging") : errText(c.error));
  }
}

function keepText(k) {
  if (!k || !$("frKeep").checked) return "";
  switch (k.state) {
    case "on": return t("kpOn");
    case "paused": return t("kpPaused", reasonText(k.reason));
    case "waiting": return t("kpWaiting", reasonText(k.reason));
    case "failed": return t("kpFailed", errText(k.reason));
    default: return k.reason ? t("kpOff", reasonText(k.reason)) : "";
  }
}

// Iris's histogram (64 bins of 4 ADU, fullest 1000) with its black and white points; with the page's own stretch
// the white line moves to where the preview now clips.
function renderHist() {
  const h = f && f.hist;
  if (!h || !h.length) return void $("histP").setAttribute("d", "");
  $("histP").setAttribute("d", "M0 36" + h.map((v, i) => { const y = (36 - (v * 34) / 1000).toFixed(1); return " L" + i + " " + y + " L" + (i + 1) + " " + y; }).join("") + " L64 36 Z");
  const w = $("frAuto").checked ? f.white : f.black + (f.white - f.black) / stretchK();
  for (const [id, v] of [["histB", f.black], ["histW", w]]) {
    $(id).setAttribute("x1", (v / 4).toFixed(2));
    $(id).setAttribute("x2", (v / 4).toFixed(2));
  }
}

function renderCam() {
  const no = !cam || (!cam.ok && cam.state !== "starting");
  $("camNo").hidden = !no;
  $("camAll").hidden = no;
  $("camNoWhy").textContent = !cam ? t("noIris") : t("camFailed", cam.error || "?");
  if (no) {
    closeSet(false);
    stopStream();
  }
  if (!camOk()) return;
  const sizes = cam.sizes || [], sel = $("camSize");
  if (sel.options.length !== sizes.length) sel.replaceChildren(...sizes.map((s) => Object.assign(document.createElement("option"), { value: s, textContent: s })));
  val("camSize", cam.framesize);
  val("camQuality", cam.quality);
  $("camAec").checked = cam.aec;
  $("camExposure").max = cam.exposureMax;
  val("camExposure", cam.exposure);
  $("camExposure").disabled = cam.aec;
  $("camAgc").checked = cam.agc;
  val("camGain", gainOpt(cam.gain));
  $("camGain").disabled = cam.agc;
  $("camVflip").checked = cam.vflip;
  $("camHmirror").checked = cam.hmirror;
}
// A periodic refresh must not move a field or slider under the user's finger.
const val = (id, v) => { if (document.activeElement !== $(id)) $(id).value = v; };

// Motus's last target as {label, id}: named as Point named it when that GoTo came from this page (a Centre's aim
// reads back a few arcmin off the target, so the name holds within 0.5°), else RA/Dec of date with no id; null: none.
// The target line and the session's target name (ses.js) both take it from here.
export function targetOf() {
  const x = S.xu, g = S.goto;
  if (!x || !x.target) return null;
  const ra = x.tgtRa / 240, dec = x.tgtDec / 3600;
  return g && A.separation(ra, dec, g.ra, g.dec) < 0.5 ? g : { label: A.fmtRa(ra) + " " + A.fmtDec(dec, ":"), id: "" };
}
function renderTarget() {
  const tg = targetOf();
  $("camTgt").textContent = tg ? tg.label : "-";
}

function labels() {
  $("camCog").setAttribute("aria-label", t("camCog"));
  $("camSave").setAttribute("aria-label", t("camSave"));
  $("camCog").title = t("camCog");
  $("camSave").title = t("camSave");
}
labels();

// ---- View settings sheet: Live = the sensor controls, Frame = histogram, stretch, frame exposure and gain ----
function openSet() {
  const live = mode === "live";
  $("vsetT").textContent = t(live ? "vsLive" : "vsFrame");
  $("camCtl").hidden = !live;
  $("vsFrame").hidden = live;
  $("vset").hidden = false;
  $("camCog").setAttribute("aria-expanded", "true");
  $("vsetX").focus({ preventScroll: true });
  // the image stays visible above the sheet: it goes up under the header
  window.scrollTo({ top: $("camView").getBoundingClientRect().top + scrollY - document.querySelector("header").offsetHeight - 8, behavior: "smooth" });
  renderHist();
}
export function closeSet(refocus) {
  if ($("vset").hidden) return;
  $("vset").hidden = true;
  $("camCog").setAttribute("aria-expanded", "false");
  if (refocus) $("camCog").focus({ preventScroll: true });
}
$("camCog").onclick = () => ($("vset").hidden ? openSet() : closeSet(true));
$("vsetX").onclick = () => closeSet(true);
document.addEventListener("keydown", (e) => { // capture: before the picker and help close themselves on this Escape
  if (e.key !== "Escape" || $("vset").hidden) return;
  const pick = $("pick"), help = $("helpSheet");
  if ((pick && !pick.hidden) || (help && !help.hidden) || !$("ask").hidden) return;
  closeSet(true);
}, true);
on("ask", () => closeSet(false));

async function set(body, again) {
  const r = await postJson("/api/cam", body);
  // 409 guiding: finder guiding gives the camera to Live first (the request asked it to); once more after that.
  if (r.status === 409 && r.j.error === "guiding" && !again) return void setTimeout(() => set(body, true), 2500);
  notify("camCog", r.status === 202 ? "" : t("fail", errText(r.j.error ?? r.status)));
  setTimeout(load, 400); // applied between frames
}
$("camSize").onchange = (e) => set({ framesize: e.target.value });
$("camQuality").onchange = (e) => set({ quality: +e.target.value });
$("camExposure").onchange = (e) => set({ exposure: +e.target.value });
$("camGain").onchange = (e) => set({ gain: +e.target.value });
for (const k of ["aec", "agc", "vflip", "hmirror"]) $("cam" + k[0].toUpperCase() + k.slice(1)).onchange = (e) => set({ [k]: e.target.checked });
$("frAuto").onchange = (e) => {
  $("frStretch").disabled = e.target.checked;
  renderView();
  renderHist();
};
$("frStretch").oninput = () => { renderView(); renderHist(); };
for (const [id, k] of [["frExp", "exp"], ["frGain", "gain"]])
  $(id).onchange = async (e) => {
    fset[k] = +e.target.value;
    try { localStorage.setItem("oac-frame", JSON.stringify(fset)); } catch (er) { /* not kept */ }
    if (!run) return;
    const r = await postJson("/api/cam/frame", { start: true, exp: fset.exp, gain: fset.gain }); // a running loop takes them
    notify("camCog", r.status === 202 ? "" : t("camLoopFail", errText(r.j.error ?? r.status)));
  };

// ---- Framing: Centre on target, nudges (hold to repeat), Keep centred ----
$("frCentre").onclick = async () => {
  notify("frCentre", "");
  $("frCentre").disabled = true;
  centreOld = f && f.centre ? f.centre.seq : null;
  const r = await postJson("/api/cam/frame", { centre: true, lease: true, time: utcNow() }); // Motus's target
  if (r.status === 202) centreRun = r.j.run || 0;
  else notify("frCentre", t("ctFailed", errText(r.j.error ?? r.status)));
  poll();
};
async function nudge(b) {
  nudgeAt = Date.now(); // its result comes in the frame status (polled a few seconds after, also in Live)
  const r = await postJson("/api/cam/frame", { nudge: b.dataset.n });
  if (r.status === 202) notify("frTitle", "");
  else if (r.j.error !== "rate") notify("frTitle", t("frNudgeFail", errText(r.j.error ?? r.status))); // a repeat inside 250 ms: harmless
  renderView();
}
function release() {
  if (!held) return;
  clearInterval(held.timer);
  held = null;
}
for (const b of $("frNudge").querySelectorAll("button")) {
  b.onpointerdown = (e) => {
    if (b.disabled || e.button > 0) return;
    release();
    nudge(b);
    held = { b, timer: setInterval(() => nudge(b), 400) }; // above Iris's 250 ms rate limit
  };
  b.onpointerup = b.onpointercancel = b.onpointerleave = release;
  b.onclick = (e) => { if (e.detail === 0) nudge(b); }; // a keyboard press: one nudge (a tap already sent its own)
}
$("frKeep").onchange = async (e) => {
  const r = await postJson("/api/cam/frame", { keep: e.target.checked });
  if (r.status !== 200) e.target.checked = !e.target.checked;
  notify("frKeep", r.status === 200 ? "" : t("fail", errText(r.j.error ?? r.status)));
  renderView();
};

// ---- Status, page life ----
async function load() {
  cam = (await getJson("/api/cam")) || cam; // one lost reply keeps the last status (and the stream)
  update(null);
  if (mode === "frame") startFrame();
  else startStream();
  poll();
}
function update(c) {
  const was = camOk();
  if (c) cam = c;
  // Iris ends the stream of a phone that takes no frame for 2 s (weak WiFi); the browser says nothing, the picture just
  // stands still: ask again.
  if (streaming && c && c.viewer) { viewed = true; liveTries = 0; }
  else if (streaming && c && viewed) img.onerror();
  if (!was && camOk()) startStream(); // Live was chosen while the Frame loop still held the camera
  renderCam();
  renderTarget();
  renderView();
  emit("cam", cam);
}
$("camRetry").onclick = async () => {
  if (cam && !cam.ok && cam.state === "failed") await postJson("/api/cam", { init: true });
  noteMsg = "";
  load();
};
function leave() {
  release();
  stopStream();
  if (run) {
    run = 0;
    postJson("/api/cam/frame", { stop: true });
  }
}
on("push:cam", (c) => { if (S.page === "camera") update(c); });
on("page", (p) => {
  clearInterval(timer);
  wantPush("cam", p === "camera");
  if (p !== "camera") {
    closeSet(false);
    return leave();
  }
  load();
  timer = setInterval(async () => {
    if (document.hidden) return;
    if (++ticks % 3 === 0 && !pushed("cam")) update(await getJson("/api/cam"));
    if (run || centreRun || Date.now() - nudgeAt < 3000 || (mode === "frame" && !sesBusy())) poll(); // nothing else needs it
  }, 1000);
});
// A session or a dark run started or ended (ses.js): the view stands down for it and comes back after it.
let wasBusy = false;
on("ses", () => {
  const busy = sesBusy();
  if (busy && !wasBusy) stopStream();
  if (!busy && wasBusy && S.page === "camera") {
    startAt = 0;
    if (mode === "live") startStream();
    else startFrame();
  }
  wasBusy = busy;
  if (S.page === "camera") renderView();
});
on("optics", () => { if (S.page === "camera") renderView(); });
let wasAf = false;
on("af", () => {
  const a = afBusy();
  if (wasAf && !a) autofocusView(false); // a run ended: back to the view it started from
  wasAf = a;
  if (S.page === "camera") renderView();
});
on("xu", () => { if (S.page === "camera") renderTarget(); });
on("stop", () => { release(); centreRun = 0; }); // a STOP ends the Centre: no alert for it
on("hide", leave);
on("show", () => { if (S.page === "camera") load(); });
on("lang", () => {
  labels();
  if (S.page !== "camera") return;
  renderView();
  if (!$("vset").hidden) openSet();
});
