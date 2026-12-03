// Camera: live view (<img> on the bridge's MJPEG port), settings (POST /api/cam), captures to the SD card and imaging
// sessions (POST/GET /api/cam/session: long RAW exposures to the card, stacked on the bridge, preview via /api/cam/file).
// The live view takes one viewer only, so the stream is closed whenever this page is left or hidden.
import { t, errText } from "./text.js";
import { $, S, on, el, ask, getJson, postJson, stopMark, stopped } from "./ui.js";
import { pushed, wantPush } from "./push.js";

let cam = null, streaming = false, timer = 0, ses = null, sesShown = "", darks = null, darkNote = "";
const img = $("camImg");

// A dark run (Create dark frames, or the one pair of the box below) keeps the camera between its sessions: "pairs" is in
// the session status while it runs.
const darkRunning = () => !!ses && ses.pairs > 0;
const sesRunning = () => !!ses && (["exposing", "saving"].includes(ses.state) || darkRunning());

function startStream() {
  if (!cam || !cam.ok || streaming || document.hidden || S.page !== "camera" || sesRunning() || S.guideLoop) return;
  streaming = true;
  $("camNote").textContent = "";
  img.src = "http://" + location.hostname + ":" + cam.streamPort + "/stream?" + Date.now();
}
function stopStream() {
  streaming = false;
  img.removeAttribute("src"); // aborts the request, so the bridge frees its one viewer slot
}
img.onerror = () => {
  if (!streaming) return;
  streaming = false;
  $("camNote").textContent = t("camNoStream");
  $("camRetry").hidden = false;
};

async function load() {
  [cam, ses, darks] = await Promise.all([getJson("/api/cam"), getJson("/api/cam/session"), getJson("/api/cam/darks")]);
  render();
  renderDarkSet();
  renderSession();
  startStream();
}

// ---- Imaging session ----
function renderSession() {
  const run = sesRunning(), busy = run || (!!ses && ses.state === "stacking");
  $("sesStart").disabled = busy || !cam || !cam.ok;
  $("darkMake").disabled = busy || !cam || !cam.ok;
  $("sesStop").hidden = !busy; // also while stacking: a stop ends the stack (the frames stay)
  $("camShot").disabled = $("camShot").disabled || busy;
  if (run && streaming) stopStream();
  if (run) $("camNote").textContent = t("camSession");
  if (!ses) return;
  const id = ses.id, n = ses.count, k = ses.done;
  $("sesMsg").textContent =
    ses.state === "idle" ? t("sesIdle")
    : ses.state === "exposing" ? t("sesExposing", id, k + 1, n)
    : ses.state === "saving" ? t("sesSaving", id, k + 1, n)
    : ses.state === "stacking" ? t("sesStacking", id, k || ses.stacked)
    : ses.state === "done" ? (ses.stack ? t("sesDone", id, k, n) : t("sesDoneNoStack", id, k, n))
    : t("sesFailed", id, errText(ses.error), k);
  if (darkRunning())
    $("sesMsg").textContent =
      ses.pair === 0 ? t("darkStarting")
      : ses.state === "exposing" || ses.state === "saving" ? t("darkProgress", ses.pair, ses.pairs, ses.exp, ses.gain, k + 1, n)
      : ses.state === "stacking" ? t("darkStacking", ses.pair, ses.pairs)
      : t("darkNext", ses.pair, ses.pairs);
  else if (darkNote && !run && ses.state !== "stacking") $("sesMsg").textContent = darkNote;
  // More than ~1 % of the last frame at 250 ADU or more (the bridge says "over"): shorter exposure or less gain.
  $("sesOver").hidden = !(run && ses.over);
  if (run && ses.over) $("sesOver").textContent = t("sesOver", ses.sat.toFixed(1));
  renderFiles();
  if (ses.state === "done" && ses.stack && ses.stack !== sesShown) {
    sesShown = ses.stack;
    $("sesImg").src = "/api/cam/file?path=" + encodeURIComponent(ses.stack) + "&t=" + Date.now();
  }
}

