// Settings > Network (Iris info, saved hotspots, own WiFi password), SD card and Update. Iris HTTP API only.
import { t, errText, getLang } from "./text.js";
import { $, S, on, emit, el, ask, notify, getJson, postJson, fetchApi, sleep, keepAwake, runStart, runSeen, runOpen, runEnd } from "./ui.js";
import { pushed, wantPush } from "./push.js";
import { pid } from "./pid.js";
import { watching } from "./prime.js";
import { startWorker } from "./measwork.js";
import { JOBS, keptParts, dropParts, sendFile } from "./catwork.js";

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

// The folder check Iris ran when it mounted the card (GET /api/sd "check").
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

// ---- Star catalog, its Tycho IDs (stars.ids) and the object catalog (GET /api/catalog; upload in pieces: a
// chosen file, or what this page builds itself in a Worker, catwork.js: stars.bin + stars.ids from Tycho-2, objects.bin
// from OpenNGC). One job at a time ----
let cat = null, catUp = false; // catUp: this page uploads or builds
let mk = null; // the build on this page: {stop: AbortController, end(result): ends the Worker's part}
let upOpen = false; // an upload of this page, and 30 s after one that failed: Iris may still count it as running
const upElsewhere = (c) => !!c && c.phase === "upload" && !upOpen; // a first piece from here would end that one
// Another tab of this browser says so when it builds or uploads (navigator.locks needs HTTPS).
const catTabs = typeof BroadcastChannel === "undefined" ? null : new BroadcastChannel("oac-cat");
let tabBusy = false;
if (catTabs) catTabs.onmessage = ({ data }) => {
  if (data !== "?") tabBusy = true;
  else if (catUp) catTabs.postMessage("busy");
};
async function otherTab() {
  tabBusy = false;
  if (catTabs) catTabs.postMessage("?");
  await sleep(200);
  return tabBusy;
}
function renderCat() {
  const c = cat;
  $("catInfo").textContent = !c ? "-" : !c.card ? t("sdNone") : !c.present ? t("catNone")
    : t("catInfo", c.stars.toLocaleString(getLang()), c.mag.toFixed(1), (c.bytes / 1048576).toFixed(1));
  $("catIds").textContent = !c || !c.present || !c.ids ? "" : c.ids.present ? t("catIds") : t("catNoIds");
  const o = c && c.objects;
  $("objInfo").textContent = !c ? "-" : !c.card ? t("sdNone") : !o || !o.present ? t("objNone")
    : t("objInfo", o.count.toLocaleString(getLang()), o.time ? new Date(o.time * 1000).toLocaleDateString(getLang()) : "-");
  $("catUpload").disabled = $("catBuild").disabled = $("objBuild").disabled = !c || !c.card || catUp;
  $("catCancel").hidden = !mk;
}
async function loadCat() {
  showCat(await getJson("/api/catalog"));
}
function showCat(c) {
  if (c) cat = c;
  renderCat();
}
async function uploadCat() {
  if (catUp) return;
  const f = $("catFile").files[0], say = (s, ok) => notify("jobCatalog", s, ok);
  say(f ? "" : t("catPick"));
  if (!f) return;
  // Which file it is, by its first 8 bytes: stars.bin, stars.ids or objects.bin.
  const magic = String.fromCharCode(...new Uint8Array(await f.slice(0, 8).arrayBuffer().catch(() => new ArrayBuffer(0))));
  const kind = { OACSTAR1: "stars", OACTYCID: "ids", OACNOBJ1: "objects" }[magic];
  if (kind === undefined) return say(t("catWrong"));
  let err;
  try {
    catBusy(true);
    err = await sendCat([{ file: kind, blob: f }]);
  } catch (e) {
    err = String(e?.message || e);
  } finally {
    catBusy(false);
  }
  say(err === null ? t("catDone") : err === "type" ? t("catWrong") : t("fail", errText(err)), err === null);
  loadCat();
}
// [{file, blob}] one after the other, one progress for all; null or the error (sendFile's), and `sent` on each file that is in
// place. A file whose piece got lost starts again, twice at most: Iris takes the pieces in order only.
async function sendCat(files, signal) {
  if (upElsewhere(await getJson("/api/catalog"))) return "busy";
  upOpen = true;
  try {
    const all = files.reduce((n, f) => n + f.blob.size, 0);
    let sent = 0;
    for (const f of files) {
      let err = "";
      for (let n = 0; n < 3 && ["", "network", "offset"].includes(err); n++) {
        err = await sendFile(f.file, f.blob, (cat && cat.piece) || 65536, fetchApi, (off) => {
          $("catProg").value = Math.floor((100 * (sent + off)) / all);
          $("catMsg").textContent = t("catUploading", $("catProg").value);
        }, signal);
      }
      if (err !== null) return err;
      f.sent = true;
      sent += f.blob.size;
    }
    upOpen = false;
    return null;
  } finally {
    if (upOpen) setTimeout(() => { upOpen = false; }, 30000);
  }
}
const warnLeave = (e) => { // the browser asks before the page closes or reloads
  e.preventDefault();
  e.returnValue = "";
};
function catBusy(on) {
  catUp = on;
  $("catProg").value = 0;
  $("catMsg").textContent = "";
  $("catProg").hidden = !on;
  (on ? addEventListener : removeEventListener)("beforeunload", warnLeave);
  keepAwake("catUp", on);
  renderCat();
}
$("catUpload").addEventListener("click", uploadCat);

