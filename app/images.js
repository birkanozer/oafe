// Images: what the camera saved on the Link's SD card, by night (GET /api/images, paged: three nights a page, newest
// first, five items a group, six master darks a page): sessions (a night's STACKED JPEG and its RAWS folder as one item:
// Stack JPEG, Stack FITS, session.txt, Frames, Delete), shots and dark runs; master darks one line each. Nothing loads by itself: no thumbnails, a picture only when tapped
// (JPEG as is, FITS drawn on a canvas, full size), downloads at full size (GET /api/cam/file, always a download),
// deletes after a confirm (POST /api/files). The Link does one card job at a time (one more may wait). Settings › SD card
// keeps a plain browser of the BACKUP and FIRMWARE folders with the same rows.
import { t, errText, getLang } from "./text.js";
import { $, S, on, el, ask, sleep, runFile } from "./ui.js";
import { commonName } from "./catalog.js";

const ROOTS = ["OAFE/BACKUP", "OAFE/FIRMWARE"]; // the SD card browser; images are the Images page's
const fileUrl = (path) => "/api/cam/file?path=" + encodeURIComponent(path);

// A request that may wait behind a download on the Link: 60 s, not the usual 8 s. -> {status, j} (status 0: no reply)
async function call(url, opts) {
  try {
    const r = await fetch(url, { cache: "no-store", ...opts, signal: AbortSignal.timeout ? AbortSignal.timeout(60000) : undefined });
    return { status: r.status, j: await r.json().catch(() => ({})) };
  } catch (e) {
    return { status: 0, j: { error: "network" } };
  }
}
const fail = (r) => t("fail", errText(r.j.error ?? r.status));

const size = (b) => b >= 1e6 ? (b / 1e6).toFixed(1) + " MB" : b >= 1e3 ? Math.round(b / 1e3) + " kB" : b + " B";
const fmtDate = (d) => d.toLocaleString(getLang(), { dateStyle: "short", timeStyle: "short" });
// A name's "20261205-213000" (UTC) as the local time of day; "" when it has none (NODATE, not ours).
const hhmm = (d) => !d ? "" : new Date(Date.UTC(+d.slice(0, 4), +d.slice(4, 6) - 1, +d.slice(6, 8), +d.slice(9, 11), +d.slice(11, 13), +d.slice(13, 15)))
  .toLocaleTimeString(getLang(), { hour: "2-digit", minute: "2-digit" });
const viewable = (name) => /\.(jpg|fits)$/i.test(name);

// ---- Preview (overlay): a JPEG in an <img>, a FITS frame or stack drawn on a canvas, both at full size ----
// Close (or STOP) ends the transfer too, so the Link's worker is free again: the <img> loses its src, a FITS fetch is
// aborted.
let view = 0, abort = null;
function closeView() {
  $("fsView").hidden = true;
  $("fsImg").removeAttribute("src");
  if (abort) abort.abort();
  abort = null;
  $("fsCanvas").hidden = true;
  $("fsCanvas").width = $("fsCanvas").height = 0; // frees the ~20 MB bitmap of a full-size frame
  view++;
}
async function openView(path) {
  const name = path.split("/").pop(), my = ++view;
  $("fsViewName").textContent = name;
  $("fsViewDl").href = fileUrl(path);
  $("fsViewDl").download = name;
  $("fsViewMsg").textContent = t("fsLoading");
  $("fsCanvas").hidden = true;
  $("fsImg").removeAttribute("src");
  $("fsView").hidden = false;
  if (/\.jpg$/i.test(name)) {
    $("fsImg").onload = () => { $("fsViewMsg").textContent = ""; };
    $("fsImg").onerror = () => { if (my === view) $("fsViewMsg").textContent = t("fsNoView"); };
    $("fsImg").src = fileUrl(path) + "&t=" + Date.now();
    return;
  }
  try {
    abort = new AbortController();
    const r = await fetch(fileUrl(path), { cache: "no-store", signal: abort.signal });
    if (my !== view) return;
    if (!r.ok) throw new Error(errText((await r.json().catch(() => ({}))).error ?? r.status));
    const buf = await r.arrayBuffer();
    if (my !== view) return;
    drawFits(buf, $("fsCanvas"));
    $("fsCanvas").hidden = false;
    $("fsViewMsg").textContent = "";
  } catch (e) {
    if (my === view) $("fsViewMsg").textContent = t("fsNoView") + (e && e.message ? " (" + e.message + ")" : "");
  }
}
$("fsViewClose").onclick = closeView;
on("stop", closeView);

