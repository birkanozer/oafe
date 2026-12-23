// The compare page (compare.html): opens FITS and JPEG files into a grid of panels that share one zoom and centre
// (relative to each image's size) and, for FITS of the same unit class, one stretch taken from the reference image.
// The images live in compare.worker.js; this file only asks it for the visible crop of each panel.
import { init, t, lang } from "./text.js";
import { labelOf, noField, sortOrder, tableOf, tableTsv } from "./labels.js";
import * as store from "./store.js";
import { match, recordOf, targetClass } from "./record.js";
import { stored as myRig } from "./rig.js";
import * as bench from "./bench.js";
import { alertBox, clearAlert, placeAlerts } from "./alert.js";
import { parseJpegExif } from "./exif.js";

const $ = (id) => document.getElementById(id);
const MAX = 8;
const ZMAX = 64; // zoom beyond fit
const IS_IMAGE = /\.(fits?|fts|jpe?g)$/i;
const CAP = matchMedia("(pointer: coarse)").matches ? { total: 24e6, image: 6e6 } : { total: 48e6, image: 24e6 };

// { img, name, kind, w, h, ch, unit, cls, cards | fields, stats, auto, flip, bayer, el, canvas,
//   s: the user's stretch, null = auto }
const panels = [];
let ref = null; // the reference panel of the linked stretch (a FITS)
let shown = []; // the panels in the order the grid shows them (the sort), for blink, the table and the probe
// The blink view: its own canvas, drawn like a panel with whichever picked panel is current.
const bk = { canvas: $("bkCanvas"), i: 0, cur: null, timer: 0 };
let probeAt = null; // { x, y }: the probed spot as a fraction of each image's width and height
const view = { z: 1, cx: 0.5, cy: 0.5 }; // shared: zoom over fit, centre as a fraction of each image's width/height

let worker = null, nextId = 1, live = false, dead = false;
const pending = new Map();
// A Worker that dies after it was ready (out of memory): every call fails at once, one message says to reload.
const onDead = (res) => {
  if (dead) return;
  if (!live) return res(false); // no module workers: the import fails
  dead = true;
  for (const r of pending.values()) r({ ok: false, error: "read" });
  pending.clear();
  alertBox("dead", t("cmpDead"));
};
const ready = new Promise((res) => {
  try {
    worker = new Worker("compare.worker.js", { type: "module" });
  } catch (e) {
    res(false);
    return;
  }
  worker.onerror = worker.onmessageerror = () => onDead(res);
  worker.onmessage = (e) => {
    if ("ready" in e.data) return res((live = e.data.ready));
    pending.get(e.data.id)?.(e.data);
    pending.delete(e.data.id);
  };
});
const call = (msg, transfer = []) => new Promise((res) => {
  if (dead) return res({ ok: false, error: "read" });
  const id = nextId++;
  pending.set(id, res);
  worker.postMessage({ id, ...msg }, transfer);
});

const num = (x) => x.toLocaleString(lang, { maximumSignificantDigits: 4 });
const say = (text) => alertBox("open", text, { add: true }); // why a file did not open: a line per file
const fits = () => panels.filter((p) => p.kind === "fits");
const linkedTo = (p) => ($("linked").checked && ref && p.kind === "fits" && p.cls === ref.cls ? ref : p);
const viewKey = "oac-cmp-sort"; // the only thing kept: the sort choice
try { $("sort").value = localStorage.getItem(viewKey) || "group"; } catch (e) { /* blocked */ }
if (!$("sort").value) $("sort").value = "group";
const stretchOf = (p) => { const o = linkedTo(p); return o.s || o.auto; };

// ---- loading ----

let queue = ready;
// The one entry point for a file's bytes (the inputs and the Gallery). Adds run one at a time so the caps count every
// image before the next one. shared: { credit (its line), latBand } of a Gallery image, never one of "mine".
export function addImage(name, buf, shared = {}) {
  const job = queue.then(async (ok) => {
    if (ok) await load(name, buf, shared);
    return ok;
  });
  queue = job.catch(() => true);
  return job;
}

// The caps count what an image holds (p.cost, from the Worker, in mono-pixel units: a mosaic 2, an RGB cube 3), and the
// Worker refuses over-budget files before it allocates the prepared copy.
// shortcut: switching a mono image to a Bayer pattern later updates the total but is not refused.
const refuse = (name, left) =>
  say(left < CAP.image ? t("cmpCapTotal", name, CAP.total / 1e6) : t("cmpCapImage", name, CAP.image / 1e6));

async function load(name, buf, shared) {
  if (panels.length >= MAX) return say(t("cmpCapCount", name, MAX));
  const left = CAP.total - panels.reduce((a, p) => a + p.cost, 0);
  const budget = Math.min(CAP.image, left);
  const r = await call({ op: "add", name, buf, maxPixels: budget, maxCost: budget }, [buf]);
  if (!r.ok) {
    if (r.error !== "toobig") return say(t("cmpBad", name, t("cmpErrs")[r.error] ?? r.error));
    return refuse(name, left);
  }
  const p = { ...r, ...shared, name, s: null, el: $("panelT").content.firstElementChild.cloneNode(true) };
  delete p.id;
  delete p.ok;
  p.el.querySelectorAll("[data-t]").forEach((el) => { el.textContent = t(el.dataset.t); });
  p.canvas = p.el.querySelector("canvas");
  p.canvas.setAttribute("aria-label", name);
  p.el.setAttribute("aria-label", name);
  wire(p);
  setupRecord(p);
  panels.push(p);
  if (!ref && p.kind === "fits") ref = p;
  $("grid").appendChild(p.el);
  refresh();
}

async function openFiles(files, onlyImages) {
  clearAlert("open");
  clearAlert("keep");
  if (dead) return alertBox("dead", t("cmpDead"));
  for (const f of files) {
    if (onlyImages && !IS_IMAGE.test(f.name)) continue;
    if (panels.length >= MAX) { say(t("cmpCapCount", f.name, MAX)); break; }
    // A FITS cube of -64 floats is 24 bytes a pixel: a file bigger than that for the per-image cap is never read.
    if (f.size > CAP.image * 24 + 64 * 2880) { say(t("cmpCapImage", f.name, CAP.image / 1e6)); continue; }
    let buf;
    try {
      buf = await f.arrayBuffer();
    } catch (e) {
      say(t("cmpBad", f.name, t("cmpErrs").read));
      continue;
    }
    const n = panels.length;
    await addImage(f.name, buf);
    if (panels.length > n) { // only a file the page accepted, as it is on disk
      const p = panels[panels.length - 1];
      p.file = f; // a handle, no bytes: switching Keep on later can still store it
      p.fileId = await keepFile(f);
      await keepRecord(p);
    }
  }
}

// ---- keeping on this device (off by default; nothing is written while the switch is off) ----

let db = null; // the IndexedDB, open while data is kept or the switch is on
const mb = (b) => (b / 1e6).toLocaleString(lang, { maximumSignificantDigits: 2 });

async function keepFile(f) {
  if (!db || !store.keep()) return 0;
  let id = 0;
  try {
    id = await store.putFile(db, f.name, f);
  } catch (e) {
    alertBox("keep", t("cmpKeepFull", f.name), { add: true });
  }
  drawStored();
  return id;
}

// ---- the measurement record of each image (record.js): kept with the switch on, rebuilt when the rig form, the
// target class or the latitude change ----

// the rig form's keys (input class r-<key>); camPos and camera are text
const TYPED = ["aperture", "telFocal", "eyepFl", "barlow", "camPos", "camLens", "camera", "scale"], TEXT = ["camPos", "camera"];
const hasCard = (p, k) => (p.cards ?? p.fields).some((c) => c.key.toUpperCase() === k);
const recordOfPanel = (p) => ({ ...recordOf(p.cards ?? p.fields, p.meas ?? null, { ...p.typed, lat: p.credit ? p.latBand : $("lat").value, cls: p.cls }, p.kind),
  ...(p.credit && { credit: p.credit }) }); // kept with the image

