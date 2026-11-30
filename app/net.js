// Settings > Network (bridge info, saved hotspots, own WiFi password), SD card and Update. Bridge HTTP API only.
import { t, errText, getLang } from "./text.js";
import { $, S, on, emit, getJson, postJson } from "./ui.js";

const state = { nets: null, max: 5, sd: null, sdAsk: false };
const fmtMB = (n) => (typeof n !== "number" ? "?" : n >= 1024 ? (n / 1024).toLocaleString(getLang(), { maximumFractionDigits: 1 }) + " GB" : n + " MB");
let sub = "setup";

function render() {
  const i = S.info;
  $("ver").textContent = i ? i.version : "-";
  $("mode").textContent = i ? t("modes")[i.mode] || String(i.mode) : "-";
  $("ip").textContent = i ? i.ip : "-";
  $("ssid").textContent = i && i.ssid ? i.ssid : "-";
  // The station beside or instead of the own access point: name, signal, address, or what auto-join is doing.
  const joined = i && i.staIp && i.staIp !== "0.0.0.0";
  $("staLine").textContent = !i ? "-" : joined ? [i.sta, i.staRssi ? i.staRssi + " dBm" : "", i.staIp].filter(Boolean).join(", ")
    : t(i.join === "scanning" ? "staScanning" : i.join === "joining" ? "staJoining" : "staNone");
  renderNets();
  renderSd();
}

// Saved hotspots, in list order (the priority with Own WiFi off, the tie-break with it up). SSIDs are the user's text: DOM nodes with textContent, never innerHTML.
function renderNets() {
  const nets = state.nets || [];
  $("netsEmpty").hidden = state.nets === null || nets.length > 0;
  const hotspot = S.info ? S.info.sta : null; // the joined hotspot, in On mode too ("" when none)
  $("nets").replaceChildren(...nets.map((name, idx) => {
    const li = document.createElement("li");
    const label = document.createElement("span");
    label.className = "name";
    label.textContent = name + (name === hotspot ? " (" + t("netCurrent") + ")" : "");
    const up = document.createElement("button");
    up.type = "button";
    up.textContent = "↑";
    up.title = t("up");
    up.setAttribute("aria-label", t("up") + " " + name);
    up.disabled = idx === 0;
    up.onclick = () => editNets({ up: name });
    const del = document.createElement("button");
    del.type = "button";
    del.textContent = t("remove");
    del.setAttribute("aria-label", t("remove") + " " + name);
    del.onclick = () => editNets({ remove: name });
    li.append(label, up, del);
    return li;
  }));
}

function renderSd() {
  const sd = state.sd;
  let text = "-";
  if (sd) {
    text = sd.busy ? t("sdBusy") : sd.present ? t("sdInfo", fmtMB(sd.sizeMB), fmtMB(sd.freeMB)) : t("sdNone");
    if (sd.error && !sd.busy) text += " " + t("sdError", errText(sd.error));
  }
  $("sdInfo").textContent = text;
  const usable = !!sd && sd.present && !sd.busy;
  if (!usable) state.sdAsk = false; // a card that comes back needs a fresh first tap
  $("sdFormat").disabled = !usable;
  $("sdConfirm").hidden = !(state.sdAsk && usable);
  $("sdWarn").textContent = t("sdWarn");
  $("sdYes").textContent = t("sdYes", usable ? fmtMB(sd.sizeMB) : "");
}

// ---- /api/info (the default-password banner needs it on every page) ----
async function loadInfo() {
  S.info = await getJson("/api/info");
  emit("info");
  render();
}

// ---- saved networks (GET /api/wifi carries no passwords) ----
async function loadNets() {
  const j = await getJson("/api/wifi");
  if (j && Array.isArray(j.nets)) {
    state.nets = j.nets;
    state.max = j.max || state.max;
  }
  render();
}

// Resolves to {ok} or {ok:false, error} where error is the bridge's code, the HTTP status, or "network" (no reply).
async function postWifi(body) {
  const r = await postJson("/api/wifi", body);
  return r.status === 200 && r.j.ok ? { ok: true } : { ok: false, error: r.j.error ?? r.status };
}
function wifiMsg(j) {
  $("netMsg").textContent = j.ok ? t("saved") : j.error === "invalid" ? t("invalid")
    : j.error === "full" ? t("netFull", state.max) : t("fail", errText(j.error));
}
let editing = false; // one list edit in flight: a double tap must not act on a stale order
async function editNets(body) {
  if (editing) return;
  editing = true;
  try {
    const j = await postWifi(body);
    const gone = body.remove !== undefined && j.error === "unknown"; // already removed: just reload
    $("netMsg").textContent = j.ok || gone ? "" : j.error === "last" ? t("netLast") : t("fail", errText(j.error));
    await loadNets();
  } finally {
    editing = false;
  }
}
$("hotspotForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  const j = await postWifi({ ssid: $("hsName").value, pass: $("hsPass").value });
  wifiMsg(j);
  if (j.ok) {
    $("hsName").value = $("hsPass").value = "";
    loadNets();
  }
});
$("apForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  wifiMsg(await postWifi({ apPass: $("apPass").value }));
  loadInfo();
});