// Download links for the last session's files, full size from the card (GET /api/cam/file, always an attachment).
let filesKey = "";
function renderFiles() {
  const id = ses.id, n = ses.done, end = ses.state === "done" || ses.state === "failed";
  const key = end && id && n > 0 ? [id, n, ses.stack, ses.fits].join("|") : "";
  if (key === filesKey) return;
  filesKey = key;
  const box = $("sesFiles");
  box.textContent = "";
  if (!key) return;
  const link = (path, label, parent = box) => {
    const a = document.createElement("a");
    a.href = "/api/cam/file?path=" + encodeURIComponent(path);
    a.textContent = label;
    a.download = path.split("/").pop(); // saved to the phone, never opened in place of the page
    parent.append(a);
  };
  if (ses.stack) link(ses.stack, t("sesStackJpg"));
  if (ses.fits) link(ses.fits, t("sesStackFits"));
  link(`OAFE/RAW/${id}/session.txt`, "session.txt");
  const d = document.createElement("details"), s = document.createElement("summary");
  s.textContent = t("sesFrames", n);
  d.append(s);
  for (let k = 1; k <= n; k++) link(`OAFE/RAW/${id}/${id}_${String(k).padStart(4, "0")}.fits`, String(k), d);
  box.append(d);
}

// The phone's UTC time for the session id and DATE-OBS: "20261129T210304Z".
const utcNow = () => new Date().toISOString().replace(/[-:]/g, "").replace(/\.\d+Z$/, "Z");

async function startSession(body) {
  $("sesStart").disabled = true;
  const r = await postJson("/api/cam/session", body);
  if (r.status !== 202) $("sesMsg").textContent = t("fail", errText(r.j.error ?? r.status));
  stopStream();
  setTimeout(load, 500);
  return r.status === 202 ? r.j.id : "";
}

// ---- Dark frames: Create dark frames (the preset pairs), and the box that offers one pair for a light session ----
const minutes = (secs) => Math.max(1, Math.ceil(secs / 60));
let darkLater = null, lightAfterDark = null; // darkLater {exp, gain, id} (kept over a reload): ask when session id ends
try { darkLater = JSON.parse(localStorage.getItem("oae-darklater")); } catch (e) { /* none */ }
const keepLater = (v) => {
  darkLater = v;
  try { v ? localStorage.setItem("oae-darklater", JSON.stringify(v)) : localStorage.removeItem("oae-darklater"); } catch (e) { /* not kept */ }
};

// Which pairs (the list's, or {exp, gain}) lack a master dark, and how long they take: {todo, skip, secs}, or null. The
// card is read by the Link's own task, so the answer comes in the next status with a new chk.seq.
async function darkCheck(pair) {
  const base = ((await getJson("/api/cam/darks")) || {}).chk;
  if (!base) return null; // a Link without dark frames
  const r = await postJson("/api/cam/darks", pair ? { check: true, ...pair } : { check: true });
  if (r.status !== 202) return null;
  for (let i = 0; i < 40; i++) {
    await new Promise((ok) => setTimeout(ok, 250));
    const d = await getJson("/api/cam/darks");
    if (d && d.chk.seq !== base.seq) return d.chk;
  }
  return null;
}

// `light`: the session request that starts once this run is done (the "make it now" choice), else null.
let darkWatch = false; // a start was accepted and its run not seen to end yet (a run can end before the page sees it)
async function runDarks(pair, light = null) {
  darkNote = "";
  lightAfterDark = light;
  $("darkMake").disabled = true;
  const r = await postJson("/api/cam/darks", pair ? { start: true, ...pair } : { start: true });
  if (r.status !== 202) {
    lightAfterDark = null;
    darkNote = t("fail", errText(r.j.error ?? r.status));
    $("sesMsg").textContent = darkNote;
  } else darkWatch = true;
  stopStream();
  setTimeout(load, 500);
}

$("darkMake").onclick = async () => {
  $("sesMsg").textContent = "";
  $("darkMake").disabled = true; // the check takes a moment
  let started = false;
  try {
    const c = await darkCheck(null);
    if (!c) return void ($("sesMsg").textContent = t("fail", errText("timeout")));
    if (!c.todo) return void ($("sesMsg").textContent = t("darkAllThere", c.skip));
    const gb = Math.max(0.1, (c.todo * (darks ? darks.frames : 10) * 9.8) / 1000).toFixed(1); // 9.8 MB per RAW frame
    const q = t("darkAsk", c.todo, minutes(c.secs), gb) + (c.skip ? t("darkAskSkip", c.skip) : "");
    if (await ask(q, t("darkCapOn"))) {
      started = true; // the buttons stay off until the next status shows the run (or its refusal)
      await runDarks(null);
    }
  } finally {
    if (!started) renderSession();
  }
};