// The Worker's measure, once per image (and again after a Bayer change); an image it cannot measure has meas null. A
// reply for an older Bayer choice (p.measTk moved on) is dropped.
async function measure(p) {
  if (p.kind !== "fits" || p.meas !== undefined) return;
  const tk = (p.measTk ??= 0);
  p.measing ||= call({ op: "measure", img: p.img }).then((r) => {
    if (tk === p.measTk) Object.assign(p, { meas: r.ok ? r.meas : null, measing: null });
  });
  await p.measing;
}

async function keepRecord(p) {
  if (!db || !store.keep()) return;
  await measure(p);
  try {
    if (p.recId) await store.remove(db, -p.recId); // a negative id deletes the record only, not its file
    p.recId = await store.putRecord(db, recordOfPanel(p), p.fileId || null);
  } catch (e) { /* the file's own message came from keepFile */ }
  drawStored();
}
const rekeep = (p) => { clearTimeout(p.rekeep); p.rekeep = setTimeout(() => keepRecord(p), 600); };

// The target class select and, for a file without the m18 optics cards, the rig form (aperture, telescope focal length
// and camera lens from the calculator's stored rig, the pixel scale from the file, the OV5640 for an Iris file without
// INSTRUME). old: the kept record of a reopened file, whose class and typed values come back.
function setupRecord(p, old = null) {
  const q = (c) => p.el.querySelector(c), rig = myRig();
  p.typed = {};
  p.cls = old?.cls ?? targetClass(labelOf(p).head.find((x) => x.key === "lblTarget")?.text);
  q(".cls").value = p.cls;
  q(".cls").onchange = () => { p.cls = q(".cls").value; rekeep(p); };
  const form = q(".rigform");
  form.hidden = hasCard(p, "TELFOCAL");
  if (form.hidden) return;
  const card = (k) => (p.cards ?? p.fields).find((c) => c.key.toUpperCase() === k)?.value;
  const iris = String(card("SWCREATE") ?? card("Software") ?? "").startsWith("OAC Iris");
  const pre = { aperture: card("APTDIA") ?? rig.d, telFocal: rig.fl, camLens: rig.camFl, scale: card("PIXSCALE"),
    camera: card("INSTRUME") ?? (iris ? "OAC OV5640" : undefined) };
  for (const k of old?.typed ?? []) if (TYPED.includes(k)) pre[k] = old.rig[k];
  form.querySelectorAll(".r-camPos option[value]:not([value=''])").forEach((o) => { o.textContent = t("lblPos")[o.value]; });
  const read = () => {
    p.typed = {};
    for (const k of TYPED) {
      const v = q(".r-" + k).value.trim();
      if (v !== "") p.typed[k] = TEXT.includes(k) ? v : +v.replace(",", ".");
    }
  };
  for (const k of TYPED) q(".r-" + k).value = pre[k] ?? "";
  read();
  form.oninput = () => { read(); rekeep(p); };
}
$("lat").oninput = () => {
  try { store.keep() ? localStorage.setItem("oac-cmp-lat", $("lat").value) : localStorage.removeItem("oac-cmp-lat"); } catch (e) { /* not kept */ }
  panels.forEach(rekeep);
  if (mode === "bench") drawBench();
};
const forgetTyped = () => { // the latitude, and the names of the Share sheet
  for (const k of ["oac-cmp-lat", "oac-contrib-credit", "oac-contrib-login"]) try { localStorage.removeItem(k); } catch (e) { /* blocked */ }
};
try { if (store.keep()) $("lat").value = localStorage.getItem("oac-cmp-lat") ?? ""; } catch (e) { /* blocked */ }

// The Stored data panel: the place and size, each kept image with Delete, Delete all.
async function drawStored() {
  $("storedBox").hidden = !db;
  if (!db) return;
  const items = await store.list(db), quota = await store.quota();
  $("storedInfo").textContent = t("cmpStoredInfo", items.length, mb(items.reduce((a, x) => a + x.bytes, 0)))
    + (quota ? " " + t("cmpStoredQuota", mb(quota)) : "");
  $("storedList").replaceChildren(...items.map((x) => {
    const li = document.createElement("li"), b = document.createElement("button"), name = x.name || x.label;
    b.type = "button";
    b.textContent = t("cmpDelete");
    b.setAttribute("aria-label", t("cmpDelete") + ": " + name);
    b.onclick = async () => {
      await store.remove(db, x.id);
      kept = kept.filter((k) => k.id !== -x.id);
      drawStored();
      if (mode === "bench") drawBench();
    };
    li.append(`${name} · ${mb(x.bytes)} MB `, b);
    return li;
  }));
  $("storedAll").disabled = !items.length;
}

// At the start: the switch as it was left; with data kept, one dialog asks Keep or Delete.
async function startKeep() {
  db = await store.open(false);
  if (store.keep() && !db && !(db = await store.open())) {
    store.setKeep(false);
    $("keepNote").textContent = t("cmpKeepNo");
  }
  $("keep").checked = store.keep();
  await drawStored();
  const items = db ? await store.list(db) : [];
  if (!items.length) return;
  $("keptText").textContent = t("cmpKeptDlg", items.length, mb(items.reduce((a, x) => a + x.bytes, 0)));
  $("keptDlg").showModal();
  placeAlerts();
}

// Keep in the dialog: the kept files open again as if opened now (through the Worker, the same caps) with their class
// and typed rig values, and the kept records without a file join the Benchmark as this device's own. Once a visit.
let kept = []; // [{ id, rec }]: kept records without a file
async function reopenKept() {
  const recs = await store.records(db);
  kept = recs.filter((x) => !x.file && !x.rec.credit).map((x) => ({ id: x.id, rec: x.rec }));
  for (const { id } of (await store.list(db)).filter((x) => x.id > 0)) {
    const f = await store.getFile(db, id), n = panels.length;
    if (!f) continue;
    if (n >= MAX) { say(t("cmpCapCount", f.name, MAX)); break; }
    let buf;
    try {
      buf = await f.blob.arrayBuffer();
    } catch (e) {
      say(t("cmpBad", f.name, t("cmpErrs").read));
      continue;
    }
    const own = recs.filter((x) => x.file === id).at(-1); // the last, as store.list shows
    await addImage(f.name, buf, own?.rec.credit ? { credit: own.rec.credit, latBand: own.rec.cond.latBand } : {});
    if (panels.length === n) continue;
    const p = panels[n];
    Object.assign(p, { fileId: id, recId: own?.id });
    if (own) setupRecord(p, own.rec);
  }
  refresh();
}
$("keptKeep").onclick = () => { $("keptDlg").close(); reopenKept(); };
$("keptDel").onclick = async () => {
  await store.clear(db);
  forgetTyped();
  $("lat").value = "";
  $("keptDlg").close();
  drawStored();
};
$("storedAll").onclick = async () => {
  await store.clear(db);
  forgetTyped();
  kept = [];
  panels.forEach((p) => { p.fileId = p.recId = 0; });
  drawStored();
  if (mode === "bench") drawBench();
};
$("keep").onchange = async () => {
  $("keepNote").textContent = "";
  clearAlert("keep");
  if (!$("keep").checked) {
    forgetTyped();
    return store.setKeep(false);
  }
  db ||= await store.open();
  if (!db) { // private mode or storage blocked
    $("keep").checked = false;
    return alertBox("keep", t("cmpKeepNo"));
  }
  store.setKeep(true);
  await store.askPersist();
  try { if ($("lat").value) localStorage.setItem("oac-cmp-lat", $("lat").value); } catch (e) { /* not kept */ }
  // the open images: their files while the page still has them, and their records
  for (const p of panels) {
    if (!p.fileId && p.file) p.fileId = await keepFile(p.file);
    await keepRecord(p);
  }
  if (panels.some((p) => !p.fileId)) alertBox("keep", t("cmpKeepLate"), { add: true });
  drawStored();
};

// ---- panels ----