// The build starts only on a tap (and a yes): the buttons, or the "catalog missing" banner (app.js emits catBuild). The
// downloaded parts stay on this phone until the files are on the card: the next build goes on from them.
async function buildCat(kind) {
  if (catUp) return;
  const title = kind === "stars" ? "catTitle" : "objTitle";
  notify(title, "");
  catUp = true; // a second tap while this one asks
  renderCat();
  const [c, j, kept, other] = await Promise.all([getJson("/api/catalog"), getJson("/api/jobs"), keptParts(kind), otherTab()]);
  catUp = false;
  showCat(c);
  // What Iris would refuse at the upload is said before the download. No answer from Iris: the parts can come first.
  const no = watching() ? "notprime" : c && !c.card ? "nocard" : other || upElsewhere(c) ? "busy"
    : j && (j.jobs || []).some((x) => ["light", "dark", "restack"].includes(x.kind)) ? "session" : "";
  if (no) return notify(title, t("fail", errText(no)));
  const text = t(kind === "stars" ? "catAsk" : "objAsk") + (kept ? "\n" + t("catAskKept", kept, JOBS[kind].length) : "");
  if (!(await ask(text, t("bCatalogGo"))) || catUp) return;
  const run = mk = { stop: new AbortController(), end: null };
  let err, files = [];
  try {
    catBusy(true);
    $("catProg").scrollIntoView({ block: "center" }); // from the banner the page opens at its top
    if (await otherTab()) err = "busy"; // the question may have been open in both
    else if (run.stop.signal.aborted) err = "cancelled";
    else ({ error: err, files = [] } = await makeCat(kind, run));
    err ||= await sendCat(files, run.stop.signal);
    if (!err) await dropParts(kind);
  } catch (e) {
    err = e instanceof RangeError ? "memory" : String(e?.message || e);
  } finally {
    mk = null;
    catBusy(false);
  }
  const left = err && await keptParts(kind);
  notify(title, [!err ? t("catDone") : err === "cancelled" ? t("catCancelled") : t("fail", errText(err)),
    err && files[0]?.sent ? t("catNoIds") : "", // stars.bin is new, and its stars.ids did not follow
    left ? t("catStay") : "", ["srcnet", "srcbad", "server"].includes(err) ? t("catNoSrc") : ""].filter(Boolean).join(" "), !err || err === "cancelled");
  loadInfo(); // the banner goes
  loadCat();
}
// The Worker's part: {files: [{file, blob}]} or {error}.
async function makeCat(kind, run) {
  const w = startWorker("catwork.js"), prog = $("catProg"), msg = $("catMsg");
  if (!w) return { error: "nobuild" };
  const { error, files = [] } = await new Promise((end) => {
    let line = "";
    run.end = end;
    w.onerror = () => end({ error: "nobuild" });
    w.onmessage = ({ data: d }) => {
      if (d.error || d.files) return end(d);
      if (d.of) {
        prog.value = Math.floor((100 * d.done) / d.of);
        line = t("catDown", d.done, d.of, Math.round(d.mb));
      }
      msg.textContent = d.making ? t("catMake") : line + (d.retry ? " " + t("catRetry") : "");
    };
    w.postMessage(kind);
  }).finally(() => w.terminate());
  return { error, files: files.map((f) => ({ file: f.file, blob: new Blob([f.buf]) })) }; // the buffers go here
}
$("catBuild").addEventListener("click", () => buildCat("stars"));
$("objBuild").addEventListener("click", () => buildCat("objects"));
on("catBuild", () => buildCat("stars"));
$("catCancel").addEventListener("click", () => { // the downloaded parts stay, so no question
  if (!mk) return;
  mk.stop.abort();
  if (mk.end) mk.end({ error: "cancelled" });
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

// Resolves to {ok} or {ok:false, error} where error is Iris's code, the HTTP status, or "network" (no reply).
async function postWifi(body) {
  const r = await postJson("/api/wifi", body);
  return r.status === 200 && r.j.ok ? { ok: true } : { ok: false, error: r.j.error ?? r.status };
}
function wifiMsg(src, j) {
  notify(src, j.ok ? t("saved") : j.error === "invalid" ? t("invalid")
    : j.error === "full" ? t("netFull", state.max) : t("fail", errText(j.error)), j.ok);
}
let editing = false; // one list edit in flight: a double tap must not act on a stale order
async function editNets(body) {
  if (editing) return;
  editing = true;
  try {
    const j = await postWifi(body);
    const gone = body.remove !== undefined && j.error === "unknown"; // already removed: just reload
    notify("netsTitle", j.ok || gone ? "" : j.error === "last" ? t("netLast") : t("fail", errText(j.error)));
    await loadNets();
  } finally {
    editing = false;
  }
}
$("hotspotForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  const j = await postWifi({ ssid: $("hsName").value, pass: $("hsPass").value });
  wifiMsg("netsTitle", j);
  if (j.ok) {
    $("hsName").value = $("hsPass").value = "";
    loadNets();
  }
});
$("apForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  wifiMsg("saveAp", await postWifi({ apPass: $("apPass").value }));
  loadInfo();
});

