// Camera: live view (<img> on the bridge's MJPEG port), settings (POST /api/cam), captures to the SD card and imaging
// sessions (POST/GET /api/cam/session: long RAW exposures to the card, stacked on the bridge, preview via /api/cam/file).
// The live view takes one viewer only, so the stream is closed whenever this page is left or hidden.
import { t, errText } from "./text.js";
import { $, S, on, el, getJson, postJson } from "./ui.js";
import { pushed, wantPush } from "./push.js";

let cam = null, streaming = false, timer = 0, ses = null, sesShown = "";
const img = $("camImg");

const sesRunning = () => !!ses && ["exposing", "saving"].includes(ses.state);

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
  [cam, ses] = await Promise.all([getJson("/api/cam"), getJson("/api/cam/session")]);
  render();
  renderSession();
  startStream();
}

// ---- Imaging session ----
function renderSession() {
  const run = sesRunning(), busy = run || (!!ses && ses.state === "stacking");
  $("sesStart").disabled = busy || !cam || !cam.ok;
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

$("sesStart").onclick = async () => {
  const exp = +$("sesExp").value, count = +$("sesCount").value, gain = +$("sesGain").value;
  const target = $("sesTarget").value.trim();
  if (!(exp >= 0.01 && exp <= 50) || !Number.isInteger(count) || count < 1 || count > 999 || !Number.isInteger(gain) ||
      gain < 1 || gain > 16 || !/^[A-Za-z0-9-]{0,16}$/.test(target))
    return void ($("sesMsg").textContent = t("sesInvalid"));
  const body = { exp: Math.round(exp * 1000) / 1000, count, gain, time: utcNow() };
  if (target) body.target = target;
  if ($("sesDark").checked) body.dark = true;
  $("sesStart").disabled = true;
  const r = await postJson("/api/cam/session", body);
  if (r.status !== 202) $("sesMsg").textContent = t("fail", errText(r.j.error ?? r.status));
  stopStream();
  setTimeout(load, 500);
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

// A periodic refresh must not move a control under the user's finger.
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
  const wasRunning = sesRunning();
  if (c) cam = c;
  if (s2) ses = s2;
  render();
  renderSession();
  if (wasRunning && !sesRunning()) startStream(); // the live view is back after the exposures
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
