// Settings > Network (bridge info, saved hotspots, own WiFi password), SD card and Update. Bridge HTTP API only.
import { t, errText, getLang } from "./text.js";
import { $, S, on, emit, el, ask, getJson, postJson, fetchApi, sleep } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import { pid } from "./pid.js";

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
  $("apDefNote").hidden = !(i && i.defaultPass); // stays after Ignore on the banner
  renderNets();
  renderSd();
}

// Saved hotspots, in list order (the priority with Own WiFi off, the tie-break with it up). SSIDs are the user's text: DOM nodes with textContent, never innerHTML.
let netsKey = ""; // what the list shows: rebuilt only when it changes, so a tap on ↑ or Remove is never lost to a redraw
function renderNets() {
  const nets = state.nets || [];
  $("netsEmpty").hidden = state.nets === null || nets.length > 0;
  const hotspot = S.info ? S.info.sta : null; // the joined hotspot, in On mode too ("" when none)
  const key = JSON.stringify([nets, hotspot, getLang()]);
  if (key === netsKey) return;
  netsKey = key;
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
  if (c.state === "unknown") return t("sdLayout"); // nothing written until Format here or Use anyway (Images)
  let s = c.state === "errors" ? t("sdCheckErr", c.errors)
    : c.state === "repaired" ? t("sdCheckFixed", c.created, c.removed) : t("sdCheckOk");
  const names = c.sessions || [];
  if (c.unstacked) s += " " + t("sdUnstacked", c.unstacked, names.join(", ") + (c.unstacked > names.length ? ", …" : ""));
  return s;
}