// ---- SD card (GET /api/sd is cached by Iris; polled once a second while it formats) ----
let sdTimer = 0;
async function loadSd() {
  clearTimeout(sdTimer);
  const asked = performance.now(), sd = await getJson("/api/sd");
  showSd(sd);
  const going = !!state.sd && state.sd.busy;
  if (sd && !going && runEnd("sd", asked)) notify("sd", sd.error ? t("sdError", errText(sd.error)) : t("sdDone"), !sd.error);
  if (going ? !pushed("sd") : runOpen("sd")) sdTimer = setTimeout(loadSd, 1000);
}
function showSd(sd) {
  const wasBusy = !!(state.sd && state.sd.busy);
  if (sd) {
    state.sd = sd;
    if (sd.busy && !watching()) runSeen("sd");
  } else if (!wasBusy) state.sd = null; // while formatting, keep waiting through a failed poll
  render();
}
$("sdFormat").addEventListener("click", () => {
  state.sdAsk = true;
  notify("sd", "");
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
  if (r.status === 202) return emit("sdFormat"); // the card's line says it formats
  notify("sd", r.status === 409 ? t("sdBusyErr") : t("fail", errText(r.j.error ?? r.status)));
  loadSd();
});
on("sdFormat", () => {
  runStart("sd");
  state.sd = { ...state.sd, busy: true };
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

// The release's .sig file: "<version>:<128 hex>" (Iris checks the signature; this only catches a wrong file).
async function readSig(file) {
  const txt = file ? (await file.text().catch(() => "")).trim() : "";
  const m = /^(\d{1,3}\.\d{1,3}\.\d{1,3}(?:-beta\.[1-9]\d{0,2})?):[0-9a-fA-F]{128}$/.exec(txt);
  return m ? { text: txt, ver: m[1] } : null;
}
// Version order as Iris's (core/UpdateApi): X.Y.Z-beta.1 < X.Y.Z-beta.2 < X.Y.Z. <0, 0, >0.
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
  const msg = $("updMsg"), say = (s, ok) => notify("jobIris", s, ok);
  const file = input.files[0];
  const sigFile = $("sigFile").files[0];
  say(file && sigFile ? "" : t("pick"));
  if (!file || !sigFile) return;
  uploading = true;
  const sig = await readSig(sigFile);
  if (!looksLikeFirmware(await head(file)) || !sig) {
    uploading = false;
    return say(t(sig ? "wrongFw" : "wrongSig"));
  }
  // Ask first rather than send a megabyte Iris refuses: the mount must be quiet, and an image not newer than
  // this Iris (a rollback or reinstall) needs the user's confirm.
  const u = await getJson("/api/update");
  if (u && !u.quiet) {
    uploading = false;
    return say(t("fail", errText("mount busy")));
  }
  if (u && u.official === false) {
    uploading = false;
    return say(t("customIris"));
  }
  const cur = u ? u.current : S.info ? S.info.version : "";
  const down = cmpVer(sig.ver, cur) <= 0;
  if (down && !(await ask(t("updDowngrade", sig.ver, cur)))) {
    uploading = false;
    return;
  }
  const prog = $("prog");
  prog.value = 0;
  prog.hidden = false;
  msg.textContent = t("uploading", 0);
  keepAwake("upload", true);
  const xhr = new XMLHttpRequest();
  xhr.open("POST", "/api/update?target=app&sig=" + sig.text + (down ? "&downgrade=1" : ""));
  xhr.setRequestHeader("Content-Type", "application/octet-stream");
  xhr.setRequestHeader("X-OAC-Id", pid); // Iris's prime rule (pid.js)
  xhr.upload.onprogress = (ev) => {
    if (!ev.lengthComputable) return;
    const pct = Math.floor((100 * ev.loaded) / ev.total);
    prog.value = pct;
    msg.textContent = t("uploading", pct);
  };
  xhr.onload = () => {
    let j = {};
    try { j = JSON.parse(xhr.responseText); } catch (e) { /* not JSON */ }
    msg.textContent = "";
    say(j.ok ? t("done") : t("fail", errText(j.error ?? xhr.status)), !!j.ok);
    if (!j.ok) prog.hidden = true;
    uploading = false; // after a good one Iris reboots; the page is reloaded anyway
    keepAwake("upload", false);
  };
  xhr.onerror = xhr.ontimeout = () => {
    msg.textContent = "";
    say(t("netErr"));
    prog.hidden = true;
    uploading = false;
    keepAwake("upload", false);
  };
  xhr.send(file);
}
$("fwForm").addEventListener("submit", (e) => { e.preventDefault(); upload($("fwFile")); });

// GitHub releases: Iris itself downloads over the joined hotspot (GET/POST /api/update).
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
  // A custom build installs nothing over WiFi (Iris refuses too): the installer updates it over USB.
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
  const asked = performance.now();
  upd = await getJson("/api/update");
  renderUpd();
  const msg = $("updMsg"), prog = $("prog");
  if (!upd && updPoll) updPoll = setTimeout(loadUpd, 2000); // a missed poll while a job runs: ask again
  if (!upd || uploading && !updPoll) return;
  const p = upd.phase;
  if (p === "checking" || p === "downloading" || p === "verifying") {
    if (!allRunning()) runSeen("iris"); // else Update all says its end
    if (p !== "checking" && upd.total) {
      prog.hidden = false;
      prog.value = Math.floor((100 * upd.got) / upd.total);
    }
    msg.textContent = p === "checking" ? t("updChecking") : p === "verifying" ? t("updVerifying") : t("updDownloading", prog.value);
    clearTimeout(updPoll);
    updPoll = setTimeout(loadUpd, 1000);
    return;
  }
  const end = runEnd("iris", asked);
  if (!end) {
    if (updPoll && !runOpen("iris")) { // Update all's own download
      updPoll = 0;
      prog.hidden = true;
      msg.textContent = "";
    }
    if (upd.rebooting && !upd.quiet) updWaits();
    else if (!upd.internet && !upd.rebooting) msg.textContent = t("updOffline");
    return;
  }
  updPoll = 0;
  uploading = false;
  prog.hidden = p !== "done";
  msg.textContent = "";
  if (!watching() && (!end.own || p === "done")) notify("jobIris", p === "done" ? t(upd.quiet ? "done" : "updWaitMount")
    : p === "failed" ? t("fail", errText(upd.error))
    : upd.newer ? t("updNewer", upd.latest) : upd.latest ? t("updNone") : "", p !== "failed");
  if (p === "done" && !upd.quiet) updWaits();
  renderUpd();
}
// Installed, waiting for a quiet mount: a state that stays on the card (its alert box has announced it).
function updWaits() {
  $("updMsg").setAttribute("aria-live", "off");
  $("updMsg").textContent = t("updWaitMount");
}
async function ghStart(body) {
  if (uploading) return;
  uploading = true;
  notify("jobIris", "");
  renderUpd();
  const r = await postJson("/api/update", body);
  if (r.status !== 202) {
    uploading = false;
    notify("jobIris", t("fail", errText(r.j.error ?? r.status)));
    return void renderUpd();
  }
  runStart("iris");
  updPoll = setTimeout(loadUpd, 500);
}
$("updCheck").addEventListener("click", () => ghStart({ check: true }));
$("updInstall").addEventListener("click", () => upd && upd.latest && ghStart({ github: upd.latest }));
$("updOlder").addEventListener("click", async () => {
  if (!upd || !upd.latest || !(await ask(t("updDowngrade", upd.latest.replace(/^v/, ""), upd.current)))) return;
  ghStart({ github: upd.latest, downgrade: true });
});
// The update channel: Stable (vX.Y.Z releases) or Beta (vX.Y.Z-beta.N pre-releases and stable ones), kept by the
// Iris; Motus's update follows it too. A switch looks the channel's latest release up again.
$("updChannel").addEventListener("change", async () => {
  const r = await postJson("/api/update", { channel: $("updChannel").value });
  notify("updChannel", r.status === 200 ? t($("updChannel").value === "beta" ? "chBeta" : "chStable") : t("fail", errText(r.j.error ?? r.status)), r.status === 200);
  await loadUpd();
  if (r.status === 200 && upd && upd.internet) ghStart({ check: true });
});

