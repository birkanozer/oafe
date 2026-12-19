// The compare page (compare.html): opens FITS and JPEG files into a grid of panels that share one zoom and centre
// (relative to each image's size) and, for FITS of the same unit class, one stretch taken from the reference image.
// The images live in compare.worker.js; this file only asks it for the visible crop of each panel.
import { init, t, lang } from "./text.js";
import { labelOf, sortOrder, tableOf, tableTsv } from "./labels.js";
import * as store from "./store.js";
import { recordOf, targetClass } from "./record.js";
import { stored as myRig } from "./rig.js";
import * as bench from "./bench.js";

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
  say(t("cmpDead"));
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
const say = (text) => {
  const p = document.createElement("p");
  p.textContent = text;
  $("msg").appendChild(p);
};
const fits = () => panels.filter((p) => p.kind === "fits");
const linkedTo = (p) => ($("linked").checked && ref && p.kind === "fits" && p.cls === ref.cls ? ref : p);
const viewKey = "oafe-cmp-sort"; // the only thing kept: the sort choice
try { $("sort").value = localStorage.getItem(viewKey) || "group"; } catch (e) { /* blocked */ }
if (!$("sort").value) $("sort").value = "group";
const stretchOf = (p) => { const o = linkedTo(p); return o.s || o.auto; };

// ---- loading ----

let queue = ready;
// The one entry point for a file's bytes (the inputs here; m26's gallery later). Adds run one at a time so the caps
// count every image before the next one.
export function addImage(name, buf) {
  const job = queue.then(async (ok) => {
    if (ok) await load(name, buf);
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

async function load(name, buf) {
  if (panels.length >= MAX) return say(t("cmpCapCount", name, MAX));
  const left = CAP.total - panels.reduce((a, p) => a + p.cost, 0);
  const budget = Math.min(CAP.image, left);
  const r = await call({ op: "add", name, buf, maxPixels: budget, maxCost: budget }, [buf]);
  if (!r.ok) {
    if (r.error !== "toobig") return say(t("cmpBad", name, t("cmpErrs")[r.error] ?? r.error));
    return refuse(name, left);
  }
  const p = { ...r, name, s: null, el: $("panelT").content.firstElementChild.cloneNode(true) };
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
  $("msg").textContent = "";
  if (dead) return say(t("cmpDead"));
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
    say(t("cmpKeepFull", f.name));
  }
  drawStored();
  return id;
}

// ---- the measurement record of each image (record.js): kept with the switch on, rebuilt when the rig form, the
// target class or the latitude change ----

// the rig form's keys (input class r-<key>); camPos and camera are text
const TYPED = ["aperture", "telFocal", "eyepFl", "barlow", "camPos", "camLens", "camera", "scale"], TEXT = ["camPos", "camera"];
const hasCard = (p, k) => (p.cards ?? p.fields).some((c) => c.key.toUpperCase() === k);
const recordOfPanel = (p) => recordOf(p.cards ?? p.fields, p.meas ?? null, { ...p.typed, lat: $("lat").value, cls: p.cls }, p.kind);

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
// and camera lens from the calculator's stored rig, the pixel scale from the file, the OV5640 for a Link file without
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
  const link = String(card("SWCREATE") ?? card("Software") ?? "").startsWith("OAFE Link");
  const pre = { aperture: card("APTDIA") ?? rig.d, telFocal: rig.fl, camLens: rig.camFl, scale: card("PIXSCALE"),
    camera: card("INSTRUME") ?? (link ? "OAFE OV5640" : undefined) };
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
  try { store.keep() ? localStorage.setItem("oafe-cmp-lat", $("lat").value) : localStorage.removeItem("oafe-cmp-lat"); } catch (e) { /* not kept */ }
  panels.forEach(rekeep);
  if (mode === "bench") drawBench();
};
const forgetLat = () => { try { localStorage.removeItem("oafe-cmp-lat"); } catch (e) { /* blocked */ } };
try { if (store.keep()) $("lat").value = localStorage.getItem("oafe-cmp-lat") ?? ""; } catch (e) { /* blocked */ }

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
}