// FITS (BITPIX 16 with BZERO, or -32) -> the canvas, stretched from the 5 % to the 99.9 % level (the sky background dark), square root, in
// the night theme's red. RAW frames are the sensor's colour mosaic, so they show a fine checker: that is the data.
function drawFits(buf, cv) {
  const bytes = new Uint8Array(buf), card = {};
  let off = 0;
  for (; off + 2880 <= bytes.length; off += 2880) {
    let end = false;
    for (let i = 0; i < 36; i++) {
      const line = String.fromCharCode(...bytes.subarray(off + i * 80, off + i * 80 + 80));
      const key = line.slice(0, 8).trim();
      if (key === "END") { end = true; break; }
      if (line[8] === "=") card[key] = parseFloat(line.slice(10, 30));
    }
    if (end) { off += 2880; break; }
  }
  const w = card.NAXIS1, h = card.NAXIS2, bp = card.BITPIX, z = card.BZERO || 0, sc = card.BSCALE || 1;
  if (!(w > 0 && h > 0) || (bp !== 16 && bp !== -32) || off + w * h * Math.abs(bp) / 8 > bytes.length) throw new Error("FITS");
  const dv = new DataView(buf, off), n = w * h;
  const at = bp === 16 ? (i) => dv.getInt16(i * 2) * sc + z : (i) => dv.getFloat32(i * 4);
  const sample = [];
  for (let i = 0; i < n; i += 97) { const v = at(i); if (isFinite(v)) sample.push(v); }
  sample.sort((a, b) => a - b);
  const lo = sample[Math.floor(sample.length * 0.05)] ?? 0, hi = sample[Math.floor(sample.length * 0.999)] ?? 1;
  const k = 1 / Math.max(hi - lo, 1e-9);
  cv.width = w;
  cv.height = h;
  const ctx = cv.getContext("2d"), img = ctx.createImageData(w, h), px = img.data;
  for (let i = 0; i < n; i++) {
    const v = Math.min(Math.max((at(i) - lo) * k, 0), 1);
    px[i * 4] = Math.sqrt(v) * 255;
    px[i * 4 + 3] = 255;
  }
  ctx.putImageData(img, 0, 0);
}

// ---- One file list (the browser, a session's frames): rows with View, Download and Delete ----
function fileRow(dir, e, { onDir, canDelete, onDeleted, msg }) {
  const path = dir + "/" + e.name;
  const meta = e.dir ? "" : size(e.size) + (e.time ? " · " + fmtDate(new Date(e.time * 1000)) : "");
  const left = el("div", { class: "name" }, e.name + (e.dir ? "/" : ""), meta ? el("span", { class: "meta" }, meta) : null);
  const acts = el("div", { class: "acts" });
  if (e.dir) acts.append(el("button", { type: "button", onclick: () => onDir(path) }, t("fsOpen")));
  else {
    if (viewable(e.name)) acts.append(el("button", { type: "button", onclick: () => openView(path) }, t("fsView")));
    acts.append(el("a", { class: "hbtn", href: fileUrl(path), download: e.name }, t("fsDownload")));
  }
  if (canDelete && !e.dir) // the SD card's BACKUP and FIRMWARE files
    acts.append(btn(t("fsDelete"), () => del(path, t("fsDelFile", e.name), msg, onDeleted, () => S.page === "settings"), "danger"));
  return el("li", { class: "frow" }, left, acts);
}

// A paged list of folder `dir` into `ul`; `more` loads the next page. Returns the reload function.
function pager(ul, more, msg, opts) {
  let dir = "", last = "", seq = 0;
  async function page(first) {
    const my = ++seq;
    if (first) { last = ""; ul.textContent = ""; more.hidden = true; }
    msg.textContent = t("fsLoading");
    const r = await call("/api/files?dir=" + encodeURIComponent(dir) + "&n=20" + (last ? "&after=" + encodeURIComponent(last) : ""));
    if (my !== seq) return;
    if (r.status !== 200) return void (msg.textContent = fail(r));
    const es = r.j.entries || [];
    ul.append(...es.map((e) => fileRow(dir, e, { ...opts, msg, onDeleted: () => page(true) })));
    if (es.length) last = es[es.length - 1].name;
    more.hidden = !r.j.more;
    msg.textContent = !ul.children.length ? t("fsEmpty") : "";
  }
  more.onclick = () => page(false);
  return (d) => { dir = d; return page(true); };
}