// A dark run ended (the session status lost "pairs"): what it did, and what waits for it.
let darkEnding = false;
async function darkEnded() {
  if (darkEnding) return;
  darkEnding = true;
  try {
    await darkEndedNow();
  } finally {
    darkEnding = false;
  }
}
async function darkEndedNow() {
  darks = (await getJson("/api/cam/darks")) || darks;
  if (!darks || darks.state === "running") return; // not over yet: the next status asks again
  darkWatch = false;
  darkNote =
    darks.state === "done" ? t("darkDone", darks.made, darks.skipped)
    : darks.state === "stopped" ? t("darkStopped", darks.made)
    : t("darkFailed", darks.made, errText(darks.error));
  $("sesMsg").textContent = darkNote;
  const light = lightAfterDark;
  lightAfterDark = null;
  if (light && darks.state === "done" && (await ask(t("darkThenLight"), t("sesStart")))) {
    darkNote = "";
    startSession({ ...light, time: utcNow() });
  }
}

// A light session ended and the user chose Later: the dark for its exposure and gain, now with the cap on.
async function darkLaterAsk() {
  const d = darkLater;
  keepLater(null);
  const c = await darkCheck({ exp: d.exp, gain: d.gain });
  const m = stopMark();
  if (c && c.todo && (await ask(t("darkLaterAsk", d.exp, d.gain, minutes(c.secs)), t("darkCapOn"))) && !stopped(m))
    runDarks({ exp: d.exp, gain: d.gain });
}

$("sesStart").onclick = async () => {
  const exp = +$("sesExp").value, count = +$("sesCount").value, gain = +$("sesGain").value;
  const target = $("sesTarget").value.trim();
  if (!(exp >= 0.01 && exp <= 50) || !Number.isInteger(count) || count < 1 || count > 999 || !Number.isInteger(gain) ||
      gain < 1 || gain > 16 || !/^[A-Za-z0-9-]{0,16}$/.test(target))
    return void ($("sesMsg").textContent = t("sesInvalid"));
  const body = { exp: Math.round(exp * 1000) / 1000, count, gain, time: utcNow() };
  if (target) body.target = target;
  darkNote = "";
  // No master dark for this exposure and gain: make it now, later, or go without.
  $("sesStart").disabled = true;
  $("darkMake").disabled = true;
  const c = await darkCheck({ exp: body.exp, gain });
  let later = false;
  if (c && c.todo) {
    const a = await ask(t("darkNeed", body.exp, gain), t("darkNow", minutes(c.secs)), t("darkLater"), t("darkSkip"));
    if (a === true) return runDarks({ exp: body.exp, gain }, body);
    if (a === "alt") later = true;
    else if (a !== "no") return renderSession(); // Escape, STOP or another box over it: nothing starts
  }
  const id = await startSession(body);
  if (id && later) keepLater({ exp: body.exp, gain, id });
};
$("sesStop").onclick = async () => {
  await postJson("/api/cam/session", { stop: true });
  setTimeout(load, 500);
};

function render() {
  const ok = !!cam && cam.ok;
  $("camCtl").hidden = !ok;
  $("camShot").disabled = !ok || cam.capture === "busy";
  $("camRetry").hidden = ok && !$("camNote").textContent;
  if (!cam) return void ($("camInfo").textContent = t("noBridge"));
  if (!ok) {
    $("camInfo").textContent = cam.state === "starting" ? t("camStarting") : t("camFailed", cam.error || "?");
    return;
  }
  $("camInfo").textContent = cam.sensor + " · " + cam.width + "×" + cam.height + " · " + cam.fps + " fps";
  const sizes = cam.sizes || [];
  const sel = $("camSize");
  if (sel.options.length !== sizes.length) sel.replaceChildren(...sizes.map((s) => el("option", { value: s }, s)));
  val("camSize", cam.framesize);
  val("camQuality", cam.quality);
  $("camAec").checked = cam.aec;
  $("camExposure").max = cam.exposureMax;
  val("camExposure", cam.exposure);
  $("camExposure").disabled = cam.aec;
  $("camAgc").checked = cam.agc;
  $("camGain").max = cam.gainMax;
  val("camGain", cam.gain);
  $("camGain").disabled = cam.agc;
  $("camVflip").checked = cam.vflip;
  $("camHmirror").checked = cam.hmirror;
}