// ---- SD card (GET /api/sd is cached by the bridge; polled once a second while it formats) ----
let sdTimer = 0;
async function loadSd() {
  clearTimeout(sdTimer);
  const wasBusy = !!(state.sd && state.sd.busy);
  const sd = await getJson("/api/sd");
  if (sd) {
    state.sd = sd;
    if (wasBusy && !sd.busy && !sd.error) $("sdMsg").textContent = t("sdDone");
  } else if (!wasBusy) state.sd = null; // while formatting, keep waiting through a failed poll
  render();
  if (state.sd && state.sd.busy) sdTimer = setTimeout(loadSd, 1000);
}
$("sdFormat").addEventListener("click", () => {
  state.sdAsk = true;
  $("sdMsg").textContent = "";
  render();
});
$("sdNo").addEventListener("click", () => {
  state.sdAsk = false;
  render();
});
let formatting = false; // a double tap must not send two format requests
$("sdYes").addEventListener("click", async () => {
  if (formatting) return;
  formatting = true;
  state.sdAsk = false;
  render(); // the confirm is gone at once
  const r = await postJson("/api/sd/format", { confirm: "format" });
  formatting = false;
  if (r.status === 202) state.sd = { ...state.sd, busy: true };
  $("sdMsg").textContent = r.status === 202 ? t("sdStarted") : r.status === 409 ? t("sdBusyErr") : t("fail", errText(r.j.error ?? r.status));
  loadSd();
});

// ---- firmware update (the page is part of the firmware image) ----
function head(file) {
  return new Promise((resolve) => {
    const fr = new FileReader();
    fr.onload = () => resolve(new Uint8Array(fr.result));
    fr.onerror = () => resolve(new Uint8Array(0));
    fr.readAsArrayBuffer(file.slice(0, 16));
  });
}
const looksLikeFirmware = (h) => h.length >= 16 && h[0] === 0xe9; // ESP image magic

let uploading = false; // one upload at a time
async function upload(input) {
  if (uploading) return;
  const msg = $("updMsg");
  const file = input.files[0];
  if (!file) return void (msg.textContent = t("pick"));
  uploading = true;
  if (!looksLikeFirmware(await head(file))) {
    uploading = false;
    return void (msg.textContent = t("wrongFw"));
  }
  const prog = $("prog");
  prog.value = 0;
  prog.hidden = false;
  msg.textContent = t("uploading", 0);
  const xhr = new XMLHttpRequest();
  xhr.open("POST", "/api/update?target=app");
  xhr.setRequestHeader("Content-Type", "application/octet-stream");
  xhr.upload.onprogress = (ev) => {
    if (!ev.lengthComputable) return;
    const pct = Math.floor((100 * ev.loaded) / ev.total);
    prog.value = pct;
    msg.textContent = t("uploading", pct);
  };
  xhr.onload = () => {
    let j = {};
    try { j = JSON.parse(xhr.responseText); } catch (e) { /* not JSON */ }
    msg.textContent = j.ok ? t("done") : t("fail", errText(j.error ?? xhr.status));
    if (!j.ok) prog.hidden = true;
    uploading = false; // after a good one the bridge reboots; the page is reloaded anyway
  };
  xhr.onerror = xhr.ontimeout = () => {
    msg.textContent = t("netErr");
    prog.hidden = true;
    uploading = false;
  };
  xhr.send(file);
}
$("fwForm").addEventListener("submit", (e) => { e.preventDefault(); upload($("fwFile")); });

// Settings sub-page shown: load what it shows. The info is refreshed every 10 s anyway (banner).
on("sub", (name) => {
  sub = name;
  if (name === "net") loadNets();
  if (name === "sd") loadSd();
  render();
});
on("lang", render);
setInterval(() => {
  if (document.hidden) return;
  loadInfo();
  if (S.page === "settings" && sub === "net") loadNets();
  if (S.page === "settings" && sub === "sd" && !(state.sd && state.sd.busy)) loadSd(); // a busy card is polled every second
}, 10000);