// After a delete (202, done in the background): GET /api/files with no folder says when the Link is through and how
// it went. -> the text to show; "" once the page that asked is left (alive() false: it stops asking).
async function idle(alive) {
  for (let i = 0; i < 300; i++) {
    await sleep(2000);
    if (!alive()) return "";
    const r = await call("/api/files");
    if (r.status === 200 && !r.j.deleting) return t(r.j.last === "failed" ? "fsDelFailed" : "fsDeleted");
  }
  return t("fsDelFailed");
}

// One delete path (Images, the SD card's folders): a file or a run folder after its confirm, then only its list is
// read again (reload) and the answer goes to that list's own msg; nothing more once its page is left.
async function del(path, question, msg, reload, alive) {
  if (!(await ask(question, t("fsDelete")))) return;
  const r = await call("/api/files", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ delete: path }) });
  if (r.status !== 202) return void (msg.textContent = fail(r));
  msg.textContent = t("fsDeleting");
  const said = await idle(alive);
  if (!alive()) return;
  await reload();
  msg.textContent = said;
}

// ---- Settings › SD card: the BACKUP and FIRMWARE folders ----
let cwd = ROOTS[0];
const browse = pager($("fsList"), $("fsMore"), $("fsMsg"), { canDelete: true, onDir: (p) => openDir(p) });
function openDir(d) {
  cwd = d;
  $("fsUp").hidden = ROOTS.includes(d);
  $("fsPath").textContent = d;
  if (ROOTS.includes(d)) $("fsDir").value = d;
  browse(d);
}
$("fsDir").replaceChildren(...ROOTS.map((r) => new Option(r, r)));
$("fsDir").onchange = (e) => openDir(e.target.value);
$("fsUp").onclick = () => openDir(cwd.slice(0, cwd.lastIndexOf("/")));


// ---- Images: nights ----
const GROUPS = [["sessions", "RAWS", "imSessions"], ["shots", "SHOTS", "imShots"], ["darkruns", "DARKRUNS", "imDarkRuns"]];
let nightsOff = 0, nightsSeq = 0, darksOff = 0, darksSeq = 0;
// The Link's night rule (core/Nights nightOf): from 10:00 local solar time at the Drive's site once it is set since the
// Drive's boot (:XU), else noon UTC.
const tonight = () => new Date(Date.now() + (S.site && S.xu && S.xu.siteSet === true ? S.site.lonEast / 15 - 10 : -12) * 3600e3)
  .toISOString().slice(0, 10);
const nightLabel = (n) => n === "NODATE" ? t("imNoDate") : n === tonight() ? t("imTonight", n) : n;
// A short id's common name: the built-in catalog's, or the Sun, Moon or a planet ("MOON" -> "Moon"); "" when none.
// ponytail: no /api/objects lookup for folder ids (a request per row); NGC ids show as they are.
const nameOf = (id) => commonName(id, getLang()) || (id && t("b_" + id.toLowerCase()) !== "b_" + id.toLowerCase() ? t("b_" + id.toLowerCase()) : "");
const link = (path, label) => el("a", { class: "hbtn", href: fileUrl(path), download: path.split("/").pop() }, label);
const btn = (label, onclick, cls) => el("button", { type: "button", class: cls || null, onclick }, label);
const shown = () => S.page === "images";