function renderDarkSet() {
  if (!darks) return;
  val("darkPairs", darks.pairs);
  val("darkFrames", darks.frames);
}
async function setDarks(body) {
  const r = await postJson("/api/cam/darks", body);
  $("darkSetMsg").textContent = r.status === 200 ? "" : r.status === 400 ? t("darkBadPairs") : t("fail", errText(r.j.error ?? r.status));
  if (r.status !== 200) return;
  darks = r.j;
  $("darkPairs").value = darks.pairs; // a blank list came back as the defaults
  $("darkFrames").value = darks.frames;
}
$("darkPairs").onchange = (e) => setDarks({ pairs: e.target.value });
$("darkFrames").onchange = (e) => setDarks({ frames: +e.target.value });

// A periodic refresh must not move a field or slider under the user's finger (a select's open sheet is ui.js's: rebuilt only when the select changed).
const val = (id, v) => { if (document.activeElement !== $(id)) $(id).value = v; };

async function set(body) {
  const r = await postJson("/api/cam", body);
  $("camMsg").textContent = r.status === 202 ? "" : t("fail", errText(r.j.error ?? r.status));
  setTimeout(load, 400); // applied between frames
}
$("camSize").onchange = (e) => set({ framesize: e.target.value });
$("camQuality").onchange = (e) => set({ quality: +e.target.value });
$("camExposure").onchange = (e) => set({ exposure: +e.target.value });
$("camGain").onchange = (e) => set({ gain: +e.target.value });
for (const k of ["aec", "agc", "vflip", "hmirror"]) $("cam" + k[0].toUpperCase() + k.slice(1)).onchange = (e) => set({ [k]: e.target.checked });

$("camRetry").onclick = async () => {
  $("camNote").textContent = "";
  if (cam && !cam.ok && cam.state === "failed") await postJson("/api/cam", { init: true });
  stopStream();
  load();
};

$("camShot").onclick = async () => {
  $("camShot").disabled = true;
  const r = await postJson("/api/cam/capture", {});
  if (r.status !== 202) {
    $("camMsg").textContent = t("fail", errText(r.j.error ?? r.status));
    return load();
  }
  $("camMsg").textContent = t("camSaving", r.j.file);
  for (let i = 0; i < 60; i++) {
    await new Promise((ok) => setTimeout(ok, 500));
    cam = (await getJson("/api/cam")) || cam;
    if (cam.capture !== "busy") break;
  }
  $("camMsg").textContent = cam.capture === "saved" ? t("camSaved", cam.file) : t("camCapFail");
  render();
};

// A new status (the 3 s poll, or the Link's push while this page is open).
function update(c, s2) {
  const wasRunning = sesRunning(), wasDark = darkRunning();
  if (c) cam = c;
  if (s2) ses = s2;
  render();
  renderSession();
  if (wasRunning && !sesRunning()) startStream(); // the live view is back after the exposures
  if ((wasDark || darkWatch) && !darkRunning()) darkEnded();
  else if (darkLater && ses && ses.id === darkLater.id && !sesRunning() && ["done", "failed"].includes(ses.state)) {
    // Only after a session that made all its frames: a failed or cancelled one drops the offer.
    if (ses.state === "done" && ses.done === ses.count) darkLaterAsk();
    else keepLater(null);
  }
}
on("push:cam", (c) => update(c, null));
on("push:ses", (s2) => update(null, s2));
on("page", (p) => {
  clearInterval(timer);
  wantPush("cam", p === "camera");
  wantPush("ses", p === "camera");
  if (p !== "camera") return stopStream();
  $("camMsg").textContent = "";
  load();
  timer = setInterval(async () => {
    if (document.hidden || (pushed("cam") && pushed("ses"))) return;
    update(...(await Promise.all([getJson("/api/cam"), getJson("/api/cam/session")])));
  }, 3000);
});
// The guide loop holds the camera (RAW exposures): no live view meanwhile, back after it.
on("guide", () => {
  if (S.guideLoop) {
    stopStream();
    $("camNote").textContent = t("gdLoopNote");
  } else if (S.page === "camera") {
    $("camNote").textContent = "";
    setTimeout(load, 1500); // the camera task re-inits the live view first
  }
});
on("hide", stopStream);
on("show", () => { if (S.page === "camera") load(); });
on("lang", () => { if (S.page === "camera") { filesKey = ""; render(); renderSession(); } });