// ---- Motus: the controller, updated by Iris through its loader (GET/POST /api/motus/update) ----
const RFW_RUN = ["checking", "downloading", "verifying", "backup", "entering", "sync", "writing", "finishing", "starting", "readback"];
const RFW_TEXT = { checking: "rfwChecking", downloading: "rfwDownloading", verifying: "rfwVerifying", backup: "rfwBackup",
  entering: "rfwEntering", sync: "rfwSync", writing: "rfwWriting", finishing: "rfwFinishing", starting: "rfwStarting",
  readback: "rfwReadback" };
let rfw = null;       // last GET /api/motus/update
let rfwPoll = 0;
let rfwBusy = false;  // a job this page started and has not seen end
let rfwJob = "";      // check, save or install: what the end message says
let allPoll = 0;      // Update all (below): its poll
let allBusy = false;  // Update all watched by this page (started here or found running) and not seen end yet
const allRunning = () => !!(rfw && rfw.all && (rfw.all.phase === "checking" || rfw.all.phase === "running"));
function renderRfw() {
  const r = rfw, rb = r && r.motus;
  const kind = rb ? t(rb.official ? "rfwOfficial" : "rfwCustom") : "";
  $("rfwInfo").textContent = !r ? "-" : !rb ? t("rfwNoMotus")
    : t("rfwMotus", rb.version, kind) + (!rb.loader ? " " + t("rfwNoLoader") : !rb.official ? " " + t("rfwCustomMsg") : "");
  $("rfwAvail").textContent = r && r.available ? r.available : "-";
  $("rfwCardHas").textContent = r && r.card ? t("rfwCardHas", r.card) : "";
  const running = !!r && RFW_RUN.includes(r.phase);
  const motusOk = !rb || (rb.loader && rb.official); // a Motus that does not answer may wait in its loader
  $("rfwCheck").disabled = !r || !r.internet || running || rfwBusy;
  const inst = $("rfwInstall"), card = $("rfwCard");
  inst.hidden = !(r && r.offer === "newer" && r.internet && motusOk);
  inst.textContent = t("rfwInstall", (r && r.available) || "");
  card.hidden = !(r && r.card && r.cardOfficial && motusOk);
  card.textContent = t("rfwCardInstall", (r && r.card) || "");
  inst.disabled = card.disabled = running || rfwBusy;
  $("rfwIris").textContent = r && "irisOfficial" in r ? t("rfwIris", t(r.irisOfficial ? "rfwOfficial" : "rfwCustom"), t(r.channel === "beta" ? "chBeta" : "chStable")) : "";
  renderRst();
  renderAll();
}