function wire(p) {
  const q = (c) => p.el.querySelector(c);
  q(".bayer").onchange = (e) => set(p, { bayer: e.target.value });
  q(".flip").onclick = () => set(p, { flip: !p.flip });
  for (const k of ["black", "mid", "white"]) {
    q(".s-" + k).oninput = () => {
      const s = { ...stretchOf(p) }; // the other two keep their exact values (a slider's step would round them)
      s[k] = +q(".s-" + k).value;
      if (s.white <= s.black) s[k === "white" ? "black" : "white"] = k === "white" ? s.white - 1e-6 : s.black + 1e-6;
      p.s = s;
      refresh();
    };
  }
  q(".pick input").onchange = refresh;
  q(".sharebox").hidden = p.kind !== "fits" || !!p.credit;
  q(".share").onclick = () => openShare(p);
  q(".reset").onclick = () => { p.s = null; refresh(); };
  q(".ref").onclick = () => { ref = p; refresh(); };
  q(".remove").onclick = () => {
    call({ op: "drop", img: p.img });
    panels.splice(panels.indexOf(p), 1);
    p.el.remove();
    if (ref === p) ref = fits()[0] || null;
    refresh();
  };
}

async function set(p, change) {
  const r = await call({ op: "set", img: p.img, ...change });
  if (!r.ok) return;
  Object.assign(p, { w: r.w, h: r.h, ch: r.ch, stats: r.stats, auto: r.auto, flip: r.flip, cost: r.cost, s: null }, change);
  if (change.bayer !== undefined) Object.assign(p, { meas: undefined, measing: null, measTk: (p.measTk ?? 0) + 1 }); // a flip measures the same
  refresh();
}

const partText = (x) => {
  const v = t(x.key, x.text);
  return typeof v === "string" ? v : v[x.text] ?? x.text; // lblPos is a map (eyepiece, finder, prime)
};
// The label line: target, exposure x gain, frames, optics, temperature, sky, Iris version, file, then size and state.
function labelText(p) {
  const parts = labelOf(p).parts.map(partText);
  parts.push(t("cmpSize", p.w, p.h));
  if (p.kind === "jpeg") parts.push(t("cmpAsStored"));
  if (p === ref && $("linked").checked && fits().length > 1) parts.push(t("cmpIsRef"));
  if (p.credit) parts.push(p.credit);
  return parts.join(" · ");
}

// The panel's label line and its menu.
function show(p) {
  const q = (c) => p.el.querySelector(c), jpeg = p.kind === "jpeg", linked = linkedTo(p) !== p;
  q(".label").textContent = labelText(p);
  q(".pick").hidden = $("blink").hidden;
  q(".fits").hidden = jpeg;
  q(".jpeg").hidden = !jpeg;
  if (jpeg) return;
  const s = stretchOf(p), lo = Math.min(p.stats.min, p.auto.black), hi = Math.max(p.stats.max, p.auto.white);
  for (const k of ["black", "mid", "white"]) {
    const el = q(".s-" + k);
    if (k !== "mid") Object.assign(el, { min: lo, max: hi, step: (hi - lo) / 1000 || "any" });
    el.value = s[k];
    el.disabled = linked;
    q(".o-" + k).textContent = num(s[k]);
  }
  q(".bayer").value = p.bayer || "auto";
  q(".linked-note").hidden = !linked;
  q(".reset").disabled = linked;
  q(".ref").disabled = p === ref;
}

function refresh() {
  const f = fits(), on = $("linked").checked;
  $("linkBox").hidden = f.length < 2;
  const apart = f.length < 2 ? [] : on ? f.filter((p) => linkedTo(p) !== ref && p !== ref) : f;
  $("sepNote").hidden = !apart.length;
  $("sepNote").textContent = on ? t("cmpSepSome", apart.map((p) => p.name).join(", ")) : t("cmpSepAll");
  $("caps").textContent = t("cmpCaps", MAX, CAP.total / 1e6, CAP.image / 1e6);
  panels.forEach(show);
  layout();
  $("tools").hidden = !panels.length;
  $("latBox").hidden = !panels.length;
  $("bkToggle").hidden = panels.length < 2;
  if (panels.length < 2) $("blink").hidden = true;
  $("bkToggle").setAttribute("aria-pressed", String(!$("blink").hidden));
  if ($("blink").hidden || picked().length < 2) stopBlink();
  showBlink();
  if (probeAt) sendProbe();
  schedule();
  $("viewSw").hidden = !panels.length;
  if (!panels.length) mode = "images";
  showMode();
}

// Grid order, group headers (target or exposure x gain changed) and the header table; rebuilt only when the order,
// the groups or the language change, so a slider drag keeps its focus.
let layoutKey = "";
function layout() {
  const order = $("sort").value === "group" ? sortOrder(panels) : panels.map((_, i) => i);
  const labels = order.map((i) => labelOf(panels[i]));
  const key = lang + order.map((i, k) => panels[i].img + labels[k].group).join();
  shown = order.map((i) => panels[i]);
  if (key === layoutKey) return;
  layoutKey = key;
  const kids = [];
  order.forEach((i, k) => {
    if (!k || labels[k].group !== labels[k - 1].group) {
      const h = document.createElement("h2");
      h.className = "group";
      h.textContent = labels[k].head.map(partText).join(" · ");
      kids.push(h);
    }
    kids.push(panels[i].el);
  });
  $("grid").replaceChildren(...kids);
  drawTable();
}

// ---- the header table ----

const TABLE_MAX = 200; // rows: a file can hold tens of thousands of keys
function drawTable() {
  $("tableBox").hidden = !shown.length;
  $("hdrScroll").setAttribute("aria-label", t("cmpTableScroll"));
  const rows = tableOf(shown), more = rows.length - TABLE_MAX;
  fillTable($("hdr"), shown, rows.slice(0, TABLE_MAX));
  $("hdrMore").textContent = more > 0 ? t("cmpTableMore", num(more)) : "";
}
// One column per panel, one row per key; a row whose values differ is marked as in the header table. `name`
// turns a row key into its text.
function fillTable(tb, panels, rows, name = (k) => k) {
  const cell = (tag, text) => Object.assign(document.createElement(tag), { textContent: text });
  const head = document.createElement("tr");
  head.append(cell("th", ""), ...panels.map((p) => Object.assign(cell("th", p.name), { scope: "col" })));
  tb.replaceChildren(head, ...rows.map((r) => {
    const tr = document.createElement("tr"), k = Object.assign(cell("th", name(r.key)), { scope: "row" });
    if (r.differs) {
      tr.className = "diff";
      k.append(" ", Object.assign(cell("span", "≠"), { ariaHidden: "true" }),
        Object.assign(cell("span", t("cmpDiffers")), { className: "vh" }));
    }
    tr.append(k, ...r.values.map((v) => cell("td", v)));
    return tr;
  }));
}
$("copy").onclick = async () => {
  try {
    await navigator.clipboard.writeText(tableTsv(tableOf(shown), shown.map((p) => p.name)));
    alertBox("copy", t("cmpCopied"), { ok: true });
  } catch (e) {
    alertBox("copy", t("cmpCopyFail"));
  }
};
$("sort").onchange = () => {
  try { localStorage.setItem(viewKey, $("sort").value); } catch (e) { /* not kept */ }
  refresh();
};

// ---- the Measures and Benchmark views: the same open images, as numbers (bench.js) ----

let mode = "images", drawTk = 0;
const TOLS = ["sqm", "temp", "lat", "alt"];
// The image database's index, asked for when the Gallery or a Benchmark view needs it; again only after a failure.
const INDEX = "https://birkanozer.github.io/openastrocam-images/index.json";
let index = { state: "", entries: [] }, asking = null;
async function needIndex() {
  if (!["ok", "closed"].includes(index.state)) index = await (asking ??= bench.loadIndex(INDEX).finally(() => { asking = null; }));
}
const tolNow = () => Object.fromEntries(TOLS.map((k) => [k, +$("tol-" + k).value]));
const NOTES = { 1: "cmpBenchNote1", 2: "cmpBenchNote2", 3: "cmpBenchNote3" };

