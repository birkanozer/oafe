// Settings > Network (bridge info, saved hotspots, own WiFi password), SD card and Update. Bridge HTTP API only.
import { t, errText, getLang } from "./text.js";
import { $, S, on, emit, getJson, postJson, fetchApi } from "./ui.js";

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
  $("sdCheck").textContent = sd && !sd.busy ? checkText(sd.check) : "";
  const usable = !!sd && sd.present && !sd.busy;
  if (!usable) state.sdAsk = false; // a card that comes back needs a fresh first tap
  $("sdFormat").disabled = !usable;
  $("sdConfirm").hidden = !(state.sdAsk && usable);
  $("sdWarn").textContent = t("sdWarn");
  $("sdYes").textContent = t("sdYes", usable ? fmtMB(sd.sizeMB) : "");
}

// The folder check the bridge ran when it mounted the card (GET /api/sd "check").
function checkText(c) {
  if (!c) return "";
  if (c.state === "unreadable") return t("sdUnreadable");
  let s = c.state === "errors" ? t("sdCheckErr", c.errors)
    : c.state === "repaired" ? t("sdCheckFixed", c.created, c.renamed, c.removed) : t("sdCheckOk");
  const names = c.sessions || [];
  if (c.unstacked) s += " " + t("sdUnstacked", c.unstacked, names.join(", ") + (c.unstacked > names.length ? ", …" : ""));
  return s;
}

// ---- Star catalog (GET /api/catalog; upload in pieces, or the bridge builds it from Tycho-2 itself) ----
let cat = null, catTimer = 0, catUp = false;
const fmtEta = (s) => (s >= 60 ? Math.round(s / 60) + " min" : s + " s");
function buildText(c) {
  const mb = Math.round(c.got / 1048576);
  const stars = c.found.toLocaleString(getLang());
  if (c.phase === "waiting") return t("catWaiting", errText(c.error), c.file, c.files);
  if (c.step === "assemble") return t("catAssembling", stars);
  return t("catBuilding", Math.min(c.file + 1, c.files), c.files, mb, stars) + (c.eta ? " " + t("catEta", fmtEta(c.eta)) : "");
}
function renderCat() {
  const c = cat;
  $("catInfo").textContent = !c ? "-" : !c.card ? t("sdNone") : !c.present ? t("catNone")
    : t("catInfo", c.stars.toLocaleString(getLang()), c.mag.toFixed(1), (c.bytes / 1048576).toFixed(1));
  const building = !!c && (c.phase === "build" || c.phase === "waiting");
  $("catUpload").disabled = !c || !c.card || catUp || building;
  $("catBuild").disabled = !c || !c.card || !c.internet || catUp || building;
  $("catCancel").hidden = !building;
  if (building && !catUp) {
    const prog = $("catProg");
    prog.hidden = false;
    prog.value = c.step === "assemble" ? 100 : Math.floor((100 * c.file) / (c.files || 21));
    $("catMsg").textContent = buildText(c);
  }
}
async function loadCat() {
  clearTimeout(catTimer);
  const was = cat ? cat.phase : "";
  const c = await getJson("/api/catalog");
  if (c) {
    cat = c;
    if ((was === "build" || was === "waiting") && c.phase !== "build" && c.phase !== "waiting") {
      $("catProg").hidden = true;
      $("catMsg").textContent = c.phase === "done" ? t("catDone") : c.phase === "failed" ? t("fail", errText(c.error)) : "";
    }
  }
  renderCat();
  if (cat && (cat.phase === "build" || cat.phase === "waiting") && S.page === "settings" && sub === "sd") catTimer = setTimeout(loadCat, 2000);
}
// One piece per request, in order: the bridge writes each before it answers, so a STOP never waits behind the whole file.
async function uploadCat() {
  if (catUp) return;
  const f = $("catFile").files[0], msg = $("catMsg"), prog = $("catProg");
  if (!f) return void (msg.textContent = t("catPick"));
  const magic = new Uint8Array(await f.slice(0, 8).arrayBuffer().catch(() => new ArrayBuffer(0)));
  if (String.fromCharCode(...magic) !== "OAESTAR1") return void (msg.textContent = t("catWrong"));
  catUp = true;
  renderCat();
  const piece = (cat && cat.piece) || 65536;
  prog.value = 0;
  prog.hidden = false;
  msg.textContent = t("catUploading", 0);
  let off = 0, err = null;
  while (off < f.size) {
    const body = f.slice(off, Math.min(off + piece, f.size));
    let r = null, j = {};
    try {
      r = await fetchApi("/api/catalog/upload?offset=" + off + "&total=" + f.size,
        { method: "POST", headers: { "Content-Type": "application/octet-stream" }, body });
      j = await r.json().catch(() => ({}));
    } catch (e) {
      err = "network";
      break;
    }
    if (!r.ok || !j.ok) {
      err = j.error ?? r.status;
      break;
    }
    off += body.size;
    prog.value = Math.floor((100 * off) / f.size);
    msg.textContent = t("catUploading", prog.value);
  }
  catUp = false;
  prog.hidden = true;
  msg.textContent = err === null ? t("catDone") : err === "type" ? t("catWrong") : t("fail", errText(err));
  loadCat();
}
$("catUpload").addEventListener("click", uploadCat);
// The build starts only on a tap: this button, or the "catalog missing" banner (app.js emits catBuild).
async function buildCat() {
  $("catBuild").disabled = true;
  const r = await postJson("/api/catalog", { build: true });
  $("catMsg").textContent = r.status !== 202 ? t("fail", errText(r.j.error ?? r.status))
    : r.j.waiting ? t("catWaiting", errText(r.j.waiting), 0, 21) : t("catStarted");
  loadInfo(); // the banner goes
  loadCat();
}
$("catBuild").addEventListener("click", buildCat);
on("catBuild", buildCat);
$("catCancel").addEventListener("click", async () => {
  if (!confirm(t("catCancelAsk"))) return;
  const r = await postJson("/api/catalog", { cancel: true });
  $("catMsg").textContent = r.status === 200 ? t("catCancelled") : t("fail", errText(r.j.error ?? r.status));
  loadCat();
});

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