// ---- Restore Motus's settings from a backup on the card (/OAC/BACKUP, GET /api/motus/backups) ----
let rstFiles = null; // names, newest first
let rstPoll = 0;
async function loadRst() {
  const j = await getJson("/api/motus/backups");
  rstFiles = j && Array.isArray(j.files) ? j.files : [];
  const sel = $("rstFile"), keep = sel.value;
  sel.replaceChildren(...rstFiles.map((f) => el("option", { value: f, selected: f === keep }, f.replace(/^motus-settings-|\.json$/g, ""))));
  renderRst();
}
function renderRst() {
  const r = rfw, busy = !!r && (RFW_RUN.includes(r.phase) || r.restore === "running");
  $("rstGo").disabled = !rstFiles || !rstFiles.length || !(r && r.motus) || busy || rfwBusy;
  if (rstFiles && !rstFiles.length) $("rstMsg").textContent = t("rstNone");
  if (r && r.restore === "running" && !rstPoll) { // one that runs already when the page opens
    runSeen("restore");
    $("rstMsg").textContent = t("rstRunning");
    rstPoll = setTimeout(pollRst, 1000);
  }
}
async function pollRst() {
  const asked = performance.now(), s = await getJson("/api/motus/update");
  if (!s || s.restore === "running") rstPoll = setTimeout(pollRst, s ? 1000 : 2000); // no answer is not the end
  if (!s) return;
  rfw = s;
  renderRfw();
  if (rfw.restore === "running") return;
  rstPoll = 0;
  $("rstMsg").textContent = "";
  if (!runEnd("restore", asked) || watching()) return;
  notify("rstTitle", rfw.restore === "failed" ? t("fail", errText(rfw.restoreError))
    : t("rstDone", rfw.restoreSet) + (rfw.restoreSkipped.length ? " " + t("rstSkipped", rfw.restoreSkipped.join(", ")) : ""), rfw.restore !== "failed");
}
$("rstGo").addEventListener("click", async () => {
  const f = $("rstFile").value;
  if (!f || rstPoll || !(await ask(t("rstConfirm", f)))) return;
  notify("rstTitle", "");
  $("rstMsg").textContent = t("rstRunning");
  const r = await postJson("/api/motus/update", { restore: f });
  if (r.status !== 202) {
    $("rstMsg").textContent = "";
    return notify("rstTitle", t("fail", errText(r.j.error ?? r.status)));
  }
  runStart("restore");
  rstPoll = setTimeout(pollRst, 700);
});
async function loadRfw() {
  const asked = performance.now();
  rfw = await getJson("/api/motus/update");
  renderRfw();
  const msg = $("rfwMsg"), prog = $("rfwProg");
  if (!rfw) {
    if (rfwPoll) rfwPoll = setTimeout(loadRfw, 2000); // Iris was busy (or the loader session holds it): ask again
    return;
  }
  if (allRunning()) { // Update all's own lines (loadAll) say where it is
    prog.hidden = true;
    msg.textContent = "";
    rfwPoll = 0;
    allBusy = true; // its end is shown here too
    runSeen("all");
    if (!allPoll) allPoll = setTimeout(loadAll, 1000);
    return;
  }
  if (RFW_RUN.includes(rfw.phase)) {
    runSeen("motus");
    prog.hidden = rfw.phase !== "writing" && rfw.phase !== "downloading";
    prog.value = rfw.percent;
    msg.textContent = t(RFW_TEXT[rfw.phase], rfw.percent);
    clearTimeout(rfwPoll);
    rfwPoll = setTimeout(loadRfw, 1000);
    return;
  }
  prog.hidden = true;
  const end = runEnd("motus", asked);
  if (!end) return;
  rfwPoll = 0;
  rfwBusy = false;
  const rb = rfw.motus;
  msg.textContent = "";
  const failed = rfw.phase === "failed";
  if (!watching() && (!end.own || rfw.phase === "done")) notify("jobMotus", failed ? t("fail", errText(rfw.error)) : rfwJob === "save" ? t("rfwSaved")
    : rfw.phase === "done" ? t("rfwDone", rb ? rb.version : "?")
    : rfw.offer === "newer" ? t("updNewer", rfw.available) : rfw.offer === "same" ? t("rfwUpToDate") : "", !failed);
  $("rfwDiff").textContent = rfw.phase !== "done" || rfwJob === "save" ? ""
    : (rfw.diff.length ? t("rfwDiff", rfw.diff.join(", ")) : t("rfwSame")) + (rfw.backup ? " " + t("rfwBackupAt", rfw.backup) : "");
  renderRfw();
}
async function rfwStart(body, ver) {
  if (rfwBusy) return;
  if (body.install) {
    const rb = rfw && rfw.motus;
    if (rb && cmpVer(ver, rb.version) <= 0) { // Beta -> Stable never downgrades on its own: the user confirms
      if (!(await ask(t("rfwDowngrade", ver, rb.version)))) return;
      body.downgrade = true;
    } else if (!(await ask(t("rfwConfirm", ver)))) return;
  }
  rfwBusy = true;
  rfwJob = body.check ? "check" : "install";
  notify("jobMotus", "");
  $("rfwDiff").textContent = "";
  renderRfw();
  const r = await postJson("/api/motus/update", body);
  if (r.status !== 202) {
    rfwBusy = false;
    notify("jobMotus", t("fail", errText(r.j.error ?? r.status)));
    return void renderRfw();
  }
  runStart("motus");
  rfwPoll = setTimeout(loadRfw, 500);
}
$("rfwCheck").addEventListener("click", () => rfwStart({ check: true }));
$("rfwInstall").addEventListener("click", () => rfw && rfwStart({ install: "github" }, rfw.available));
$("rfwCard").addEventListener("click", () => rfw && rfwStart({ install: "card" }, rfw.card));
// Offline: the release's motus-<board>-firmware.bin and its .sig go to the card first; the install is the card button.
$("rfwForm").addEventListener("submit", async (e) => {
  e.preventDefault();
  const msg = $("rfwMsg"), say = (s) => { msg.textContent = ""; notify("jobMotus", s); };
  const file = $("rfwFile").files[0], sig = await readSig($("rfwSig").files[0]);
  if (rfwBusy) return;
  if (!file || !$("rfwSig").files[0]) return say(t("pick"));
  say(sig ? "" : t("wrongSig"));
  if (!sig) return;
  rfwBusy = true;
  rfwJob = "save";
  renderRfw();
  keepAwake("rfwUp", true);
  const xhr = new XMLHttpRequest();
  xhr.open("POST", "/api/motus/update?sig=" + sig.text);
  xhr.setRequestHeader("Content-Type", "application/octet-stream");
  xhr.setRequestHeader("X-OAC-Id", pid); // Iris's prime rule (pid.js)
  xhr.upload.onprogress = (ev) => { if (ev.lengthComputable) msg.textContent = t("uploading", Math.floor((100 * ev.loaded) / ev.total)); };
  xhr.onload = () => {
    let j = {};
    keepAwake("rfwUp", false);
    try { j = JSON.parse(xhr.responseText); } catch (err) { /* not JSON */ }
    if (!j.ok) {
      rfwBusy = false;
      say(t("fail", errText(j.error ?? xhr.status)));
      return void renderRfw();
    }
    runStart("motus");
    rfwPoll = setTimeout(loadRfw, 500);
  };
  xhr.onerror = xhr.ontimeout = () => { rfwBusy = false; keepAwake("rfwUp", false); say(t("netErr")); renderRfw(); };
  xhr.send(file);
});