function showMode() {
  for (const [m, id] of [["images", "imagesView"], ["meas", "measView"], ["bench", "benchView"]]) $(id).hidden = mode !== m;
  document.querySelectorAll("#viewSw button").forEach((b) => b.setAttribute("aria-pressed", String(b.dataset.mode === mode)));
  if (mode !== "images") drawView();
}
document.querySelectorAll("#viewSw button").forEach((b) => {
  b.onclick = () => { mode = b.dataset.mode; showMode(); if (mode === "images") refresh(); };
});

async function drawView() {
  const tk = ++drawTk, todo = fits().filter((p) => p.meas === undefined);
  $("measStatus").textContent = todo.length ? t("cmpMeasuring") : "";
  for (const p of todo) await measure(p);
  if (tk !== drawTk || mode === "images") return;
  $("measStatus").textContent = "";
  if (mode === "meas") return drawMeas();
  drawBench();
  await needIndex();
  if (tk === drawTk) drawBench();
}

function drawMeas() {
  const f = shown.filter((p) => p.kind === "fits");
  $("measScroll").hidden = !f.length;
  $("measStatus").textContent = f.length ? "" : t("cmpMeasNone");
  $("measScroll").setAttribute("aria-label", t("cmpMTable"));
  fillTable($("meas"), f, bench.measuresTable(f.map(recordOfPanel), t("cmpMUnder")), t);
}

// At most POOL_MAX shared records for one view, the nearest in sky, temperature and (views 1 and 2) place: a graph with more hangs a phone.
const POOL_MAX = 300;
const DIST = [["sqm", "sqm"], ["temp", "temp"], ["lat", "latBand"], ["alt", "altBand"]];
function nearest(me, pool, view, tol) {
  if (!me || pool.length <= POOL_MAX) return { pool, of: 0 };
  const T = view === 3 && me.meas?.faintMag == null ? { ...tol, scale: 0.25 } : tol; // as view3
  const off = (r) => DIST.slice(0, view === 3 ? 2 : 4).reduce((sum, [k, c]) => { // in tolerances; an unknown value counts as one
    const d = Math.abs(parseFloat(me.cond[c]) - parseFloat(r.cond[c]));
    return sum + (Number.isFinite(d) ? d / (tol[k] || 1) : 1);
  }, 0);
  const hits = pool.filter((r) => match(me, r, view, T).ok).map((r) => [off(r), r]);
  return { pool: hits.sort((a, b) => a[0] - b[0]).slice(0, POOL_MAX).map((x) => x[1]), of: hits.length > POOL_MAX ? hits.length : 0 };
}

let benchRaf = 0;
const benchSoon = () => { benchRaf ||= requestAnimationFrame(() => { benchRaf = 0; drawBench(); }); }; // a slider sends more events than frames
function drawBench() {
  const own = shown.filter((p) => p.kind === "fits" && !p.credit), view = +$("benchSel").value, tol = tolNow(); // an opened Gallery image is in the index already
  for (const k of TOLS) $("o-" + k).textContent = num(tol[k]);
  const names = own.map((p) => p.name), cur = Math.max(0, names.indexOf($("benchImg").value));
  if (names.join("\n") !== [...$("benchImg").options].map((o) => o.value).join("\n")) {
    $("benchImg").replaceChildren(...names.map((n) => new Option(n, n)));
  }
  $("benchImg").value = names[cur] ?? "";
  $("benchNote").textContent = t(NOTES[view]);
  const mine = own.map(recordOfPanel);
  if (cur) mine.unshift(...mine.splice(cur, 1)); // the chosen image first: the one the views look at
  if (mine.length) mine.push(...kept.map((k) => k.rec)); // kept records without a file: own matches, never the subject
  const lab = { title: t("cmpBenchTitle"), x: t("cmpBenchX"), y: t("cmpBenchY"), yMag: t("cmpMLimitMag"), yZen: t("cmpMLimitZen"), ...Object.fromEntries(["cmpMLimit", "cmpMFwhmArcsec", "cmpMSnr"].map((k) => [k, t(k)])) };
  const near = nearest(mine[0], index.entries.map((e) => e.record), view, tol);
  const v = [bench.view1, bench.view2, bench.view3][view - 1](mine, near.pool, tol, lab);
  $("benchGraph").innerHTML = v.svg; // built by bench.js: numbers and escaped text only
  $("benchCount").textContent = !mine.length ? t("cmpBenchNoImg") : v.empty ? "" : t("cmpBenchCount", v.count, v.own);
  $("poolNote").textContent = near.of ? t("cmpPoolCut", POOL_MAX, num(near.of)) : t("cmpGaState")[index.state] ?? "";
  $("benchEmpty").hidden = !mine.length || !v.empty;
  $("benchList").replaceChildren(...v.list.map((x) => {
    const li = document.createElement("li"), unk = x.unknown.map((k) => t("cmpUnk")[k]).join(", ");
    li.textContent = [x.own ? t("cmpBenchLabel", x.label || "-") : x.label || "-", unk].filter(Boolean).join(" · ");
    return li;
  }));
}
$("benchSel").onchange = $("benchImg").onchange = drawBench;
for (const k of TOLS) $("tol-" + k).oninput = benchSoon;

// ---- blink: the picked panels, one after the other, in one large view ----

const picked = () => shown.filter((p) => p.el.querySelector(".pick input").checked);
function showBlink() {
  const list = picked(), on = !$("blink").hidden;
  bk.cur = on && list.length ? list[bk.i % list.length] : null;
  $("bkPlay").textContent = t(bk.timer ? "cmpPause" : "cmpPlay");
  $("bkLabel").setAttribute("aria-live", bk.timer ? "off" : "polite"); // announce a manual step, not every blink
  $("bkPlay").disabled = list.length < 2;
  if (!bk.cur) return;
  $("bkLabel").textContent = [t("cmpBlinkOf", bk.i % list.length + 1, list.length), labelText(bk.cur)].join(" · ");
  bk.canvas.setAttribute("aria-label", bk.cur.name);
}
function stepBlink(d = 1) {
  const n = picked().length;
  if (n) bk.i = (bk.i + d + n) % n;
  showBlink();
  schedule();
}
function stopBlink() {
  clearInterval(bk.timer);
  bk.timer = 0;
}
function restartBlink() {
  stopBlink();
  bk.timer = setInterval(stepBlink, +$("bkSpeed").value);
  showBlink();
}
$("bkToggle").onclick = () => { $("blink").hidden = !$("blink").hidden; if ($("blink").hidden) stopBlink(); refresh(); };
$("bkPlay").onclick = () => { if (bk.timer) { stopBlink(); showBlink(); } else restartBlink(); };
$("bkSpeed").onchange = () => { if (bk.timer) restartBlink(); };

// The fit scale (output pixels per image pixel): the image fits the largest box with the reference image's aspect, so
// one zoom shows the same crop fraction of every image of that shape.
function fitScale(p, W, H) {
  const r = ref ?? panels[0] ?? p, fw = Math.min(W, (H * r.w) / r.h), fh = (fw * r.h) / r.w;
  return Math.min(fw / p.w, fh / p.h);
}

// ---- drawing: only the visible crop, at the screen's resolution, one request in flight per panel ----

let raf = 0;
function schedule() {
  if (!raf) raf = requestAnimationFrame(() => { raf = 0; panels.forEach(draw); drawBlink(); placeCross(); });
}

const draw = (p) => paint(p, p, p.canvas, () => draw(p));
const drawBlink = () => bk.cur && paint(bk, bk.cur, bk.canvas, drawBlink);
// Draw panel `p` into `canvas`; `slot` holds the in-flight flag (the panel itself, or the blink view).
async function paint(slot, p, canvas, again) {
  if (slot.busy) { slot.dirty = true; return; }
  const box = canvas.parentElement, dpr = devicePixelRatio || 1;
  const outW = Math.round(box.clientWidth * dpr), outH = Math.round(box.clientHeight * dpr);
  if (!outW || !outH) return;
  const scale = fitScale(p, outW, outH) * view.z; // device pixels per image pixel
  const crop = { x: view.cx * p.w - outW / scale / 2, y: view.cy * p.h - outH / scale / 2, w: outW / scale };
  slot.busy = true;
  slot.dirty = false;
  const r = await call({ op: "render", img: p.img, crop, outW, outH, stretch: stretchOf(p) });
  slot.busy = false;
  if (r.ok && panels.includes(p) && (slot !== bk || bk.cur === p)) {
    Object.assign(canvas, { width: outW, height: outH });
    canvas.getContext("2d").putImageData(r.rgba, 0, 0);
  }
  if (slot.dirty) again();
}