// The release's .sig file: "<version>:<128 hex>" (the bridge checks the signature; this only catches a wrong file).
async function readSig(file) {
  const txt = file ? (await file.text().catch(() => "")).trim() : "";
  const m = /^(\d{1,3})\.(\d{1,3})\.(\d{1,3}):[0-9a-fA-F]{128}$/.exec(txt);
  return m ? { text: txt, ver: [m[1], m[2], m[3]].join("."), parts: [+m[1], +m[2], +m[3]] } : null;
}
// a newer than b ("0.13.0" vs "0.12.0")
function newerThan(a, b) {
  const x = a, y = String(b).split(".").map(Number);
  for (let i = 0; i < 3; i++) if (x[i] !== y[i]) return x[i] > y[i];
  return false;
}

let uploading = false; // one upload or GitHub install at a time
async function upload(input) {
  if (uploading) return;
  const msg = $("updMsg");
  const file = input.files[0];
  const sigFile = $("sigFile").files[0];
  if (!file || !sigFile) return void (msg.textContent = t("pick"));
  uploading = true;
  const sig = await readSig(sigFile);
  if (!looksLikeFirmware(await head(file)) || !sig) {
    uploading = false;
    return void (msg.textContent = t(sig ? "wrongFw" : "wrongSig"));
  }
  // Ask first rather than send a megabyte the bridge refuses: the mount must be quiet, and an image not newer than
  // this bridge (a rollback or reinstall) needs the user's confirm.
  const u = await getJson("/api/update");
  if (u && !u.quiet) {
    uploading = false;
    return void (msg.textContent = t("fail", errText("mount busy")));
  }
  const cur = u ? u.current : S.info ? S.info.version : "";
  const down = !newerThan(sig.parts, cur);
  if (down && !confirm(t("updDowngrade", sig.ver, cur))) {
    uploading = false;
    return void (msg.textContent = "");
  }
  const prog = $("prog");
  prog.value = 0;
  prog.hidden = false;
  msg.textContent = t("uploading", 0);
  const xhr = new XMLHttpRequest();
  xhr.open("POST", "/api/update?target=app&sig=" + sig.text + (down ? "&downgrade=1" : ""));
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

// GitHub releases: the bridge itself downloads over the joined hotspot (GET/POST /api/update).
let upd = null; // last GET /api/update
let updPoll = 0;
function renderUpd() {
  const u = upd;
  $("updCur").textContent = u ? u.current : S.info ? S.info.version : "-";
  $("updLat").textContent = u && u.latest ? u.latest : "-";
  $("updCheck").disabled = !u || !u.internet || uploading;
  const inst = $("updInstall");
  inst.hidden = !(u && u.newer && u.internet) || u.rebooting;
  inst.textContent = t("updInstall", u && u.latest ? u.latest : "");
  inst.disabled = uploading;
}
async function loadUpd() {
  upd = await getJson("/api/update");
  renderUpd();
  const msg = $("updMsg"), prog = $("prog");
  if (!upd && updPoll) updPoll = setTimeout(loadUpd, 2000); // a missed poll while a job runs: ask again
  if (!upd || uploading && !updPoll) return;
  const p = upd.phase;
  if (p === "checking" || p === "downloading" || p === "verifying") {
    if (p !== "checking" && upd.total) {
      prog.hidden = false;
      prog.value = Math.floor((100 * upd.got) / upd.total);
    }
    msg.textContent = p === "checking" ? t("updChecking") : p === "verifying" ? t("updVerifying") : t("updDownloading", prog.value);
    clearTimeout(updPoll);
    updPoll = setTimeout(loadUpd, 1000);
    return;
  }
  if (!updPoll) {
    if (!upd.internet && !upd.rebooting) msg.textContent = t("updOffline");
    return;
  }
  updPoll = 0;
  uploading = false;
  prog.hidden = p !== "done";
  msg.textContent = p === "done" ? t(upd.quiet ? "done" : "updWaitMount")
    : p === "failed" ? t("fail", errText(upd.error))
    : upd.newer ? t("updNewer", upd.latest) : upd.latest ? t("updNone") : "";
  renderUpd();
}
async function ghStart(body) {
  if (uploading) return;
  uploading = true;
  renderUpd();
  const r = await postJson("/api/update", body);
  if (r.status !== 202) {
    uploading = false;
    $("updMsg").textContent = t("fail", errText(r.j.error ?? r.status));
    return void renderUpd();
  }
  updPoll = setTimeout(loadUpd, 500);
}
$("updCheck").addEventListener("click", () => ghStart({ check: true }));
$("updInstall").addEventListener("click", () => upd && upd.latest && ghStart({ github: upd.latest }));

// Settings sub-page shown: load what it shows. The info is refreshed every 10 s anyway (banner).
on("sub", (name) => {
  sub = name;
  if (name === "net") loadNets();
  if (name === "sd") { loadSd(); loadCat(); }
  if (name === "upd") loadUpd();
  render();
});
on("lang", () => { render(); renderUpd(); renderCat(); });
setInterval(() => {
  if (document.hidden) return;
  loadInfo();
  if (S.page === "settings" && sub === "net") loadNets();
  if (S.page === "settings" && sub === "sd" && !(state.sd && state.sd.busy)) loadSd(); // a busy card is polled every second
  if (S.page === "settings" && sub === "sd" && !(cat && (cat.phase === "build" || cat.phase === "waiting"))) loadCat(); // a build: every 2 s
}, 10000);