// A session or a dark run: its stack, session.txt, its frames (listed when Frames is tapped) and Delete. A session is
// one item for its RAWS folder (frames, stack FITS, text) and its STACKED JPEG; either may be missing ("raws":false: the
// JPEG alone, its frames deleted by hand). A dark run keeps its JPEG in its folder.
function runRow(g, dir, it, msg, reload) {
  // The Link says "target":"" for NT (no target) and "auto":true for an Auto session; a dark run's name carries DARK.
  const path = dir + "/" + it.name, tgt = g === "darkruns" ? "" : it.target || "", name = g === "darkruns" ? t("imDarkRun") : nameOf(tgt) || tgt || t("fsNoTarget");
  const jpg = g === "sessions" ? dir.replace(/\/RAWS$/, "/STACKED/") + it.name + ".jpg" : path + "/" + runFile(it.name, "jpg"), raws = it.raws !== false;
  const meta = [name !== tgt ? tgt : "", it.exp ? t(it.auto ? "sesAutoExp" : "sesPresetOpt", it.exp, it.gain) : "", it.count ? t("imFrames", it.count) : "",
    it.running ? t("fsRunning") : ""].filter(Boolean).join(" · ");
  const frames = el("ul", { class: "list", hidden: true }), more = el("button", { type: "button", hidden: true }, t("fsMore"));
  const fmsg = el("p", { class: "msg", role: "status" });
  let list = null;
  const acts = el("div", { class: "acts" });
  if (it.stack) acts.append(btn(t("sesStackJpg"), () => openView(jpg)));
  if (it.fits) acts.append(link(path + "/" + runFile(it.name, "fits"), t("sesStackFits")));
  if (it.txt) acts.append(link(path + "/" + runFile(it.name, "txt"), "session.txt"));
  if (raws) acts.append(btn(t("fsFramesL"), () => {
    frames.hidden = !frames.hidden;
    if (!frames.hidden && !list) (list = pager(frames, more, fmsg, { canDelete: false }))(path);
    if (frames.hidden) more.hidden = true;
  }));
  // The folder goes with its STACKED JPEG (the Link deletes both); a JPEG alone as a file.
  if (!it.running) acts.append(btn(t("fsDelete"), () => (raws ? del(path, t("fsDelSession", it.name, it.count), msg, reload, shown)
    : del(jpg, t("fsDelFile", it.name + ".jpg"), msg, reload, shown)), "danger"));
  return el("li", { class: "frow" }, el("div", { class: "name" }, [hhmm(it.date), name].filter(Boolean).join(" "), el("span", { class: "meta" }, meta)),
    acts, el("div", { class: "sub" }, frames, more, fmsg));
}
// A shot: <UTC yyyymmddhhmmss, or HHMMSS before v0.21.1>_<target>.jpg|fits.
function shotRow(dir, it, msg, reload) {
  const path = dir + "/" + it.name, m = /^[^_]*_(.*)\.(\w+)$/.exec(it.name) || [], tgt = m[1] || "";
  const name = tgt === "SHOT" || !tgt ? t("imShot") : nameOf(tgt) || tgt;
  const meta = [name !== tgt && tgt !== "SHOT" ? tgt : "", (m[2] || "").toUpperCase(), size(it.size)].filter(Boolean).join(" · ");
  return el("li", { class: "frow" }, el("div", { class: "name" }, [hhmm(it.date), name].filter(Boolean).join(" "), el("span", { class: "meta" }, meta)),
    el("div", { class: "acts" }, viewable(it.name) ? btn(t("fsView"), () => openView(path)) : null, link(path, t("fsDownload")),
      btn(t("fsDelete"), () => del(path, t("fsDelFile", it.name), msg, reload, shown), "danger")));
}
function nightBox(n, open) {
  const counts = GROUPS.map(([g, , k]) => (n[g] && n[g].total ? t(k + "N", n[g].total) : "")).filter(Boolean).join(", ");
  const box = el("details", { class: "night", open }, el("summary", null, nightLabel(n.night) + (counts ? " · " + counts : "")));
  for (const [g, folder, k] of GROUPS) {
    const grp = n[g];
    if (!grp || !grp.total) continue;
    const dir = "OAFE/NIGHTS/" + n.night + "/" + folder, ul = el("ul", { class: "list" }), msg = el("p", { class: "msg", role: "status" });
    const more = el("button", { type: "button", hidden: true });
    let off = 0;
    const add = (items, total) => {
      ul.append(...items.map((it) => (g === "shots" ? shotRow(dir, it, msg, reload) : runRow(g, dir, it, msg, reload))));
      off += items.length;
      more.hidden = off >= total;
      more.textContent = t(k + "More", total - off);
    };
    // After a delete: this group again, as many rows as it showed (the Link pages 20 at most).
    const reload = async () => {
      const r = await call("/api/images?night=" + n.night + "&group=" + g + "&offset=0&limit=" + Math.min(20, Math.max(5, off)));
      if (r.status !== 200) return;
      ul.textContent = "";
      off = 0;
      add(r.j.items || [], r.j.total || 0);
    };
    more.onclick = async () => {
      more.disabled = true;
      const r = await call("/api/images?night=" + n.night + "&group=" + g + "&offset=" + off + "&limit=5");
      more.disabled = false;
      if (r.status !== 200) return void (msg.textContent = fail(r));
      msg.textContent = "";
      add(r.j.items || [], r.j.total || 0);
    };
    box.append(el("h3", null, t(k)), ul, msg, el("div", { class: "row" }, more));
    add(grp.items || [], grp.total);
  }
  return box;
}
async function loadNights(first) {
  const my = ++nightsSeq;
  if (first) nightsOff = 0;
  $("imOlder").disabled = true;
  $("imMsg").textContent = t("fsLoading");
  const r = await call("/api/images?offset=" + nightsOff + "&limit=3&per=5");
  $("imOlder").disabled = false;
  if (my !== nightsSeq) return;
  if (r.status !== 200) return void ($("imMsg").textContent = fail(r));
  const ns = r.j.nights || [];
  if (first) $("imNights").textContent = "";
  $("imNights").append(...ns.map((n, i) => nightBox(n, first && i === 0)));
  nightsOff += ns.length;
  $("imOlder").hidden = nightsOff >= (r.j.total || 0);
  $("imMsg").textContent = $("imNights").children.length ? "" : t("imNone");
}
$("imOlder").onclick = () => loadNights(false);