// ---- the shared view: wheel, drag, pinch, double tap, keys ----

// The panel behind a canvas; the blink canvas stands for the current picked panel (same size, its own canvas).
const panelOf = (el) => (el === bk.canvas ? bk.cur && { canvas: el, w: bk.cur.w, h: bk.cur.h, blink: true } : panels.find((p) => p.canvas === el));
// CSS pixels per whole image width and height in this panel at the current zoom.
function span(p) {
  const box = p.canvas.getBoundingClientRect(), f = fitScale(p, box.width, box.height) * view.z;
  return { box, sx: f * p.w, sy: f * p.h };
}
function clampView() {
  view.z = Math.min(ZMAX, Math.max(1, view.z));
  if (view.z === 1) Object.assign(view, { cx: 0.5, cy: 0.5 });
  view.cx = Math.min(1, Math.max(0, view.cx));
  view.cy = Math.min(1, Math.max(0, view.cy));
  $("app").classList.toggle("zoomed", view.z > 1); // at fit a vertical swipe scrolls the page
  schedule();
}
// Zoom by `k` keeping the image point under (x, y) (client pixels) in place.
function zoomAt(p, x, y, k) {
  const { box, sx, sy } = span(p), ox = x - box.left - box.width / 2, oy = y - box.top - box.height / 2;
  const z = Math.min(ZMAX, Math.max(1, view.z * k)), r = z / view.z;
  view.cx += (ox / sx) * (1 - 1 / r);
  view.cy += (oy / sy) * (1 - 1 / r);
  view.z = z;
  clampView();
}
function pan(p, dx, dy) {
  const { sx, sy } = span(p);
  view.cx -= dx / sx;
  view.cy -= dy / sy;
  clampView();
}
const fit = () => { view.z = 1; clampView(); };

const grid = $("app"), pts = new Map(); // one listener set for the grid and the blink view
let lastTap = 0, moved = false;
grid.addEventListener("wheel", (e) => {
  const p = panelOf(e.target);
  if (!p) return;
  e.preventDefault();
  zoomAt(p, e.clientX, e.clientY, Math.exp(-e.deltaY * (e.deltaMode ? 40 : 1) * 0.002));
}, { passive: false });
grid.addEventListener("pointerdown", (e) => {
  if (!panelOf(e.target)) return;
  e.target.setPointerCapture(e.pointerId);
  if (!pts.size) moved = false;
  pts.set(e.pointerId, { x: e.clientX, y: e.clientY, x0: e.clientX, y0: e.clientY });
});
grid.addEventListener("pointermove", (e) => {
  const a = pts.get(e.pointerId), p = panelOf(e.target);
  if (!a || !p) return;
  if (Math.hypot(e.clientX - a.x0, e.clientY - a.y0) > 8) moved = true;
  const other = [...pts.entries()].find(([id]) => id !== e.pointerId)?.[1];
  if (other) { // pinch: zoom by the change of the distance about the midpoint, pan by the midpoint's move
    const d0 = Math.hypot(a.x - other.x, a.y - other.y), d1 = Math.hypot(e.clientX - other.x, e.clientY - other.y);
    const mx = (e.clientX + other.x) / 2, my = (e.clientY + other.y) / 2;
    pan(p, (e.clientX - a.x) / 2, (e.clientY - a.y) / 2);
    if (d0 > 0) zoomAt(p, mx, my, d1 / d0);
  } else {
    pan(p, e.clientX - a.x, e.clientY - a.y);
  }
  a.x = e.clientX;
  a.y = e.clientY;
});
const up = (e) => {
  if (!pts.delete(e.pointerId) || pts.size || moved || e.type === "pointercancel") return;
  const p = panelOf(e.target);
  if (p) probe(e.clientX, e.clientY, p); // a tap probes (a mouse also hovers)
  if (p?.blink) return stepBlink();
  if (e.timeStamp - lastTap < 350) { fit(); lastTap = 0; } else lastTap = e.timeStamp;
};
grid.addEventListener("pointerup", up);
grid.addEventListener("pointercancel", up);
grid.addEventListener("keydown", (e) => {
  const p = panelOf(e.target), step = 0.1 / view.z;
  if (!p) return;
  if (p.blink && view.z === 1 && (e.key === "ArrowLeft" || e.key === "ArrowRight")) { // zoomed: the arrows pan
    e.preventDefault();
    return stepBlink(e.key === "ArrowLeft" ? -1 : 1);
  }
  const k = { "+": () => zoomAt(p, ...mid(p), 1.25), "=": () => zoomAt(p, ...mid(p), 1.25),
    "-": () => zoomAt(p, ...mid(p), 0.8), 0: fit,
    ArrowLeft: () => { view.cx -= step; clampView(); }, ArrowRight: () => { view.cx += step; clampView(); },
    ArrowUp: () => { view.cy -= step; clampView(); }, ArrowDown: () => { view.cy += step; clampView(); } }[e.key];
  if (!k) return;
  e.preventDefault();
  k();
});
const mid = (p) => { const b = p.canvas.getBoundingClientRect(); return [b.left + b.width / 2, b.top + b.height / 2]; };

grid.addEventListener("pointermove", (e) => {
  const p = e.pointerType === "mouse" && !pts.size && panelOf(e.target);
  if (p) probe(e.clientX, e.clientY, p);
});

// ---- the pixel probe: the same spot in every image, a crosshair on every panel ----

function probe(x, y, p) {
  const { box, sx, sy } = span(p);
  const rx = view.cx + (x - box.left - box.width / 2) / sx, ry = view.cy + (y - box.top - box.height / 2) / sy;
  if (rx < 0 || rx >= 1 || ry < 0 || ry >= 1) return;
  probeAt = { x: rx, y: ry };
  placeCross();
  sendProbe();
}
let probeBusy = false, probeDirty = false;
async function sendProbe() {
  if (probeBusy) { probeDirty = true; return; }
  probeBusy = true;
  probeDirty = false;
  const r = await call({ op: "probe", ...probeAt });
  probeBusy = false;
  if (r.ok) showProbe(r.per);
  if (probeDirty) sendProbe();
}
function showProbe(per) {
  const by = new Map(per.map((r) => [r.img, r])), f = (v) => (Number.isFinite(v) ? v.toLocaleString(lang, { maximumSignificantDigits: 7 }) : "-"); // a 16-bit value exact
  const lines = shown.filter((p) => by.has(p.img)).map((p) => {
    const r = by.get(p.img), v = r.value.length === 3 ? r.value.map((x, c) => "RGB"[c] + " " + f(x)).join(" ") : f(r.value[0]);
    return Object.assign(document.createElement("div"), { textContent: t("cmpProbe", p.name, v, f(r.bg), f(r.noise), t("cmpUnits")[r.unit]) });
  });
  $("probeOut").replaceChildren(...lines);
  $("probeOut").hidden = !lines.length;
}
function placeCross() {
  for (const [p, canvas] of [...panels.map((q) => [q, q.canvas]), [bk.cur, bk.canvas]]) {
    if (!p) continue;
    const W = canvas.clientWidth, H = canvas.clientHeight, f = fitScale(p, W, H) * view.z;
    const x = W / 2 + ((probeAt?.x ?? 0) - view.cx) * p.w * f, y = H / 2 + ((probeAt?.y ?? 0) - view.cy) * p.h * f;
    const c = canvas.parentElement.querySelector(".cross");
    c.hidden = !probeAt || x < 0 || x > W || y < 0 || y > H;
    c.style.left = x + "px";
    c.style.top = y + "px";
  }
}

new ResizeObserver(schedule).observe(grid);