// Keep in the dialog: the kept files open again as if opened now (through the Worker, the same caps) with their class
// and typed rig values, and the kept records without a file join the Benchmark as this device's own. Once a visit.
let kept = []; // [{ id, rec }]: kept records without a file
async function reopenKept() {
  const recs = await store.records(db);
  kept = recs.filter((x) => !x.file).map((x) => ({ id: x.id, rec: x.rec }));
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
    await addImage(f.name, buf);
    if (panels.length === n) continue;
    const p = panels[n], own = recs.filter((x) => x.file === id).at(-1); // the last, as store.list shows
    Object.assign(p, { fileId: id, recId: own?.id });
    if (own) setupRecord(p, own.rec);
  }
  refresh();
}
$("keptKeep").onclick = () => { $("keptDlg").close(); reopenKept(); };
$("keptDel").onclick = async () => {
  await store.clear(db);
  forgetLat();
  $("lat").value = "";
  $("keptDlg").close();
  drawStored();
};
$("storedAll").onclick = async () => {
  await store.clear(db);
  forgetLat();
  kept = [];
  panels.forEach((p) => { p.fileId = p.recId = 0; });
  drawStored();
  if (mode === "bench") drawBench();
};
$("keep").onchange = async () => {
  $("keepNote").textContent = "";
  if (!$("keep").checked) {
    forgetLat();
    return store.setKeep(false);
  }
  db ||= await store.open();
  if (!db) { // private mode or storage blocked
    $("keep").checked = false;
    $("keepNote").textContent = t("cmpKeepNo");
    return;
  }
  store.setKeep(true);
  await store.askPersist();
  try { if ($("lat").value) localStorage.setItem("oafe-cmp-lat", $("lat").value); } catch (e) { /* not kept */ }
  // the open images: their files while the page still has them, and their records
  for (const p of panels) {
    if (!p.fileId && p.file) p.fileId = await keepFile(p.file);
    await keepRecord(p);
  }
  if (panels.some((p) => !p.fileId)) $("keepNote").textContent = t("cmpKeepLate");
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
// The label line: target, exposure x gain, frames, optics, temperature, sky, Link version, file, then size and state.
function labelText(p) {
  const parts = labelOf(p).parts.map(partText);
  parts.push(t("cmpSize", p.w, p.h));
  if (p.kind === "jpeg") parts.push(t("cmpAsStored"));
  if (p === ref && $("linked").checked && fits().length > 1) parts.push(t("cmpIsRef"));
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

function drawTable() {
  $("tableBox").hidden = !shown.length;
  $("hdrScroll").setAttribute("aria-label", t("cmpTableScroll"));
  fillTable($("hdr"), shown, tableOf(shown));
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
    $("copyNote").textContent = t("cmpCopied");
  } catch (e) {
    $("copyNote").textContent = t("cmpCopyFail");
  }
};
$("sort").onchange = () => {
  try { localStorage.setItem(viewKey, $("sort").value); } catch (e) { /* not kept */ }
  refresh();
};

// ---- the Measures and Benchmark views: the same open images, as numbers (bench.js) ----

let mode = "images", pool = null, drawTk = 0; // pool: the repository's records (pages/bench/index.json), read once
const INDEX = "bench/index.json";
const TOLS = ["sqm", "temp", "lat", "alt"];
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
  pool ??= await bench.loadIndex(INDEX);
  if (tk === drawTk) drawBench();
}

function drawMeas() {
  const f = shown.filter((p) => p.kind === "fits");
  $("measScroll").hidden = !f.length;
  $("measStatus").textContent = f.length ? "" : t("cmpMeasNone");
  $("measScroll").setAttribute("aria-label", t("cmpMTable"));
  fillTable($("meas"), f, bench.measuresTable(f.map(recordOfPanel), t("cmpMUnder")), t);
}

function drawBench() {
  const own = shown.filter((p) => p.kind === "fits"), view = +$("benchSel").value;
  const tol = Object.fromEntries(TOLS.map((k) => [k, +$("tol-" + k).value]));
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
  const lab = { title: t("cmpBenchTitle"), x: t("cmpBenchX"), y: t("cmpBenchY"), yMag: t("cmpMLimitMag"), ...Object.fromEntries(["cmpMLimit", "cmpMFwhmArcsec", "cmpMSnr"].map((k) => [k, t(k)])) };
  const v = [bench.view1, bench.view2, bench.view3][view - 1](mine, pool ?? [], tol, lab);
  $("benchGraph").innerHTML = v.svg; // built by bench.js: numbers and escaped text only
  $("benchCount").textContent = !mine.length ? t("cmpBenchNoImg") : v.empty ? "" : t("cmpBenchCount", v.count, v.own);
  $("benchEmpty").hidden = !mine.length || !v.empty;
  $("benchList").replaceChildren(...v.list.map((x) => {
    const li = document.createElement("li"), unk = x.unknown.map((k) => t("cmpUnk")[k]).join(", ");
    li.textContent = [x.own ? t("cmpBenchLabel", x.label || "-") : x.label || "-", unk].filter(Boolean).join(" · ");
    return li;
  }));
}
$("benchSel").onchange = $("benchImg").onchange = drawBench;
for (const k of TOLS) $("tol-" + k).oninput = drawBench;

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
