import { t, errText, getLang, setLang } from "./text.js";

const $ = (id) => document.getElementById(id);
const state = { ws: "connecting", mount: null, info: null, nets: null, max: 5, sd: null, sdAsk: false };

const fmtMB = (n) => (typeof n !== "number" ? "?" : n >= 1024 ? (n / 1024).toLocaleString(getLang(), { maximumFractionDigits: 1 }) + " GB" : n + " MB");

// ---- rendering (all text from text.js, re-run on a language change) ----
function render() {
  document.documentElement.lang = getLang();
  document.title = t("title");
  for (const el of document.querySelectorAll("[data-t]")) el.textContent = t(el.dataset.t);
  $("lang").textContent = t("lang");

  const up = state.ws === "open";
  $("dot").className = "dot " + (up ? "up" : "wait");
  $("connText").textContent = up ? t("connUp") : state.ws === "connecting" ? t("connConnecting") : t("connDown");
  $("mount").textContent = state.mount === null ? "-" : state.mount === "" ? t("noReply") : state.mount;

  const i = state.info;
  $("ver").textContent = i ? i.version : "-";
  $("mode").textContent = i ? t("modes")[i.mode] || String(i.mode) : "-";
  $("ip").textContent = i ? i.ip : "-";
  $("ssid").textContent = i && i.ssid ? i.ssid : "-";
  $("banner").hidden = !(i && i.defaultPass);
  $("banner").textContent = t("defaultPass");
  renderNets();
  renderSd();
}

// Saved hotspots, in priority order. SSIDs are the user's text: DOM nodes with textContent, never innerHTML.
function renderNets() {
  const nets = state.nets || [];
  $("netsEmpty").hidden = state.nets === null || nets.length > 0;
  const hotspot = state.info ? state.info.sta : null;  // the joined hotspot, in On mode too ("" when none)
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

// ---- WebSocket to the bridge, reconnect with backoff ----
let backoff = 500;
function connect() {
  state.ws = "connecting";
  render();
  let sock;
  try {
    sock = new WebSocket("ws://" + location.host + "/ws");
  } catch (e) {
    return retry();
  }
  sock.binaryType = "arraybuffer";
  let buf = "";
  sock.onopen = () => {
    backoff = 500;
    state.ws = "open";
    buf = "";
    sock.send(":GVP#");
    render();
    loadInfo();
    loadNets();
    loadSd();
  };
  sock.onmessage = (ev) => {
    buf += typeof ev.data === "string" ? ev.data : new TextDecoder().decode(ev.data);
    const end = buf.indexOf("#");
    if (end >= 0) {
      state.mount = buf.slice(0, end);
      buf = buf.slice(end + 1);
      render();
    }
  };
  sock.onclose = () => {
    state.ws = "closed";
    state.mount = null;
    render();
    retry();
  };
  sock.onerror = () => sock.close();
}
function retry() {
  setTimeout(connect, backoff);
  backoff = Math.min(backoff * 2, 8000);
}

// The bridge checks Host against its live IPs, which it republishes within ~50 ms of a WiFi change: a 403 right after
// joining a hotspot is retried once (the request was not acted on).
function timeoutSignal(ms) {
  if (AbortSignal.timeout) return AbortSignal.timeout(ms);
  const c = new AbortController(); // older Safari
  setTimeout(() => c.abort(), ms);
  return c.signal;
}
// Every request gets 8 s; a thrown error (timeout, link down) reaches the caller.
async function fetchApi(url, opts) {
  const r = await fetch(url, { ...opts, signal: timeoutSignal(8000) });
  if (r.status !== 403) return r;
  await new Promise((ok) => setTimeout(ok, 500));
  return fetch(url, { ...opts, signal: timeoutSignal(8000) });
}

// ---- /api/info ----
async function loadInfo() {
  try {
    const r = await fetchApi("/api/info", { cache: "no-store" });
    if (!r.ok) throw new Error(r.status);
    state.info = await r.json();
  } catch (e) {
    state.info = null;
  }
  render();
}

// ---- saved networks (GET /api/wifi carries no passwords) ----
async function loadNets() {
  try {
    const r = await fetchApi("/api/wifi", { cache: "no-store" });
    if (!r.ok) throw new Error(r.status);
    const j = await r.json();
    if (Array.isArray(j.nets)) {
      state.nets = j.nets;
      state.max = j.max || state.max;
    }
  } catch (e) { /* keep the list we have */ }
  render();
}

// Resolves to {ok} or {ok:false, error} where error is the bridge's code, the HTTP status, or "network" (no reply).
async function postWifi(body) {
  try {
    const r = await fetchApi("/api/wifi", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body),
    });
    const j = await r.json().catch(() => ({}));
    return r.ok && j.ok ? { ok: true } : { ok: false, error: j.error ?? r.status };
  } catch (e) {
    return { ok: false, error: "network" };
  }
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
});

// ---- SD card (GET /api/sd is cached by the bridge; polled once a second while it formats) ----
let sdTimer = 0;
async function loadSd() {
  clearTimeout(sdTimer);
  const wasBusy = !!(state.sd && state.sd.busy);
  try {
    const r = await fetchApi("/api/sd", { cache: "no-store" });
    if (!r.ok) throw new Error(r.status);
    state.sd = await r.json();
    if (wasBusy && !state.sd.busy && !state.sd.error) $("sdMsg").textContent = t("sdDone");
  } catch (e) {
    if (!wasBusy) state.sd = null; // while formatting, keep waiting through a failed poll
  }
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
  let msg;
  try {
    const r = await fetchApi("/api/sd/format", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify({ confirm: "format" }),
    });
    if (r.status === 202) {
      msg = t("sdStarted");
      state.sd = { ...state.sd, busy: true };
    } else {
      const j = await r.json().catch(() => ({}));
      msg = r.status === 409 ? t("sdBusyErr") : t("fail", errText(j.error ?? r.status));
    }
  } catch (e) {
    msg = t("fail", errText("network"));
  } finally {
    formatting = false;
  }
  $("sdMsg").textContent = msg;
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

$("lang").addEventListener("click", () => {
  setLang(getLang() === "tr" ? "en" : "tr");
  render();
});

render();
connect();
setInterval(() => {
  loadInfo();
  loadNets();
  if (!(state.sd && state.sd.busy)) loadSd(); // a busy card is already polled every second
}, 10000);