// ---- Gallery: the image database's photos that match my rig (bench.js gallery) ----

const GA_PAGE = 30;
const gaOff = new Set(); // the filters turned off
let gaShown = GA_PAGE;

// Whose rig to match: my reference image, else my first one, else the calculator's telescope, else none (every photo).
function gaMine() {
  const p = [ref, ...shown].find((q) => q && !q.credit), rig = myRig();
  if (p) return { me: recordOfPanel(p), by: t("cmpGaBy", p.name) };
  if (!(rig.d > 0 && rig.fl > 0)) return { me: null, by: t("cmpGaNoRig") };
  const me = recordOf([], null, { aperture: rig.d, telFocal: rig.fl });
  me.rig.barlow = null; // not known
  return { me, by: t("cmpGaByCalc"), tests: true };
}
const posText = (r) => (r.eyepFl > 0 && r.camPos !== "finder" ? t("lblEyepiece", `${num(r.eyepFl)} mm`) : t("lblPos")[r.camPos] ?? "");
const lensText = (r) => t("cmpGaLens", num(r.camLens));
const telText = (r) => `${[r.aperture, r.telFocal].map((v) => (v > 0 ? +v.toPrecision(4) : "?")).join("/")} mm`; // no 1.300
const chipText = {
  lat: ({ cond: c }, tol) => t("cmpGaLat", degrees(c.latBand), num(tol.lat)),
  camera: ({ rig: r }) => [r.camera, r.camLens > 0 && `${lensText(r)} ±${(0.05).toLocaleString(lang, { style: "percent" })}`].filter(Boolean).join(" · ") || t("none"), // the lens: record.js's tolerance
  tel: ({ rig: r }) => telText(r),
  eye: ({ rig: r }) => posText(r) || String(r.camPos),
  barlow: ({ rig: r }) => t("lblBarlow", `x${num(r.barlow)}`),
  temp: ({ cond: c }, tol) => `${t("lblTemp", num(c.temp))} ±${num(tol.temp)}`,
  sqm: ({ cond: c }, tol) => `${t("lblSky", num(c.sqm))} ±${num(tol.sqm)}`,
};

function drawGallery() {
  const { me, by, tests } = gaMine(), tol = tolNow(), list = bench.gallery(me, index.entries, gaOff, tol, tests), ok = index.state === "ok";
  $("gaLic").hidden = !ok || !index.entries.length;
  $("gaBy").textContent = ok && index.entries.length ? by : "";
  const ids = ok && index.entries.length && me ? bench.chipsOf(me) : [];
  if ($("gaChips").childElementCount !== ids.length) $("gaChips").replaceChildren(...ids.map(() => Object.assign(document.createElement("button"), { type: "button" })));
  ids.forEach((id, i) => { // the same buttons again: the one pressed keeps the focus
    const b = $("gaChips").children[i];
    b.textContent = chipText[id](me, tol);
    b.setAttribute("aria-pressed", String(!gaOff.has(id)));
    b.onclick = () => {
      if (!gaOff.delete(id)) gaOff.add(id);
      gaShown = GA_PAGE;
      drawGallery();
    };
  });
  setText($("gaCount"), !ok ? t("cmpGaState")[index.state] ?? t("cmpGaLoading") : !index.entries.length ? t("cmpGaNone")
    : list.length ? t("cmpGaCount", list.length, index.entries.length) : t("cmpGaEmpty"));
  $("gaList").replaceChildren(...list.slice(0, gaShown).map(gaItem));
  $("gaMore").hidden = list.length <= gaShown;
}

// One photo of the index. Everything in it is untrusted: text only as textContent, the two URLs checked by bench.js.
function gaItem(e) {
  const { record: r } = e, el = (tag, text, props = {}) => Object.assign(document.createElement(tag), { textContent: text, ...props });
  const target = noField(r.label.replace(r.cond.date ?? "", "").trim()) || t("lblNoTarget"), { line } = e;
  const li = el("li", ""), box = el("div", ""), say = (text) => { $("gaMsg").textContent = text; };
  const img = el("img", "", { alt: "", loading: "lazy", decoding: "async", width: 112, height: 83 });
  img.src = e.jpg;
  const facts = [r.set.exp != null && `${num(r.set.exp)} s${r.set.gain != null ? ` x${num(r.set.gain)}` : ""}`, r.set.frames != null && t("lblFrames", num(r.set.frames)),
    r.cond.sqm != null && t("lblSky", num(r.cond.sqm)), r.cond.temp != null && t("lblTemp", num(r.cond.temp)), telText(r.rig), posText(r.rig), r.rig.camLens > 0 && lensText(r.rig),
    r.rig.barlow !== 1 && t("lblBarlow", `x${num(r.rig.barlow)}`), r.cond.date];
  const open = el("button", t("cmpGaOpen"), { type: "button", ariaLabel: `${t("cmpGaOpen")}: ${target} ${r.cond.date ?? ""}` });
  const copy = el("button", t("cmpGaCopy"), { type: "button", ariaLabel: `${t("cmpGaCopy")}: ${target} ${r.cond.date ?? ""}` });
  open.onclick = () => openShared(e, say);
  copy.onclick = async () => {
    try {
      await navigator.clipboard.writeText(line);
      alertBox("copy", t("cmpCopied"), { ok: true });
    } catch (err) {
      alertBox("copy", t("cmpGaCopyFail"));
    }
  };
  box.append(el("b", target), ...(r.benchver ? [` · ${t("cmpGaTest", r.benchver)}`] : []), el("p", facts.filter(Boolean).join(" · ")), el("p", line, { className: "dim" }), open, copy);
  li.append(img, box);
  return li;
}

let gaBusy = "", gaTk = 0; // the photo that loads; closing the Gallery drops it
$("gaDlg").onclose = () => { gaTk++; gaBusy = ""; };
async function openShared(e, say) {
  if (gaBusy) return say(t("cmpGaBusy", gaBusy)); // progress: the Gallery's own line
  clearAlert("ga");
  clearAlert("open");
  clearAlert("keep");
  if (panels.length >= MAX) return alertBox("ga", t("cmpCapCount", e.name, MAX));
  const tk = ++gaTk;
  gaBusy = e.name;
  say(t("cmpGaOpening"));
  let buf;
  try {
    buf = await bench.fetchFits(e);
  } catch (err) {
    if (tk !== gaTk) return;
    gaBusy = "";
    say("");
    return alertBox("ga", t("cmpGaFail"));
  }
  if (tk !== gaTk) return; // closed meanwhile
  const name = `${e.name}.fits`, file = store.keep() ? new File([buf], name) : null, n = panels.length;
  await addImage(name, buf, { credit: e.line, latBand: e.record.cond.latBand });
  $("gaDlg").close();
  const p = panels[n];
  if (!p) return; // load() said why
  mode = "images";
  refresh();
  p.el.scrollIntoView({ block: "center" });
  p.canvas.focus({ preventScroll: true });
  if (!file) return;
  p.fileId = await keepFile(file);
  await keepRecord(p);
}

$("gaOpen").onclick = async () => {
  gaShown = GA_PAGE;
  $("gaMsg").textContent = "";
  drawGallery();
  $("gaDlg").showModal();
  placeAlerts();
  await needIndex();
  drawGallery();
};
$("gaMore").onclick = () => {
  const n = gaShown;
  gaShown += GA_PAGE;
  drawGallery();
  $("gaList").children[n]?.querySelector("button").focus();
};
$("gaClose").onclick = () => $("gaDlg").close();

// ---- Share: a stack as the image database's three files (contrib.js), made here and sent by the user ----

const SHARE_OPEN = false; // contributions open. false: the sheet only checks a stack; no names, no consent, no files
const IMAGES = "https://github.com/birkanozer/openastrocam-images/";
let contrib = null; // contrib.js, loaded on the first Share: a copy that does not load must not break the page
let sh = null, shTimer = 0, shOpening = false; // sh: the open sheet { fits, start, frames, jpg, jpgName, jpgCode, band, object, objectBad, tried, urls, tk }