// ---- Images: master darks, one line each ----
function darkRow(it) {
  const path = "OAFE/DARKS/" + it.name, m = /^([\d.]+)s_x(\d+)\.fits$/i.exec(it.name);
  const meta = [size(it.size), it.time ? fmtDate(new Date(it.time * 1000)) : ""].filter(Boolean).join(" · ");
  return el("li", { class: "frow" }, el("div", { class: "name" }, m ? t("sesPresetOpt", +m[1], +m[2]) : it.name, el("span", { class: "meta" }, meta)),
    el("div", { class: "acts" }, link(path, "FITS"), btn(t("fsDelete"), () => del(path, t("fsDelFile", it.name), $("imDarkMsg"), () => loadDarks(true), shown), "danger")));
}
async function loadDarks(first) {
  const my = ++darksSeq;
  if (first) darksOff = 0;
  $("imDarkMore").disabled = true;
  const r = await call("/api/images?group=darks&offset=" + darksOff + "&limit=6");
  $("imDarkMore").disabled = false;
  if (my !== darksSeq) return;
  if (r.status !== 200) return void ($("imDarkMsg").textContent = fail(r));
  const items = r.j.items || [], total = r.j.total || 0;
  if (first) $("imDarks").textContent = "";
  $("imDarks").append(...items.map(darkRow));
  darksOff += items.length;
  $("imDarkMore").hidden = darksOff >= total;
  $("imDarkMore").textContent = t("imMore", total - darksOff);
  $("imDarkMsg").textContent = $("imDarks").children.length ? "" : t("imNoDarks");
}
$("imDarkMore").onclick = () => loadDarks(false);

// ---- A card with files from an older layout or another tool (GET /api/sd "check":{"state":"unknown"}): the Link
// writes nothing to it until the choice here, Format (POST /api/sd/format) or Use anyway (POST /api/sd/layout: a marker
// on the card; the old files stay untouched and are never listed). ----
async function layoutUnknown() {
  const r = await call("/api/sd");
  const c = r.status === 200 && r.j.check;
  const unknown = !!c && c.state === "unknown";
  $("imLayout").hidden = !unknown;
  // The marker /OAFE/LAYOUT could not be written (Use anyway, or a new card): the card is write-protected or failing.
  $("imLayoutMsg").textContent = c && c.error === "marker" ? t("imMarkerFail") : "";
  if (unknown) {
    const names = c.foreign || [];
    $("imLayoutNames").textContent = names.length ? names.join(", ") + (c.strangers > names.length ? ", …" : "") : "";
  }
  return unknown;
}
// After a choice: the card again once the Link is through (a format takes a while), then the lists.
async function afterChoice(gone) {
  for (let i = 0; i < 120 && shown(); i++) {
    await sleep(1500);
    const r = await call("/api/sd");
    if (r.status === 200 && gone(r.j)) break;
  }
  if (shown()) loadImages();
}
$("imLayoutFormat").onclick = async () => {
  if (!(await ask(t("sdWarn"), t("imLayoutFormat")))) return;
  const r = await call("/api/sd/format", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ confirm: "format" }) });
  $("imLayoutMsg").textContent = r.status === 202 ? t("sdStarted") : fail(r);
  if (r.status === 202) afterChoice((sd) => !sd.busy);
};
$("imLayoutUse").onclick = async () => {
  if (!(await ask(t("imLayoutAsk"), t("imLayoutUse")))) return;
  const r = await call("/api/sd/layout", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ confirm: "use" }) });
  $("imLayoutMsg").textContent = r.status === 202 ? "" : fail(r);
  if (r.status === 202) afterChoice((sd) => !(sd.check && sd.check.state === "unknown") || (sd.check && sd.check.error === "marker"));
};

// One after the other: the Link's card worker takes one listing at a time. The Link's own images are listed (and can be
// viewed and downloaded) before the choice too; deletes wait for it.
const loadImages = async () => {
  await layoutUnknown();
  await loadNights(true);
  await loadDarks(true);
};
on("page", (p) => { if (p === "images") loadImages(); else closeView(); });
on("lang", () => { if (S.page === "images") loadImages(); });
// The SD card's folders, read each time that tab shows: picked, or Settings opened on it (setup.js sends "sub" then too).
on("sub", (s) => { if (s === "sd") openDir(cwd); });