// ---- Update all: both parts from the channel's latest release in one job of Iris, Motus first (POST
// /api/motus/update {"install":"all"}, progress in GET's "all": step k of n, its name, percent) ----
const ALL_STEP = { iris: "allIris", motus: "allMotus", install: "allInstall", restart: "allRestart" };
// The release Update all goes to ("0.19.0"), "" when there is nothing for it: one part at least must be behind it.
function allTarget() {
  const u = upd, rb = rfw && rfw.motus;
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
// The step's name ("download Iris 40%"); `live`: with Motus's own phase while it installs.
function allStepText(a, live) {
  const k = ALL_STEP[a.name];
  if (!k) return "";
  const s = t(k, a.percent);
  return live && a.name === "install" && RFW_TEXT[rfw.phase] ? s + " (" + t(RFW_TEXT[rfw.phase], rfw.percent) + ")" : s;
}
async function loadAll() {
  const asked = performance.now();
  rfw = await getJson("/api/motus/update");
  if (!rfw) return void (allPoll = setTimeout(loadAll, 2000)); // Iris was busy: ask again
  renderRfw();
  renderUpd();
  const a = rfw.all, msg = $("allMsg"), prog = $("allProg");
  if (!a) return void (allPoll = 0);
  if (allRunning()) {
    allBusy = true;
    runSeen("all");
    msg.textContent = a.phase === "checking" ? t("allChecking") : t("allStep", a.step, a.steps, allStepText(a, true));
    prog.hidden = !(a.name === "iris" || a.name === "motus" || (a.name === "install" && rfw.phase === "writing"));
    prog.value = a.name === "install" ? rfw.percent : a.percent;
    allPoll = setTimeout(loadAll, 1000);
    return;
  }
  allPoll = 0;
  prog.hidden = true;
  const end = runEnd("all", asked);
  if (!end) return;
  allBusy = false;
  msg.textContent = "";
  if (a.phase === "failed") {
    // Every failure leaves Iris as it was (a failed select never sets the boot slot). An install that failed may
    // leave Motus in its loader, where Update all cannot reach it: its image is on the card for the Motus box.
    const rb = rfw.motus;
    if (!end.own && !watching()) notify("jobAll", (a.step ? t("allFailedAt", a.step, a.steps, allStepText(a, false), errText(a.error)) : t("allFailed", errText(a.error)))
      + " " + t("allIrisKept")
      + (a.name === "install" && rfw.card ? " " + t("allCardRetry", t("rfwCardInstall", rfw.card)) : "")
      + (a.name === "restart" && rb ? " " + t("rfwDone", rb.version) : ""));
  } else if (a.phase === "done") {
    if (!watching()) notify("jobAll", !a.iris && !a.motus ? t("allNone") : a.iris ? t("updWaitMount") : t("rfwDone", rfw.motus ? rfw.motus.version : "?"), true);
    $("rfwDiff").textContent = !a.motus ? "" : (rfw.diff.length ? t("rfwDiff", rfw.diff.join(", ")) : t("rfwSame")) + (rfw.backup ? " " + t("rfwBackupAt", rfw.backup) : "");
  }
  renderAll();
  loadUpd();
}
async function allStart() {
  const v = allTarget();
  if (!v || allBusy || allRunning()) return;
  // What moves (the server skips a part already on the release); going back needs the confirm, as for one part.
  const parts = [], back = [];
  for (const [name, cur] of [["OAC Motus", rfw.motus.version], ["OAC Iris", upd.current]]) {
    const c = cmpVer(v, cur);
    if (c !== 0) parts.push(name + " " + cur + " → " + v);
    if (c < 0) back.push(name + " " + cur);
  }
  const down = back.length > 0;
  if (!(await ask(down ? t("allDowngrade", parts.join(", "), back.join(", ")) : t("allConfirm", parts.join(", "))))) return;
  allBusy = true;
  notify("jobAll", "");
  $("rfwDiff").textContent = "";
  renderAll();
  const r = await postJson("/api/motus/update", down ? { install: "all", downgrade: true } : { install: "all" });
  if (r.status !== 202) {
    allBusy = false;
    notify("jobAll", t("fail", errText(r.j.error ?? r.status)));
    return void renderAll();
  }
  runStart("all");
  $("allMsg").textContent = t("allChecking");
  allPoll = setTimeout(loadAll, 500);
}
$("updAll").addEventListener("click", allStart);
// Why Update all has nothing to start ("" when it can start, or nothing better to say than the boxes below).
function allReason() {
  const u = upd, rb = rfw && rfw.motus;
  if (!u || !rfw) return t("fail", errText("network"));
  if (u.rebooting) return t("updWaitMount");
  if (!u.internet) return t("updOffline");
  if (u.official === false) return t("customIris");
  if (!rb) return t("fail", errText("nomotus"));
  if (!rb.loader) return t("fail", errText("noloader"));
  if (!rb.official) return t("fail", errText("custom"));
  if (!u.latest) return u.error ? t("fail", errText(u.error)) : ""; // the lookup failed: the Update box says why too
  // The banner also stands for a Motus older than this Iris while already on the channel's latest release.
  if (cmpVer(rb.version, u.latest) === 0 && cmpVer(rb.version, u.current) < 0) return t("allMotusCurrent", rb.version);
  return t("allNone");
}
// The banner's Update all (app.js): the Update tab is open; start once both boxes are loaded. Never a dead button:
// a release not known yet is looked up first, anything else that stops it is said.
on("updAll", async () => {
  await Promise.all([loadUpd(), loadRfw()]);
  if (upd && upd.internet && !upd.latest && !uploading && upd.official !== false) {
    await ghStart({ check: true });
    for (let i = 0; updPoll && i < 120; i++) await sleep(500); // the check's own poll ends it
  }
  if (allTarget()) return allStart();
  const why = allReason() || t("fail", errText("busy"));
  notify("jobAll", why, why === t("allNone")); // no reason and no release: the lookup was refused (Iris busy)
});

// Iris's pushes (push.js): info on every page, the rest while their Settings tab is open.
const tabs = () => {
  const shown = S.page === "settings";
  wantPush("nets", shown && sub === "net");
  wantPush("sd", shown && sub === "sd");
  if (runOpen("sd")) loadSd(); // its end is said on any page
  wantPush("cat", shown && sub === "sd");
};
on("page", tabs);
on("push:info", showInfo);
on("push:nets", showNets);
on("push:sd", (sd) => {
  showSd(sd);
  if (!sd.busy && runOpen("sd")) loadSd(); // the end is read from an answer asked for now
});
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
  if (S.page === "settings" && sub === "sd" && !pushed("cat")) loadCat();
}, 10000);