// What a checker error belongs to: a field of the form, or the file (with how to fix it on Iris).
const FIELDS = { jpg: "jpg", OBJECT: "target", typed: "target", latBand: "lat", credit: "credit", github: "login", consent: "consent", note: "note" };
const SIGN = ["credit", "github", "consent", "note"]; // asked only while contributions are open
const OPTICS = ["TELFOCAL", "APTDIA", "EYEPFL", "BARLOW", "CAMLENS", "CAMPOS", "FOCALLEN", "XPIXSZ", "PIXSCALE"];
const FIX = { "DATE-OBS": "date", BITPIX: "stack", IMAGETYP: "stack", STACKCNT: "stack", json: "page", name: "page", files: "page",
  format: "page", cla: "page", licence: "page", ...Object.fromEntries(OPTICS.map((k) => [k, "optics"])) };
const fixOf = (key, code) => (code === "old" ? "old" : FIX[key] ?? (key.startsWith("SKY") && code === "range" ? "sky" : "file"));
const NAMES = { TELFOCAL: "cmpRigTel", APTDIA: "cmpRigAper", EYEPFL: "cmpRigEye", BARLOW: "cmpRigBarlow", CAMLENS: "cmpRigLens",
  CAMPOS: "cmpRigPos", INSTRUME: "cmpRigCam", OBJECT: "cmpClass", XPIXSZ: "cmpRigScale", PIXSCALE: "cmpRigScale" };
const nameOfKey = (k) => (NAMES[k] ? t(NAMES[k]) : t("cmpShVal")[k] ?? null); // null: a card with no name here
const WHOLE = ["SIMPLE", "BITPIX", "NAXIS", "NAXIS1", "NAXIS2", "IMAGETYP"]; // the kind of file, no single value
// The rows of "all values": every card a contribution must have that has a name, the sky, the latitude and the JPEG.
const values = () => [...contrib.RULES.filter((r) => r.where === "card" && r.need === "always" && nameOfKey(r.key)).map((r) => r.key),
  "SKYMAG", "latBand", "jpg"];
const setText = (el, text) => { if (el.textContent !== text) el.textContent = text; }; // a live region speaks only on a change

// The file as it is on disk: the open one, else the kept copy.
async function fileOf(p) {
  const f = p.file ?? (db && p.fileId ? (await store.getFile(db, p.fileId))?.blob : null);
  if (!f) throw new Error("gone");
  return f.arrayBuffer();
}
// A stack's FITS and its JPEG have the same start (to the second, "" without one) and frame count.
const startOf = (rows) => {
  const v = (k) => rows.find((r) => r.key === k)?.value;
  return { start: String(v("DATE-OBS") ?? v("DateTimeOriginal") ?? "").replace(/\D/g, "").slice(0, 14), frames: v("STACKCNT") };
};
// Takes a JPEG for the open stack: refused ("other") when its start or frame count is another one's.
function takeJpeg(s, name, buf) {
  const { start, frames } = startOf(parseJpegExif(buf).fields), differ = (a, b) => a && b && a !== b;
  Object.assign(s, { jpg: buf, jpgName: name, jpgCode: differ(start, s.start) || differ(frames, s.frames) ? "other" : start && s.start ? "" : "unknown" });
}

async function openShare(p) {
  if (shOpening || sh) return;
  shOpening = true;
  clearAlert("share");
  try {
    contrib ??= await import("./contrib.js");
    const s = { ...startOf(p.cards), fits: await fileOf(p), jpg: null, jpgName: "", jpgCode: "", band: null, object: undefined, objectBad: false, tried: !SHARE_OPEN, urls: [], tk: 0 };
    const jpeg = s.start && panels.find((q) => q.kind === "jpeg" && startOf(q.fields).start === s.start && startOf(q.fields).frames === s.frames);
    try { if (jpeg) takeJpeg(s, jpeg.name, await fileOf(jpeg)); } catch (e) { /* the sheet asks for it */ }
    try {
      s.band = contrib.latFrom(s.fits);
      const { cards, errors } = contrib.exportFits(s.fits);
      s.object = cards.find((c) => c.key === "OBJECT")?.value;
      s.objectBad = errors.some((x) => x.key === "OBJECT");
    } catch (e) { /* drawShare names it */ }
    sh = s;
    resetShare();
    await drawShare();
    $("shDlg").showModal();
    placeAlerts();
    $("shBody").scrollTop = 0;
  } catch (e) {
    sh = null;
    alertBox("share", t(e.message === "gone" ? "cmpShGone" : "cmpShFail", p.name));
  } finally {
    shOpening = false;
  }
}
function resetShare() {
  for (const id of ["target", "note"]) $("sh-" + id).value = "";
  $("sh-jpg").value = "";
  $("sh-target-n").textContent = t(sh.objectBad ? "cmpShTargetBad" : "cmpShTargetNote");
  $("sh-consent").checked = $("shNoteBox").open = $("shAll").open = false;
  if (store.keep()) for (const k of ["credit", "login"]) try { $("sh-" + k).value ||= localStorage.getItem("oac-contrib-" + k) ?? ""; } catch (e) { /* blocked */ }
  const bands = Array.from({ length: 37 }, (_, i) => 90 - 5 * i);
  $("sh-lat").replaceChildren(new Option(t("cmpShPick"), ""), ...bands.map((b) => new Option(degrees(b), b)));
  $("shConsentText").textContent = t("cmpShConsent", contrib.CLA_VERSION);
  $("shClosed").hidden = SHARE_OPEN;
  $("shSign").hidden = $("shNames").hidden = !SHARE_OPEN;
  $("shSteps").replaceChildren(...t("cmpShSteps").map((text, i) => {
    const li = document.createElement("li");
    li.append(i ? text : Object.assign(document.createElement("a"), { href: IMAGES + "upload/main/images", target: "_blank", rel: "noopener noreferrer", textContent: text }));
    return li;
  }));
  shareEdited();
}
const degrees = (b) => `${b > 0 ? "+" : ""}${b}°`;

// The three files from the form as it is, through the image repo's own checker. errs: key -> code, the first of a key.
// While contributions are closed the check runs under a stand-in name and without consent, and no file leaves this function.
async function buildShare() {
  const v = (k) => $("sh-" + k).value.trim(), typed = { target: v("target") || (sh.object ? undefined : "FIELD") };
  const band = sh.band ?? (v("lat") === "" ? null : +v("lat")), jpgCode = sh.jpgCode;
  const who = SHARE_OPEN ? { github: v("login"), credit: v("credit"), consent: $("sh-consent").checked, note: v("note") }
    : { github: "check", credit: "check", consent: false };
  let fits, cards, left, jpg = new ArrayBuffer(0); // left: the values the export left out
  try {
    ({ buf: fits, cards, errors: left } = contrib.exportFits(sh.fits, { typed }));
  } catch (e) {
    return { cards: [], band, errs: new Map([[e.code === "bitpix" ? "BITPIX" : "SIMPLE", e.code]]) };
  }
  try { if (sh.jpg) jpg = contrib.stripJpeg(sh.jpg); } catch (e) { /* the checker says so */ }
  const json = await contrib.manifestOf({ ...who, latBand: band, typed, fits, jpg });
  const name = contrib.nameOf(cards, who.github, await contrib.sha256(fits)), errs = new Map();
  const { errors } = await contrib.checkContribution({ fits, jpg, json, name }, { author: who.github });
  for (const e of [...left, ...errors]) if (!errs.has(e.key) && (SHARE_OPEN || !SIGN.includes(e.key))) errs.set(e.key, e.code);
  if (jpgCode === "other") errs.set("jpg", "other");
  return SHARE_OPEN ? { cards, band, errs, name, files: { fits, jpg, json } } : { cards, band, errs };
}

