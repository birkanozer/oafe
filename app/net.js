import { t, errText, getLang, setLang } from "./text.js";

// This page's own version. The bridge firmware and the app files are updated separately: a mismatch is shown.
const APP_VERSION = "0.1.0";

const $ = (id) => document.getElementById(id);
const state = { ws: "connecting", mount: null, info: null };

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
  const mismatch = !!i && i.version !== APP_VERSION;
  $("mismatch").hidden = !mismatch;
  if (mismatch) $("mismatch").textContent = t("mismatch", APP_VERSION, i.version);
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
async function fetchApi(url, opts) {
  const r = await fetch(url, opts);
  if (r.status !== 403) return r;
  await new Promise((ok) => setTimeout(ok, 500));
  return fetch(url, opts);
}

// ---- /api/info ----
async function loadInfo() {
  try {
    const r = await fetchApi("/api/info", { cache: "no-store" });
    state.info = await r.json();
  } catch (e) {
    state.info = null;
  }
  render();
}

// ---- network forms ----
async function postWifi(body) {
  const msg = $("netMsg");
  try {
    const r = await fetchApi("/api/wifi", {
      method: "POST",
      headers: { "Content-Type": "application/json" },
      body: JSON.stringify(body),
    });
    const j = await r.json().catch(() => ({}));
    msg.textContent = j.ok ? t("saved") : j.error === "invalid" ? t("invalid") : t("fail", errText(j.error || r.status));
  } catch (e) {
    msg.textContent = t("saved"); // the link may drop while the bridge restarts WiFi
  }
}
$("hotspotForm").addEventListener("submit", (e) => {
  e.preventDefault();
  postWifi({ ssid: $("hsName").value, pass: $("hsPass").value });
});
$("apForm").addEventListener("submit", (e) => {
  e.preventDefault();
  postWifi({ apPass: $("apPass").value });
});

// ---- updates ----
function head(file) {
  return new Promise((resolve) => {
    const fr = new FileReader();
    fr.onload = () => resolve(new Uint8Array(fr.result));
    fr.onerror = () => resolve(new Uint8Array(0));
    fr.readAsArrayBuffer(file.slice(0, 16));
  });
}
const looksLike = {
  app: (h) => h.length >= 16 && h[0] === 0xe9,
  fs: (h) => h.length >= 16 && "littlefs" === String.fromCharCode(...h.slice(8, 16)),
};

async function upload(target, input) {
  const msg = $("updMsg");
  const file = input.files[0];
  if (!file) return void (msg.textContent = t("pick"));
  if (!looksLike[target](await head(file))) return void (msg.textContent = t(target === "app" ? "wrongFw" : "wrongFs"));
  const prog = $("prog");
  prog.value = 0;
  prog.hidden = false;
  msg.textContent = t("uploading", 0);
  const xhr = new XMLHttpRequest();
  xhr.open("POST", "/api/update?target=" + target);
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
    msg.textContent = j.ok ? t("done") : t("fail", errText(j.error || xhr.status));
    if (!j.ok) prog.hidden = true;
  };
  xhr.onerror = xhr.ontimeout = () => {
    msg.textContent = t("netErr");
    prog.hidden = true;
  };
  xhr.send(file);
}
$("fwForm").addEventListener("submit", (e) => { e.preventDefault(); upload("app", $("fwFile")); });
$("fsForm").addEventListener("submit", (e) => { e.preventDefault(); upload("fs", $("fsFile")); });

$("lang").addEventListener("click", () => {
  setLang(getLang() === "tr" ? "en" : "tr");
  render();
});

render();
connect();
setInterval(loadInfo, 10000);