// ---- Star catalog, its Tycho IDs (stars.ids) and the object catalog (GET /api/catalog; upload in pieces, or the Link
// builds them itself: stars.bin + stars.ids from Tycho-2, objects.bin from OpenNGC; one job at a time, "what" says which) ----
let cat = null, catTimer = 0, catUp = false;
const fmtEta = (s) => (s >= 60 ? Math.round(s / 60) + " min" : s + " s");
function buildText(c) {
  if (c.phase === "waiting") return t("catWaiting", errText(c.error), c.file, c.files); // either build
  const mb = Math.round(c.got / 1048576);
  const stars = c.found.toLocaleString(getLang());
  // ponytail: the objects build shares the star catalog's progress line, bar and Cancel (one catalog job at a time).
  if (c.what === "objects") return t("objBuilding", Math.min(c.file + 1, c.files), c.files, stars);
  if (c.step === "assemble") return t("catAssembling", stars);
  return t("catBuilding", Math.min(c.file + 1, c.files), c.files, mb, stars) + (c.eta ? " " + t("catEta", fmtEta(c.eta)) : "");
}
function renderCat() {
  const c = cat;
  $("catInfo").textContent = !c ? "-" : !c.card ? t("sdNone") : !c.present ? t("catNone")
    : t("catInfo", c.stars.toLocaleString(getLang()), c.mag.toFixed(1), (c.bytes / 1048576).toFixed(1));
  $("catIds").textContent = !c || !c.present || !c.ids ? "" : c.ids.present ? t("catIds") : t("catNoIds");
  const o = c && c.objects;
  $("objInfo").textContent = !c ? "-" : !c.card ? t("sdNone") : !o || !o.present ? t("objNone")
    : t("objInfo", o.count.toLocaleString(getLang()), o.time ? new Date(o.time * 1000).toLocaleDateString(getLang()) : "-");
  const building = !!c && (c.phase === "build" || c.phase === "waiting");
  $("catUpload").disabled = !c || !c.card || catUp || building;
  $("catBuild").disabled = $("objBuild").disabled = !c || !c.card || !c.internet || catUp || building;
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
  showCat(await getJson("/api/catalog"));
  if (cat && (cat.phase === "build" || cat.phase === "waiting") && S.page === "settings" && sub === "sd" && !pushed("cat")) catTimer = setTimeout(loadCat, 2000);
}
function showCat(c) {
  const was = cat ? cat.phase : "";
  if (c) {
    cat = c;
    if ((was === "build" || was === "waiting") && c.phase !== "build" && c.phase !== "waiting") {
      $("catProg").hidden = true;
      $("catMsg").textContent = c.phase === "done" ? t("catDone") : c.phase === "failed" ? t("fail", errText(c.error)) : "";
    }
  }
  renderCat();
}
// One piece per request, in order: the bridge writes each before it answers, so a STOP never waits behind the whole file.
async function uploadCat() {
  if (catUp) return;
  const f = $("catFile").files[0], msg = $("catMsg"), prog = $("catProg");
  if (!f) return void (msg.textContent = t("catPick"));
  // Which file it is, by its first 8 bytes: stars.bin, stars.ids or objects.bin.
  const magic = String.fromCharCode(...new Uint8Array(await f.slice(0, 8).arrayBuffer().catch(() => new ArrayBuffer(0))));
  const kind = { OAESTAR1: "", OAETYCID: "&file=ids", OAFEOBJ1: "&file=objects" }[magic];
  if (kind === undefined) return void (msg.textContent = t("catWrong"));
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
      r = await fetchApi("/api/catalog/upload?offset=" + off + "&total=" + f.size + kind,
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
async function buildCat(objects) {
  $("catBuild").disabled = $("objBuild").disabled = true;
  const r = await postJson("/api/catalog", objects === true ? { build: true, file: "objects" } : { build: true });
  $("catMsg").textContent = r.status !== 202 ? t("fail", errText(r.j.error ?? r.status))
    : r.j.waiting ? t("catWaiting", errText(r.j.waiting), 0, objects === true ? 2 : 21) : t("catStarted"); // OpenNGC: 2 files
  loadInfo(); // the banner goes
  loadCat();
}
$("catBuild").addEventListener("click", () => buildCat(false));
$("objBuild").addEventListener("click", () => buildCat(true));
on("catBuild", buildCat);
$("catCancel").addEventListener("click", async () => {
  if (!(await ask(t("catCancelAsk")))) return;
  const r = await postJson("/api/catalog", { cancel: true });
  $("catMsg").textContent = r.status === 200 ? t("catCancelled") : t("fail", errText(r.j.error ?? r.status));
  loadCat();
});

// ---- /api/info (the default-password banner needs it on every page) ----
async function loadInfo() {
  showInfo(await getJson("/api/info"));
}
function showInfo(i) {
  S.info = i;
  emit("info");
  render();
}

// ---- saved networks (GET /api/wifi carries no passwords) ----
async function loadNets() {
  showNets(await getJson("/api/wifi"));
}
function showNets(j) {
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
  showSd(await getJson("/api/sd"));
  if (state.sd && state.sd.busy && !pushed("sd")) sdTimer = setTimeout(loadSd, 1000);
}
function showSd(sd) {
  const wasBusy = !!(state.sd && state.sd.busy);
  if (sd) {
    state.sd = sd;
    if (wasBusy && !sd.busy && !sd.error) $("sdMsg").textContent = t("sdDone");
  } else if (!wasBusy) state.sd = null; // while formatting, keep waiting through a failed poll
  render();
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
  const m = /^(\d{1,3}\.\d{1,3}\.\d{1,3}(?:-beta\.[1-9]\d{0,2})?):[0-9a-fA-F]{128}$/.exec(txt);
  return m ? { text: txt, ver: m[1] } : null;
}
// Version order as the bridge's (core/UpdateApi): X.Y.Z-beta.1 < X.Y.Z-beta.2 < X.Y.Z. <0, 0, >0.
function cmpVer(a, b) {
  const p = (v) => {
    const m = /^v?(\d+)\.(\d+)\.(\d+)(?:-beta\.(\d+))?$/.exec(String(v)) || [0, 0, 0, 0, 0];
    return [+m[1], +m[2], +m[3], m[4] ? +m[4] : Infinity];
  };
  const x = p(a), y = p(b);
  for (let i = 0; i < 4; i++) if (x[i] !== y[i]) return x[i] > y[i] ? 1 : -1;
  return 0;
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
  if (u && u.official === false) {
    uploading = false;
    return void (msg.textContent = t("customBridge"));
  }
  const cur = u ? u.current : S.info ? S.info.version : "";
  const down = cmpVer(sig.ver, cur) <= 0;
  if (down && !(await ask(t("updDowngrade", sig.ver, cur)))) {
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
  xhr.setRequestHeader("X-OAFE-Id", pid); // the Link's prime rule (pid.js)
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
  const custom = !!u && u.official === false;
  $("updCur").textContent = (u ? u.current : S.info ? S.info.version : "-") + (u ? " (" + t(custom ? "rfwCustom" : "rfwOfficial") + ")" : "");
  $("updLat").textContent = u && u.latest ? u.latest : "-";
  $("updCheck").disabled = !u || !u.internet || uploading || allRunning();
  if (u && u.channel) $("updChannel").value = u.channel;
  $("updChannel").disabled = !u || uploading;
  $("updCustom").hidden = !custom;
  // A custom build installs nothing over WiFi (the bridge refuses too): the installer updates it over USB.
  for (const b of $("fwForm").querySelectorAll("input, button")) b.disabled = custom;
  const inst = $("updInstall");
  inst.hidden = !(u && u.newer && u.internet) || u.rebooting || custom;
  inst.textContent = t("updInstall", u && u.latest ? u.latest : "");
  inst.disabled = uploading || allRunning();
  // After a switch back to Stable on a newer beta: nothing is offered until a newer stable appears; an explicit
  // downgrade to the latest stable stays possible (with the confirm).
  const older = $("updOlder");
  older.hidden = !(u && u.ahead && u.latest && u.internet) || u.rebooting || custom;
  older.textContent = t("updInstallOlder", u && u.latest ? u.latest : "");
  older.disabled = uploading || allRunning();
  $("updAhead").textContent = u && u.ahead && u.latest ? t("updAhead", u.current, u.latest) : "";
  renderAll();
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
$("updOlder").addEventListener("click", async () => {
  if (!upd || !upd.latest || !(await ask(t("updDowngrade", upd.latest.replace(/^v/, ""), upd.current)))) return;
  ghStart({ github: upd.latest, downgrade: true });
});
// The update channel: Stable (vX.Y.Z releases) or Beta (vX.Y.Z-beta.N pre-releases and stable ones), kept by the
// bridge; the Robin's update follows it too. A switch looks the channel's latest release up again.
$("updChannel").addEventListener("change", async () => {
  const r = await postJson("/api/update", { channel: $("updChannel").value });
  $("updMsg").textContent = r.status === 200 ? t("updChannelSet", t($("updChannel").value === "beta" ? "chBeta" : "chStable")) : t("fail", errText(r.j.error ?? r.status));
  await loadUpd();
  if (r.status === 200 && upd && upd.internet) ghStart({ check: true });
});

// ---- Robin firmware: the controller, updated by the bridge through its loader (GET/POST /api/robin/update) ----
const RFW_RUN = ["checking", "downloading", "verifying", "backup", "entering", "sync", "writing", "finishing", "starting", "readback"];
const RFW_TEXT = { checking: "rfwChecking", downloading: "rfwDownloading", verifying: "rfwVerifying", backup: "rfwBackup",
  entering: "rfwEntering", sync: "rfwSync", writing: "rfwWriting", finishing: "rfwFinishing", starting: "rfwStarting",
  readback: "rfwReadback" };
let rfw = null;       // last GET /api/robin/update
let rfwPoll = 0;
let rfwBusy = false;  // a job this page started and has not seen end
let rfwJob = "";      // check, save or install: what the end message says
let allPoll = 0;      // Update all (below): its poll
let allBusy = false;  // Update all watched by this page (started here or found running) and not seen end yet
const allRunning = () => !!(rfw && rfw.all && (rfw.all.phase === "checking" || rfw.all.phase === "running"));
function renderRfw() {
  const r = rfw, rb = r && r.robin;
  const kind = rb ? t(rb.official ? "rfwOfficial" : "rfwCustom") : "";
  $("rfwInfo").textContent = !r ? "-" : !rb ? t("rfwNoRobin")
    : t("rfwRobin", rb.version, kind) + (!rb.loader ? " " + t("rfwNoLoader") : !rb.official ? " " + t("rfwCustomMsg") : "");
  $("rfwAvail").textContent = r && r.available ? r.available : "-";
  $("rfwCardHas").textContent = r && r.card ? t("rfwCardHas", r.card) : "";
  const running = !!r && RFW_RUN.includes(r.phase);
  const robinOk = !rb || (rb.loader && rb.official); // a Robin that does not answer may wait in its loader
  $("rfwCheck").disabled = !r || !r.internet || running || rfwBusy;
  const inst = $("rfwInstall"), card = $("rfwCard");
  inst.hidden = !(r && r.offer === "newer" && r.internet && robinOk);
  inst.textContent = t("rfwInstall", (r && r.available) || "");
  card.hidden = !(r && r.card && r.cardOfficial && robinOk);
  card.textContent = t("rfwCardInstall", (r && r.card) || "");
  inst.disabled = card.disabled = running || rfwBusy;
  $("rfwBridge").textContent = r && "bridgeOfficial" in r ? t("rfwBridge", t(r.bridgeOfficial ? "rfwOfficial" : "rfwCustom"), t(r.channel === "beta" ? "chBeta" : "chStable")) : "";
  renderRst();
  renderAll();
}

// ---- Restore the Robin's settings from a backup on the card (/OAFE/BACKUP, GET /api/robin/backups) ----
let rstFiles = null; // names, newest first
let rstPoll = 0;
async function loadRst() {
  const j = await getJson("/api/robin/backups");
  rstFiles = j && Array.isArray(j.files) ? j.files : [];
  const sel = $("rstFile"), keep = sel.value;
  sel.replaceChildren(...rstFiles.map((f) => el("option", { value: f, selected: f === keep }, f.replace(/^robin-settings-|\.json$/g, ""))));
  renderRst();
}
function renderRst() {
  const r = rfw, busy = !!r && (RFW_RUN.includes(r.phase) || r.restore === "running");
  $("rstGo").disabled = !rstFiles || !rstFiles.length || !(r && r.robin) || busy || rfwBusy;
  if (rstFiles && !rstFiles.length) $("rstMsg").textContent = t("rstNone");
}
async function pollRst() {
  rfw = await getJson("/api/robin/update");
  renderRfw();
  if (rfw && rfw.restore === "running") return void (rstPoll = setTimeout(pollRst, 1000));
  rstPoll = 0;
  if (!rfw) return;
  $("rstMsg").textContent = rfw.restore === "failed" ? t("fail", errText(rfw.restoreError))
    : t("rstDone", rfw.restoreSet) + (rfw.restoreSkipped.length ? " " + t("rstSkipped", rfw.restoreSkipped.join(", ")) : "");
}
$("rstGo").addEventListener("click", async () => {
  const f = $("rstFile").value;
  if (!f || rstPoll || !(await ask(t("rstConfirm", f)))) return;
  $("rstMsg").textContent = t("rstRunning");
  const r = await postJson("/api/robin/update", { restore: f });
  if (r.status !== 202) return void ($("rstMsg").textContent = t("fail", errText(r.j.error ?? r.status)));
  rstPoll = setTimeout(pollRst, 700);
});
async function loadRfw() {
  rfw = await getJson("/api/robin/update");
  renderRfw();
  const msg = $("rfwMsg"), prog = $("rfwProg");
  if (!rfw) {
    if (rfwPoll) rfwPoll = setTimeout(loadRfw, 2000); // the bridge was busy (or the loader session holds it): ask again
    return;
  }
  if (allRunning()) { // Update all's own lines (loadAll) say where it is
    prog.hidden = true;
    msg.textContent = "";
    rfwPoll = 0;
    allBusy = true; // its end is shown here too
    if (!allPoll) allPoll = setTimeout(loadAll, 1000);
    return;
  }
  if (RFW_RUN.includes(rfw.phase)) {
    prog.hidden = rfw.phase !== "writing" && rfw.phase !== "downloading";
    prog.value = rfw.percent;
    msg.textContent = t(RFW_TEXT[rfw.phase], rfw.percent);
    clearTimeout(rfwPoll);
    rfwPoll = setTimeout(loadRfw, 1000);
    return;
  }
  prog.hidden = true;
  if (!rfwPoll) return;
  rfwPoll = 0;
  rfwBusy = false;
  const rb = rfw.robin;
  if (rfw.phase === "failed") msg.textContent = t("fail", errText(rfw.error));
  else if (rfwJob === "save") msg.textContent = t("rfwSaved");
  else if (rfw.phase === "done") msg.textContent = t("rfwDone", rb ? rb.version : "?");
  else msg.textContent = rfw.offer === "newer" ? t("updNewer", rfw.available) : rfw.offer === "same" ? t("rfwUpToDate") : "";
  $("rfwDiff").textContent = rfw.phase !== "done" || rfwJob === "save" ? ""
    : (rfw.diff.length ? t("rfwDiff", rfw.diff.join(", ")) : t("rfwSame")) + (rfw.backup ? " " + t("rfwBackupAt", rfw.backup) : "");
  renderRfw();
}
async function rfwStart(body, ver) {
  if (rfwBusy) return;
  if (body.install) {
    const rb = rfw && rfw.robin;
    if (rb && cmpVer(ver, rb.version) <= 0) { // Beta -> Stable never downgrades on its own: the user confirms
      if (!(await ask(t("rfwDowngrade", ver, rb.version)))) return;
      body.downgrade = true;
    } else if (!(await ask(t("rfwConfirm", ver)))) return;
  }
  rfwBusy = true;
  rfwJob = body.check ? "check" : "install";
  $("rfwDiff").textContent = "";
  renderRfw();
  const r = await postJson("/api/robin/update", body);
  if (r.status !== 202) {
    rfwBusy = false;
    $("rfwMsg").textContent = t("fail", errText(r.j.error ?? r.status));
    return void renderRfw();
  }
  rfwPoll = setTimeout(loadRfw, 500);
}
$("rfwCheck").addEventListener("click", () => rfwStart({ check: true }));
$("rfwInstall").addEventListener("click", () => rfw && rfwStart({ install: "github" }, rfw.available));
$("rfwCard").addEventListener("click", () => rfw && rfwStart({ install: "card" }, rfw.card));
// Offline: the release's robin-<board>-firmware.bin and its .sig go to the card first; the install is the card button.
$("rfwForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  const msg = $("rfwMsg");
  const file = $("rfwFile").files[0], sig = await readSig($("rfwSig").files[0]);
  if (rfwBusy) return;
  if (!file || !$("rfwSig").files[0]) return void (msg.textContent = t("pick"));
  if (!sig) return void (msg.textContent = t("wrongSig"));
  rfwBusy = true;
  rfwJob = "save";
  renderRfw();
  const xhr = new XMLHttpRequest();
  xhr.open("POST", "/api/robin/update?sig=" + sig.text);
  xhr.setRequestHeader("Content-Type", "application/octet-stream");
  xhr.setRequestHeader("X-OAFE-Id", pid); // the Link's prime rule (pid.js)
  xhr.upload.onprogress = (ev) => { if (ev.lengthComputable) msg.textContent = t("uploading", Math.floor((100 * ev.loaded) / ev.total)); };
  xhr.onload = () => {
    let j = {};
    try { j = JSON.parse(xhr.responseText); } catch (err) { /* not JSON */ }
    if (!j.ok) {
      rfwBusy = false;
      msg.textContent = t("fail", errText(j.error ?? xhr.status));
      return void renderRfw();
    }
    rfwPoll = setTimeout(loadRfw, 500);
  };
  xhr.onerror = xhr.ontimeout = () => { rfwBusy = false; msg.textContent = t("netErr"); renderRfw(); };
  xhr.send(file);
});

// ---- Update all: both parts from the channel's latest release in one job of the Link, the Drive first (POST
// /api/robin/update {"install":"all"}, progress in GET's "all": step k of n, its name, percent) ----
const ALL_STEP = { link: "allLink", drive: "allDrive", install: "allInstall", restart: "allRestart" };
// The release Update all goes to ("0.19.0"), "" when there is nothing for it: one part at least must be behind it.
function allTarget() {
  const u = upd, rb = rfw && rfw.robin;
  if (!u || !u.latest || !u.internet || u.official === false || u.rebooting || !rb || !rb.loader || !rb.official) return "";
  const v = u.latest.replace(/^v/, "");
  return cmpVer(v, u.current) > 0 || cmpVer(v, rb.version) > 0 ? v : "";
}
function renderAll() {
  const v = allTarget(), b = $("updAll");
  b.hidden = !v;
  b.textContent = t("updAll", v);
  b.disabled = allBusy || allRunning() || uploading || rfwBusy || !!(rfw && RFW_RUN.includes(rfw.phase));
}
// The step's name ("download the Link 40%"); `live`: with the Drive's own phase while it installs.
function allStepText(a, live) {
  const k = ALL_STEP[a.name];
  if (!k) return "";
  const s = t(k, a.percent);
  return live && a.name === "install" && RFW_TEXT[rfw.phase] ? s + " (" + t(RFW_TEXT[rfw.phase], rfw.percent) + ")" : s;
}
async function loadAll() {
  rfw = await getJson("/api/robin/update");
  if (!rfw) return void (allPoll = setTimeout(loadAll, 2000)); // the Link was busy: ask again
  renderRfw();
  renderUpd();
  const a = rfw.all, msg = $("allMsg"), prog = $("allProg");
  if (!a) return void (allPoll = 0);
  if (allRunning()) {
    allBusy = true;
    msg.textContent = a.phase === "checking" ? t("allChecking") : t("allStep", a.step, a.steps, allStepText(a, true));
    prog.hidden = !(a.name === "link" || a.name === "drive" || (a.name === "install" && rfw.phase === "writing"));
    prog.value = a.name === "install" ? rfw.percent : a.percent;
    allPoll = setTimeout(loadAll, 1000);
    return;
  }
  allPoll = 0;
  prog.hidden = true;
  if (!allBusy) return;
  allBusy = false;
  if (a.phase === "failed") {
    // Every failure leaves the Link as it was (a failed select never sets the boot slot). An install that failed may
    // leave the Drive in its loader, where Update all cannot reach it: its image is on the card for the Drive box.
    const rb = rfw.robin;
    msg.textContent = (a.step ? t("allFailedAt", a.step, a.steps, allStepText(a, false), errText(a.error)) : t("allFailed", errText(a.error)))
      + " " + t("allLinkKept")
      + (a.name === "install" && rfw.card ? " " + t("allCardRetry", t("rfwCardInstall", rfw.card)) : "")
      + (a.name === "restart" && rb ? " " + t("rfwDone", rb.version) : "");
  } else if (a.phase === "done") {
    msg.textContent = !a.link && !a.drive ? t("allNone") : a.link ? t("updWaitMount") : t("rfwDone", rfw.robin ? rfw.robin.version : "?");
    $("rfwDiff").textContent = !a.drive ? "" : (rfw.diff.length ? t("rfwDiff", rfw.diff.join(", ")) : t("rfwSame")) + (rfw.backup ? " " + t("rfwBackupAt", rfw.backup) : "");
  }
  renderAll();
  loadUpd();
}
async function allStart() {
  const v = allTarget();
  if (!v || allBusy || allRunning()) return;
  // What moves (the server skips a part already on the release); going back needs the confirm, as for one part.
  const parts = [], back = [];
  for (const [name, cur] of [["OAFE Drive", rfw.robin.version], ["OAFE Link", upd.current]]) {
    const c = cmpVer(v, cur);
    if (c !== 0) parts.push(name + " " + cur + " → " + v);
    if (c < 0) back.push(name + " " + cur);
  }
  const down = back.length > 0;
  if (!(await ask(down ? t("allDowngrade", parts.join(", "), back.join(", ")) : t("allConfirm", parts.join(", "))))) return;
  allBusy = true;
  $("rfwDiff").textContent = "";
  renderAll();
  const r = await postJson("/api/robin/update", down ? { install: "all", downgrade: true } : { install: "all" });
  if (r.status !== 202) {
    allBusy = false;
    $("allMsg").textContent = t("fail", errText(r.j.error ?? r.status));
    return void renderAll();
  }
  $("allMsg").textContent = t("allChecking");
  allPoll = setTimeout(loadAll, 500);
}
$("updAll").addEventListener("click", allStart);
// Why Update all has nothing to start ("" when it can start, or nothing better to say than the boxes below).
function allReason() {
  const u = upd, rb = rfw && rfw.robin;
  if (!u || !rfw) return t("fail", errText("network"));
  if (u.rebooting) return t("updWaitMount");
  if (!u.internet) return t("updOffline");
  if (u.official === false) return t("customBridge");
  if (!rb) return t("fail", errText("norobin"));
  if (!rb.loader) return t("fail", errText("noloader"));
  if (!rb.official) return t("fail", errText("custom"));
  if (!u.latest) return u.error ? t("fail", errText(u.error)) : ""; // the lookup failed: the Update box says why too
  // The banner also stands for a Drive older than this Link while already on the channel's latest release.
  if (cmpVer(rb.version, u.latest) === 0 && cmpVer(rb.version, u.current) < 0) return t("allDriveCurrent", rb.version);
  return t("allNone");
}
// The banner's Update all (app.js): the Update tab is open; start once both boxes are loaded. Never a dead button:
// a release not known yet is looked up first, anything else that stops it is said in #allMsg.
on("updAll", async () => {
  await Promise.all([loadUpd(), loadRfw()]);
  if (upd && upd.internet && !upd.latest && !uploading && upd.official !== false) {
    await ghStart({ check: true });
    for (let i = 0; updPoll && i < 120; i++) await sleep(500); // the check's own poll ends it
  }
  if (allTarget()) return allStart();
  $("allMsg").textContent = allReason() || t("fail", errText("busy")); // no reason and no release: the lookup was refused (Link busy)
});

// The Link's pushes (push.js): info on every page, the rest while their Settings tab is open.
const tabs = () => {
  const shown = S.page === "settings";
  wantPush("nets", shown && sub === "net");
  wantPush("sd", shown && sub === "sd");
  wantPush("cat", shown && sub === "sd");
};
on("page", tabs);
on("push:info", showInfo);
on("push:nets", showNets);
on("push:sd", showSd);
on("push:cat", showCat);
// Settings sub-page shown: load what it shows. The info is refreshed every 10 s anyway (banner).
on("sub", (name) => {
  sub = name;
  tabs();
  if (name === "net") loadNets();
  if (name === "sd") { loadSd(); loadCat(); }
  if (name === "upd") { loadUpd(); loadRfw(); loadRst(); }
  render();
});
on("lang", () => { render(); renderUpd(); renderRfw(); renderCat(); });
setInterval(() => {
  if (document.hidden) return;
  if (!pushed("info")) loadInfo();
  if (S.page === "settings" && sub === "net" && !pushed("nets")) loadNets();
  if (S.page === "settings" && sub === "sd" && !pushed("sd") && !(state.sd && state.sd.busy)) loadSd(); // a busy card is polled every second
  if (S.page === "settings" && sub === "sd" && !pushed("cat") && !(cat && (cat.phase === "build" || cat.phase === "waiting"))) loadCat(); // a build: every 2 s
}, 10000);