function shareValue(k, cards, band) {
  const v = cards.find((c) => c.key === k)?.value;
  if (k === "latBand") return band === null ? "" : degrees(band);
  if (k === "jpg") return sh.jpgName;
  if (k === "SKYMAG") return v === undefined ? t("cmpShNoSqm") : num(v);
  if (k === "CAMPOS") return t("lblPos")[v] ?? "";
  if (k === "OACTEMP") return v === "notemp" ? t("lblNoTemp") : String(v ?? "").slice(1);
  if ((k === "EYEPFL" || k === "CAMLENS") && v === 0) return t("none");
  return typeof v === "number" ? num(v) : String(v ?? "");
}
// The text under a field for its error.
function fieldText(field, code) {
  const T = t("cmpShErr");
  if (field === "jpg") return code === "other" ? T.jpgOther : sh.jpg ? T.jpg : T.noJpg;
  if (field === "note") return code === "format" ? T.chars : T.note;
  if (code === "site" || code === "time") return T.leak;
  return field === "credit" && $("sh-credit").value.trim() ? T.chars : T[field];
}

// Checks the form and shows what is missing. Returns buildShare's result, or null when a newer one runs.
async function drawShare() {
  const s = sh, tk = ++s.tk, r = await buildShare();
  if (s !== sh || tk !== s.tk) return null;
  const fixes = new Map(), fields = new Map(), why = t("cmpShWhy"); // fix -> its lines; field -> code
  for (const [k, code] of r.errs) {
    if (FIELDS[k]) { fields.set(FIELDS[k], code); continue; }
    const fix = fixOf(k, code), name = nameOfKey(k);
    const text = name ? `${name}: ${why[code] ?? why.bad}${code === "range" ? ` (${shareValue(k, r.cards, r.band)})` : ""}` : WHOLE.includes(k) ? `${t("cmpShVal").fits}: ${why.bad}` : `${t("cmpShVal").fits} (${k}): ${why[code] ?? why.bad}`;
    fixes.set(fix, (fixes.get(fix) ?? new Set()).add(text));
  }
  $("shBad").hidden = !fixes.size;
  $("shForm").hidden = fixes.size > 0; // nothing typed here can repair the file
  $("shFoot").hidden = fixes.size > 0 || !SHARE_OPEN;
  $("shFix").replaceChildren(...[...fixes].map(([fix, lines]) => {
    const li = document.createElement("li");
    li.append(Object.assign(document.createElement("b"), { textContent: [...lines].join(" · ") }), document.createElement("br"),
      t("cmpShFix")[fix].replace("{0}", contrib.MIN_IRIS));
    return li;
  }));
  const all = values(), good = all.filter((k) => !r.errs.has(k)).length;
  setText($("shCount"), !r.cards.length ? "" : t("cmpShCount", good, all.length) + (!SHARE_OPEN && !r.errs.size ? ". " + t("cmpShReady") : ""));
  $("shAll").hidden = !r.cards.length;
  $("shVals").replaceChildren(...all.map((k) => {
    const tr = document.createElement("tr"), th = document.createElement("th"), td = document.createElement("td");
    th.scope = "row";
    th.textContent = nameOfKey(k);
    td.textContent = shareValue(k, r.cards, r.band) || why.missing;
    tr.append(th, td);
    return tr;
  }));
  setText($("shJpgIs"), s.jpg && !fields.has("jpg") ? t(s.jpgCode === "unknown" ? "cmpShJpgUnknown" : "cmpShJpgIs", s.jpgName) : "");
  const ask = { jpg: !s.jpg || fields.has("jpg") || $("sh-jpg").value, target: !s.object || s.object === "FIELD", lat: s.band === null };
  for (const k of new Set(Object.values(FIELDS))) {
    const el = $("sh-" + k), show = fields.has(k) && (s.tried || (k === "jpg" && s.jpg) || (k === "target" && el.value));
    if (k in ask) el.closest("div").hidden = !ask[k];
    el.setAttribute("aria-invalid", String(!!show));
    setText($(`sh-${k}-e`), show ? fieldText(k, fields.get(k)) : "");
  }
  return r;
}
const redrawShare = () => drawShare().catch(() => setText($("shCount"), t("cmpShFail"))); // out of memory, or no WebCrypto

// An edit: files made before no longer match the form.
function shareEdited() {
  $("shDone").hidden = true;
  $("shMsg").textContent = "";
  sh.urls.splice(0).forEach((u) => URL.revokeObjectURL(u));
}
$("shForm").oninput = () => {
  shareEdited();
  clearTimeout(shTimer);
  shTimer = setTimeout(() => sh && redrawShare(), 300);
};
$("sh-jpg").onchange = async (e) => {
  const s = sh, f = e.target.files[0];
  if (!f) return;
  let buf = new ArrayBuffer(0); // unreadable, or no stack JPEG at this size: the checker refuses it
  try { if (f.size < 2 * contrib.MAX.jpg) buf = await f.arrayBuffer(); } catch (err) { /* empty */ }
  if (s !== sh) return;
  takeJpeg(s, f.name, buf);
  shareEdited();
  redrawShare();
};
const endShare = () => {
  if (!sh || $("shDlg").open) return;
  clearTimeout(shTimer);
  shareEdited();
  clearAlert("share");
  sh = null;
};
$("shClose").onclick = () => { $("shDlg").close(); endShare(); }; // the close event comes later: a quick next tap must work
$("shDlg").onclose = endShare;
$("shGet").onclick = async () => {
  const s = sh;
  s.tried = true;
  shareEdited();
  clearTimeout(shTimer);
  clearAlert("share");
  $("shGet").disabled = $("shForm").inert = true; // the files are the form as it is now
  setText($("shMsg"), t("cmpShMaking"));
  let r = null;
  try {
    while (!r && s === sh) r = await drawShare(); // null: a JPEG came in meanwhile
  } catch (e) {
    if (s === sh) { setText($("shMsg"), ""); alertBox("share", t("cmpShFail")); }
  } finally {
    $("shGet").disabled = $("shForm").inert = false;
  }
  if (!r) return;
  if (r.errs.size) {
    setText($("shMsg"), "");
    alertBox("share", t("cmpShCheck"));
    if (r.errs.has("note")) $("shNoteBox").open = true;
    const bad = $("shForm").querySelector("[aria-invalid=true]");
    bad?.focus();
    return bad?.scrollIntoView({ block: "center" }); // clear of the box at the top
  }
  if (store.keep()) for (const k of ["credit", "login"]) try { localStorage.setItem("oac-contrib-" + k, $("sh-" + k).value.trim()); } catch (e) { /* not kept */ }
  const links = Object.entries(r.files).map(([ext, buf]) => {
    const url = URL.createObjectURL(new Blob([buf], { type: { fits: "application/octet-stream", jpg: "image/jpeg", json: "application/json" }[ext] }));
    s.urls.push(url);
    return Object.assign(document.createElement("a"), { href: url, download: `${r.name}.${ext}`, textContent: `${r.name}.${ext}` });
  });
  $("shFiles").replaceChildren(...links.map((a) => { const li = document.createElement("li"); li.append(a); return li; }));
  setText($("shMsg"), "");
  alertBox("share", t("cmpShMade"), { ok: true });
  $("shDone").hidden = false;
  $("shDone").scrollIntoView({ block: "start" });
  for (const a of links) { // one by one: Safari drops downloads started at once
    if (!s.urls.includes(a.href)) return; // closed or edited meanwhile
    a.click();
    await new Promise((res) => setTimeout(res, 600));
  }
};

// ---- inputs ----

$("files").onchange = (e) => { openFiles([...e.target.files]); e.target.value = ""; };
$("folder").onchange = (e) => { openFiles([...e.target.files], true); e.target.value = ""; };
$("linked").onchange = refresh;
const iOS = /iP(hone|ad|od)/.test(navigator.userAgent)
  || (navigator.platform === "MacIntel" && navigator.maxTouchPoints > 1);
$("folderBox").hidden = !("webkitdirectory" in HTMLInputElement.prototype) || iOS;
document.addEventListener("dragover", (e) => e.preventDefault());
document.addEventListener("drop", (e) => {
  e.preventDefault();
  openFiles([...e.dataTransfer.files]);
});

init(refresh).then(refresh).then(startKeep);
ready.then((ok) => {
  $("unsupported").hidden = ok;
  $("app").hidden = !ok;
});
if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {}); // the offline copy of the site
