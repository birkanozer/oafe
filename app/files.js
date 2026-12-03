// Files page: the imaging sessions on the Link's SD card (GET /api/sessions) and a plain browser of its folders
// (GET /api/files), downloads at full size (GET /api/cam/file, always a download), previews on tap (JPEG as is, FITS
// drawn on a canvas, full size) and deletes after a confirm (POST /api/files). The Link does one card job at a time
// (one more may wait), so nothing loads by itself: no thumbnails, one preview at a time.
import { t, errText, getLang } from "./text.js";
import { $, S, on, el, ask, fillGrid } from "./ui.js";

const ROOTS = ["OAFE/RAW", "OAFE/STACK", "OAFE/DARK", "DCIM", "OAFE/BACKUP", "OAFE/FIRMWARE"];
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
// A session id's "20261129-210304" (UTC, from the phone) in local time.
const sesDate = (s) => !s ? "" : fmtDate(new Date(Date.UTC(+s.slice(0, 4), +s.slice(4, 6) - 1, +s.slice(6, 8), +s.slice(9, 11), +s.slice(11, 13), +s.slice(13, 15))));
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
  if (canDelete && (!e.dir || dir === "OAFE/RAW")) {
    acts.append(el("button", { type: "button", class: "danger", onclick: async () => {
      if (!(await ask(t(e.dir ? "fsDelFolder" : "fsDelFile", e.name), t("fsDelete")))) return;
      const r = await call("/api/files", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ delete: path }) });
      if (r.status !== 202) return void (msg.textContent = fail(r));
      msg.textContent = t("fsDeleting");
      const said = await idle();
      await onDeleted();
      msg.textContent = said;
    } }, t("fsDelete")));
  }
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
// it went. -> the text to show.
async function idle() {
  for (let i = 0; i < 300; i++) {
    await new Promise((ok) => setTimeout(ok, 2000));
    const r = await call("/api/files");
    if (r.status === 200 && !r.j.deleting) return t(r.j.last === "failed" ? "fsDelFailed" : "fsDeleted");
  }
  return t("fsDelFailed");
}

// ---- Files on the card ----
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

// ---- Sessions ----
let sesLast = "", sesSeq = 0, cur = null;
async function loadSessions(first) {
  const my = ++sesSeq;
  if (first) { sesLast = ""; $("fsSesList").textContent = ""; $("fsSesMore").hidden = true; }
  $("fsSesMsg").textContent = t("fsLoading");
  const r = await call("/api/sessions?n=10" + (sesLast ? "&after=" + encodeURIComponent(sesLast) : ""));
  if (my !== sesSeq) return;
  if (r.status !== 200) return void ($("fsSesMsg").textContent = fail(r));
  const ss = r.j.sessions || [];
  $("fsSesList").append(...ss.map((s) => el("li", { onclick: () => openSession(s) },
    el("div", { class: "name" }, (s.target || t("fsNoTarget")) + " · " + sesDate(s.date),
      el("span", { class: "meta" }, s.running ? t("fsRunning") : t("fsSesMeta", s.frames, s.exp, s.gain || "?") + " · " + t(s.stack || s.fits ? "fsStacked" : "fsNotStacked"))),
  )));
  if (ss.length) sesLast = ss[ss.length - 1].id;
  $("fsSesMore").hidden = !r.j.more;
  $("fsSesMsg").textContent = !$("fsSesList").children.length ? t("fsNoSessions") : "";
}
$("fsSesMore").onclick = () => loadSessions(false);

const frames = pager($("fsFrames"), $("fsFramesMore"), $("fsSesMsg2"), { canDelete: false });
function openSession(s) {
  if (s.running) return void ($("fsSesMsg").textContent = t("fsRunning"));
  cur = s;
  $("fsSesBox").hidden = true;
  $("fsSes").hidden = false;
  $("fsSesTitle").textContent = s.id;
  renderSession();
  const box = $("fsSesLinks");
  box.textContent = "";
  const link = (path, label) => box.append(el("a", { href: fileUrl(path), download: path.split("/").pop() }, label));
  if (s.stack) link(s.stack, t("sesStackJpg"));
  if (s.fits) link(s.fits, t("sesStackFits"));
  link(`OAFE/RAW/${s.id}/session.txt`, "session.txt");
  // The stack first, then the frame list: the Link's second slot stays free for a tapped download meanwhile.
  $("fsFrames").textContent = "";
  $("fsFramesMore").hidden = true;
  $("fsSesMsg2").textContent = "";
  const img = $("fsSesImg"), listFrames = () => { if (cur === s) frames("OAFE/RAW/" + s.id); };
  img.onload = img.onerror = null;
  img.removeAttribute("src");
  img.onload = img.onerror = () => { img.onload = img.onerror = null; listFrames(); };
  if (s.stack) img.src = fileUrl(s.stack) + "&t=" + Date.now(); // full size, on this tap only
  else {
    img.onload = img.onerror = null;
    listFrames();
  }
}
function renderSession() {
  if (!cur) return;
  fillGrid($("fsSesGrid"), [
    [t("fsDate"), sesDate(cur.date) || "-"], [t("fsTarget"), cur.target || "-"],
    [t("fsFramesL"), cur.frames + " / " + cur.count], [t("fsExp"), cur.exp + " s"], [t("fsGain"), cur.gain ? "×" + cur.gain : "?"],
    [t("fsStack"), t(cur.stack || cur.fits ? "fsStacked" : "fsNotStacked")],
  ]);
}
function closeSession() {
  cur = null;
  $("fsSesImg").removeAttribute("src");
  $("fsSes").hidden = true;
  $("fsSesBox").hidden = false;
}
$("fsSesBack").onclick = closeSession;
$("fsSesDel").onclick = async () => {
  const s = cur;
  if (!s || !(await ask(t("fsDelSession", s.id, s.frames), t("fsDelete")))) return;
  $("fsSesImg").removeAttribute("src");
  const r = await call("/api/files", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ session: s.id }) });
  if (r.status !== 202) return void ($("fsSesMsg2").textContent = fail(r));
  $("fsSesMsg2").textContent = t("fsDeleting");
  const said = await idle();
  closeSession();
  await loadSessions(true);
  $("fsSesMsg").textContent = said;
};

async function load() {
  closeSession();
  await loadSessions(true);
  openDir(cwd);
}
on("page", (p) => { if (p === "files") load(); else { closeView(); closeSession(); } });
on("lang", () => { if (S.page === "files") cur ? renderSession() : load(); });
