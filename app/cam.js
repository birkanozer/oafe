// Camera: live view (<img> on the bridge's MJPEG port), settings (POST /api/cam) and captures to the SD card.
// The live view takes one viewer only, so the stream is closed whenever this page is left or hidden.
import { t, errText } from "./text.js";
import { $, S, on, el, getJson, postJson } from "./ui.js";

let cam = null, streaming = false, timer = 0;
const img = $("camImg");

function startStream() {
  if (!cam || !cam.ok || streaming || document.hidden || S.page !== "camera") return;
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
  cam = await getJson("/api/cam");
  render();
  startStream();
}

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

on("page", (p) => {
  clearInterval(timer);
  if (p !== "camera") return stopStream();
  $("camMsg").textContent = "";
  load();
  timer = setInterval(() => { if (!document.hidden) getJson("/api/cam").then((c) => { if (c) { cam = c; render(); } }); }, 3000);
});
on("hide", stopStream);
on("show", () => { if (S.page === "camera") load(); });
on("lang", () => { if (S.page === "camera") render(); });
