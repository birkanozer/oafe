// Images: what the camera saved on Iris's SD card, by night (GET /api/images, paged: three nights a page, newest
// first, five items a group, six master darks a page): sessions (a night's STACKED JPEG and its RAWS folder as one item:
// Stack JPEG, Stack FITS, session.txt, Frames, Stack again, Delete; a single shot is a session of one frame) and an older
// Iris's dark runs; master darks one line each, then the dark runs beside them (OAC/DARKS/RUNS: Delete RAW once the
// master is made, which keeps the master; Stack again makes it). Nothing loads by itself: no thumbnails, a picture only when tapped
// (JPEG as is, FITS drawn on a canvas, full size), downloads at full size (GET /api/cam/file, always a download),
// deletes after a confirm (POST /api/files). Iris does one card job at a time (one more may wait). Settings › SD card
// keeps a plain browser of the BACKUP and FIRMWARE folders with the same rows.
import { t, errText, getLang, framesText } from "./text.js";
import { $, notify, emit, S, on, el, ask, sleep, runFile, fetchApi, getJson } from "./ui.js";
import { commonName } from "./catalog.js";

const ROOTS = ["OAC/BACKUP", "OAC/FIRMWARE", "OAC/LOGS"]; // the SD card browser; images are the Images page's
const fileUrl = (path) => "/api/cam/file?path=" + encodeURIComponent(path);

// A request that may wait behind a download on Iris: 60 s, not the usual 8 s; in the page limiter's long lane,
// body included (STOP or leaving the page aborts it). -> {status, j} (status 0: no reply)
async function call(url, opts) {
  try {
    return await fetchApi(url, { cache: "no-store", ...opts, ms: 60000, long: true }, async (r) => ({ status: r.status, j: await r.json().catch(() => ({})) }));
  } catch (e) {
    return { status: 0, j: { error: "network" } };
  }
}
const fail = (r) => t("fail", errText(r.j.error ?? r.status));

const size = (b) => b >= 1e6 ? (b / 1e6).toFixed(1) + " MB" : b >= 1e3 ? Math.round(b / 1e3) + " kB" : b + " B";
const fmtDate = (d) => d.toLocaleString(getLang(), { dateStyle: "short", timeStyle: "short" });
// A name's "20261205-213000" (UTC) as the local time of day (a dark run in OAC/DARKS/RUNS, which no night holds: date
// and time); "" when it has none (NODATE, not ours).
const utcOf = (d) => new Date(Date.UTC(+d.slice(0, 4), +d.slice(4, 6) - 1, +d.slice(6, 8), +d.slice(9, 11), +d.slice(11, 13), +d.slice(13, 15)));
const hhmm = (d) => !d ? "" : utcOf(d).toLocaleTimeString(getLang(), { hour: "2-digit", minute: "2-digit" });
const viewable = (name) => /\.(jpg|fits)$/i.test(name);

// ---- Sky brightness: the `sky:` line of a session's text (core/Sky skyLine), shown in its list row ----
const CALC = "https://birkanozer.github.io/openastrocam/calc.html";
// "sky: [sqm=20.41 ][zp= ][n= ][rms= ][alt= ][altb= ]flags=moon,floor [err=nodark ]meth=oac-sky 1" -> {sqm (NaN: none),
// flags, err}; null when the text has no such line (a session from before the sky meter). The last line wins.
export function skyOfText(txt) {
  const ls = [...String(txt).matchAll(/^sky: (.*) meth=oac-sky 1\r?$/gm)];
  if (!ls.length) return null;
  const k = {};
  for (const w of ls[ls.length - 1][1].split(" ")) k[w.slice(0, w.indexOf("="))] = w.slice(w.indexOf("=") + 1);
  return skyOfFields(k);
}
// The sky line's fields {sqm, flags ("moon,floor" or a list), err} as a value {sqm (NaN: none), flags, err}; also the
// Iris's zenith status (GET /api/sky/zenith "sky", zenith.js).
export function skyOfFields(k) {
  const f = k.flags;
  return { sqm: k.sqm != null && /^\d+(\.\d+)?$/.test(String(k.sqm)) ? +k.sqm : NaN, flags: Array.isArray(f) ? f : f ? String(f).split(",") : [], err: k.err || "" };
}
// A night's SKY.txt (one `sky: ... utc=<UTC time> kind=zenith meth=oac-sky 1` line per zenith run, m27; the keys in any
// order before or after meth) -> [{sqm, flags, err, utc}] in file order; lines of another method or none are left out.
export function zenithOfText(txt) {
  const out = [];
  for (const line of String(txt).split(/\r?\n/)) {
    if (!line.startsWith("sky: ") || !/(^| )meth=oac-sky 1( |$)/.test(line)) continue;
    const k = {};
    for (const w of line.slice(5).replace(/meth=oac-sky 1/, "").split(" ")) if (w.indexOf("=") > 0) k[w.slice(0, w.indexOf("="))] = w.slice(w.indexOf("=") + 1);
    out.push({ ...skyOfFields(k), utc: k.utc || "" });
  }
  return out;
}
// The value in the m18 words, "SQM 20.4 mag/arcsec² · at least this dark", or "No sky value: <why>"; "" for neither.
export function skyText(v) {
  const flag = { moon: t("imSkyMoon"), twilight: t("imSkyTwilight"), floor: t("imSkyFloor") }, why = { nosolve: t("imSkyNosolve"), nocat: t("imSkyNocat"), fewstars: t("imSkyFewstars"), nodark: t("imSkyNodark"), noscale: t("imSkyNoscale"), busy: t("imSkyBusy"), notrack: t("imSkyNotrack") };
  if (Number.isFinite(v.sqm)) return [t("imSky", v.sqm.toFixed(1)), ...v.flags.map((f) => flag[f]).filter(Boolean)].join(" · ");
  return v.err ? t("imSkyNone", why[v.err] || v.err) : "";
}
const skyCache = new Map(); // text path -> the line's value (a row after a reload asks again)
let skyChain = Promise.resolve(); // one text at a time: Iris's card reads are one job at a time
// The sky line of the session text at path (skyOfText), read once, one text at a time; null: none or not read.
export function skyOf(path) {
  const r = skyChain.then(async () => {
    if (!skyCache.has(path)) {
      skyCache.set(path, await fetchApi(fileUrl(path), { cache: "no-store", ms: 30000 }, async (q) => (q.ok ? skyOfText(await q.text()) : null)).catch(() => null));
    }
    return skyCache.get(path);
  });
  skyChain = r;
  return r;
}
// A night's zenith runs (its SKY.txt, same chain); [] when none or not read.
const zenithOf = (night) => (skyChain = skyChain.then(() => fetchApi(fileUrl("OAC/NIGHTS/" + night + "/SKY.txt"), { cache: "no-store", ms: 30000 },
  async (q) => (q.ok ? zenithOfText(await q.text()) : [])).catch(() => [])));
// "20261220T210304Z" (UTC) as the local time of day; the text as is when it is not that.
const zenithAt = (utc) => { const m = /^(\d{8})T(\d{6})Z?$/.exec(utc); return m ? hhmm(m[1] + "-" + m[2]) : utc; };
// Fills `box` (the row's second meta line) once the row is on screen, from the session text.
const skySeen = new IntersectionObserver((es) => es.forEach((e) => {
  if (!e.isIntersecting) return;
  skySeen.unobserve(e.target);
  const box = e.target, path = box.dataset.txt;
  skyOf(path).then((v) => {
    if (!v || !box.isConnected) return;
    if (Number.isFinite(v.sqm)) {
      box.append(skyText(v) + " ",
        el("a", { href: CALC + "?sky=" + v.sqm.toFixed(2) + (v.flags.includes("floor") ? "&floor=1" : ""), target: "_blank", rel: "noopener" }, t("imSkyCalc")));
    } else box.append(skyText(v));
  });
}));

// ---- Preview (overlay): a JPEG in an <img>, a FITS frame or stack drawn on a canvas, both at full size ----
// Both are fetched through the page's limiter (the body holds a socket), with a 10 min timer only (a big stack on weak
// WiFi takes minutes). Close (or STOP) aborts the transfer, so Iris's worker is free again.
let view = 0, abort = null, viewUrl = "", shareFile = null;
function closeView() {
  $("fsView").hidden = true;
  $("fsImg").removeAttribute("src");
  if (viewUrl) URL.revokeObjectURL(viewUrl);
  viewUrl = "";
  shareFile = null;
  if (abort) abort.abort();
  abort = null;
  $("fsCanvas").hidden = true;
  $("fsCanvas").width = $("fsCanvas").height = 0; // frees the ~20 MB bitmap of a full-size frame
  view++;
}
// iPhone and iPad (only their browsers know -webkit-touch-callout): a download lands in Files there, and only the share sheet
// puts a JPEG in Photos. So it is opened and saved with Share; Android and PCs keep Download, their gallery sees that folder.
export const savesByShare = (name) => {
  try {
    return /\.jpg$/i.test(name) && CSS.supports("-webkit-touch-callout", "none") && !!navigator.canShare
      && navigator.canShare({ files: [new File(["x"], "a.jpg", { type: "image/jpeg" })] });
  } catch (e) { return false; }
};
export async function openView(path) {
  const name = path.split("/").pop(), my = ++view;
  $("fsViewName").textContent = name;
  $("fsViewDl").href = fileUrl(path);
  $("fsViewDl").download = name;
  $("fsViewShare").hidden = true;
  const sh = $("fsViewShare");
  sh.textContent = t(sh.dataset.t = savesByShare(name) ? "fsSavePhoto" : "fsShare"); // data-t: a language change writes it again
  $("fsViewDl").hidden = false;
  shareFile = null;
  $("fsViewMsg").textContent = t("fsLoading");
  $("fsCanvas").hidden = true;
  $("fsImg").removeAttribute("src");
  $("fsView").hidden = false;
  const jpg = /\.jpg$/i.test(name);
  try {
    abort = new AbortController();
    const body = await fetchApi(fileUrl(path), { cache: "no-store", ms: 600000, signal: abort.signal, long: true }, async (r) => {
      if (!r.ok) throw new Error(errText((await r.json().catch(() => ({}))).error ?? r.status));
      return jpg ? r.blob() : r.arrayBuffer();
    });
    if (my !== view) return;
    // Share (the phone's share sheet: Photos, Files, ...) takes the bytes already here, so the tap shares at once, whatever
    // the size; Download stays beside it, but not for an iPhone's JPEG (the sheet saves to Photos and to Files).
    try {
      const file = new File([body], name, { type: jpg ? "image/jpeg" : "application/fits" });
      if (navigator.canShare && navigator.canShare({ files: [file] })) {
        shareFile = file;
        $("fsViewShare").hidden = false;
        $("fsViewDl").hidden = savesByShare(name);
      }
    } catch (e) { /* no File or canShare here: Download only; the preview goes on */ }
    if (jpg) {
      $("fsImg").onload = () => { if (my === view) $("fsViewMsg").textContent = ""; };
      $("fsImg").onerror = () => { if (my === view) $("fsViewMsg").textContent = t("fsNoView"); };
      $("fsImg").src = viewUrl = URL.createObjectURL(body);
      return;
    }
    drawFits(body, $("fsCanvas"));
    $("fsCanvas").hidden = false;
    $("fsViewMsg").textContent = "";
  } catch (e) {
    if (my === view) $("fsViewMsg").textContent = t("fsNoView") + (e && e.message ? " (" + e.message + ")" : "");
  }
}
$("fsViewShare").onclick = () => {
  // a cancelled sheet is AbortError: not an error
  notify("fsShare", "");
  if (shareFile) navigator.share({ files: [shareFile] }).catch((e) => { if (e.name === "AbortError") return;
    notify("fsShare", t("fsShareFail"));
    $("fsViewDl").hidden = false; // the sheet failed: the download is the way left
  });
};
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
    if (!savesByShare(e.name)) acts.append(el("a", { class: "hbtn", href: fileUrl(path), download: e.name }, t("fsDownload")));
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

// After a delete (202, done in the background): GET /api/files with no folder says when Iris is through and how
// it went, also with another page in front. True: all deleted.
async function idle() {
  for (let i = 0; i < 300; i++) {
    await sleep(2000);
    const r = await call("/api/files");
    if (r.status === 200 && !r.j.deleting) return r.j.last !== "failed";
  }
  return false;
}

// One delete path (Images, the SD card's folders): a file or a run folder after its confirm, then only its list is
// read again (reload, while its page still shows) and the answer is an alert box; msg says it is going on. `raw`: a dark
// run's Delete RAW, which Iris refuses (409 nomaster) when the run's master dark is not on the card: the list is
// read again then, so its line says so.
async function del(path, question, msg, reload, alive, raw = false) {
  if (!(await ask(question, t("fsDelete")))) return;
  notify("fsDelete", "");
  const r = await call("/api/files", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(raw ? { delete: path, raw: true } : { delete: path }) });
  if (r.status === 409 && r.j.error === "nomaster" && alive()) await reload();
  if (r.status !== 202) return notify("fsDelete", fail(r));
  msg.textContent = t("fsDeleting");
  const ok = await idle();
  msg.textContent = "";
  notify("fsDelete", t(ok ? "fsDeleted" : "fsDelFailed"), ok);
  if (alive()) await reload();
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
const GROUPS = [["sessions", "RAWS", "imSessions"], ["darkruns", "DARKRUNS", "imDarkRuns"]];
let nightsOff = 0, nightsSeq = 0, darksOff = 0, darksSeq = 0;
// Iris's night rule (core/Nights nightOf): from 10:00 local solar time at Motus's site once it is set since the
// Motus's boot (:XU), else noon UTC.
export const tonight = () => new Date(Date.now() + (S.site && S.xu && S.xu.siteSet === true ? S.site.lonEast / 15 - 10 : -12) * 3600e3)
  .toISOString().slice(0, 10);
const nightLabel = (n) => n === "NODATE" ? t("imNoDate") : n === tonight() ? t("imTonight", n) : n;
// A short id's common name: the built-in catalog's, or the Sun, Moon or a planet ("MOON" -> "Moon"); "" when none.
// ponytail: no /api/objects lookup for folder ids (a request per row); NGC ids show as they are.
const nameOf = (id) => commonName(id, getLang()) || (id && t("b_" + id.toLowerCase()) !== "b_" + id.toLowerCase() ? t("b_" + id.toLowerCase()) : "");
const link = (path, label) => el("a", { class: "hbtn", href: fileUrl(path), download: path.split("/").pop() }, label);
const btn = (label, onclick, cls) => el("button", { type: "button", class: cls || null, onclick }, label);
const shown = () => S.page === "images";

// Stack again (POST /api/cam/stack): the run's frames stacked once more on Iris (a light session made before its
// master dark gets it; a dark run makes its master). Its progress shows on the Camera page, its end as an alert box
// (ses.js); here the list again.
async function restack(path, msg, reload, dark) {
  const r = await call("/api/cam/stack", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ dir: path }) });
  notify("imRestack", r.status === 202 ? "" : fail(r));
  if (r.status !== 202) return;
  emit("restack");
  msg.textContent = t("imRestacking");
  for (let i = 0; i < 1200 && shown(); i++) { // 3 s polls, up to an hour (a 999-frame stack)
    await sleep(3000);
    const s = await getJson("/api/cam/session");
    if (!s || s.dir !== path || s.state === "stacking") continue;
    if (!shown()) return;
    await reload();
    if (dark && shown()) await loadDarks(true); // it may have made the master
    if (msg.textContent === t("imRestacking")) msg.textContent = "";
    return;
  }
}

// A session or a dark run: its stack, session.txt, its frames (listed when Frames is tapped), Stack again and Delete. A
// session is one item for its RAWS folder (frames, stack FITS, text) and its STACKED JPEG; either may be missing
// ("raws":false: the JPEG alone, its frames deleted by hand). A dark run keeps its JPEG in its folder; its Delete is
// "Delete RAW" once its master dark is on the card ("master":true: the master stays), else it says there is none yet.
function runRow(g, dir, it, msg, reload) {
  // Iris says "target":"" for NT (no target) and "auto":true for an Auto session; a dark run's name carries DARK.
  const path = dir + "/" + it.name, tgt = g === "darkruns" ? "" : it.target || "", name = g === "darkruns" ? t("imDarkRun") : nameOf(tgt) || tgt || t("fsNoTarget");
  const jpg = g === "sessions" ? dir.replace(/\/RAWS$/, "/STACKED/") + it.name + ".jpg" : path + "/" + runFile(it.name, "jpg"), raws = it.raws !== false;
  const meta = [name !== tgt ? tgt : "", it.exp ? t(it.auto ? "sesAutoExp" : "sesPresetOpt", it.exp, it.gain) : "", it.count ? framesText(it.count) : "",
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
  if (raws && !it.running) acts.append(btn(t("imRestack"), () => restack(path, msg, reload, g === "darkruns")));
  // The folder goes with its STACKED JPEG (Iris deletes both); a JPEG alone as a file. A dark run's folder only: its
  // master in OAC/DARKS is never part of it.
  const dark = g === "darkruns", ask1 = !raws ? t("fsDelFile", it.name + ".jpg") : !dark ? t("fsDelSession", it.name, it.count)
    : t(it.master ? "imDelRawAsk" : "imDelNoMaster", it.name, it.count, it.exp, it.gain);
  if (!it.running) acts.append(btn(t(dark && it.master ? "imDelRaw" : "fsDelete"), () => del(raws ? path : jpg, ask1, msg, reload, shown, dark && it.master), "danger"));
  const at = !it.date ? "" : dir === RUNS ? fmtDate(utcOf(it.date)) : hhmm(it.date);
  const sky = el("span", { class: "meta", "data-txt": path + "/" + runFile(it.name, "txt") });
  if (g === "sessions" && it.txt && !it.running) skySeen.observe(sky);
  return el("li", { class: "frow" }, el("div", { class: "name" }, [at, name].filter(Boolean).join(" "), el("span", { class: "meta" }, meta), sky),
    acts, el("div", { class: "sub" }, frames, more, fmsg));
}
function nightBox(n, open) {
  const counts = GROUPS.map(([g, , k]) => (n[g] && n[g].total ? t(k + "N", n[g].total) : "")).filter(Boolean).join(", ");
  const box = el("details", { class: "night", open }, el("summary", null, nightLabel(n.night) + (counts ? " · " + counts : "")));
  // The night's zenith values (Measure sky, SKY.txt), read once when the night is open.
  const zen = el("div", { hidden: true });
  let zenRead = false;
  const zenShow = async () => {
    if (zenRead || !box.open) return;
    zenRead = true;
    const z = (await zenithOf(n.night)).filter((v) => skyText(v));
    if (!z.length || !box.isConnected) return;
    zen.replaceChildren(el("h3", null, t("zeNight")), el("ul", { class: "list" }, ...z.map((v) => el("li", { class: "frow" },
      el("div", { class: "name" }, [zenithAt(v.utc), skyText(v)].filter(Boolean).join(" "))))));
    zen.hidden = false;
  };
  box.addEventListener("toggle", zenShow);
  box.append(zen);
  zenShow();
  for (const [g, folder, k] of GROUPS) {
    const grp = n[g];
    if (!grp || !grp.total) continue;
    const dir = "OAC/NIGHTS/" + n.night + "/" + folder, ul = el("ul", { class: "list" }), msg = el("p", { class: "msg", role: "status" });
    const more = el("button", { type: "button", hidden: true });
    let off = 0;
    const add = (items, total) => {
      ul.append(...items.map((it) => runRow(g, dir, it, msg, reload)));
      off += items.length;
      more.hidden = off >= total;
      more.textContent = t(k + "More", total - off);
    };
    // After a delete: this group again, as many rows as it showed (Iris pages 20 at most).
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
  const path = "OAC/DARKS/" + it.name, m = /^([\d.]+)s_x(\d+)(_[a-zA-Z0-9]+_[a-z0-9-]+)?\.fits$/i.exec(it.name);
  const meta = [size(it.size), it.time ? fmtDate(new Date(it.time * 1000)) : ""].filter(Boolean).join(" · "), step = m && /_t(-?\d+)$/.exec(m[3] || "");
  return el("li", { class: "frow" }, el("div", { class: "name" }, m ? t("sesPresetOpt", +m[1], +m[2]) + (m[3] ? step ? " · " + step[1] + " °C" : "" : " · " + t("imDarkOld")) : it.name, el("span", { class: "meta" }, meta)),
    el("div", { class: "acts" }, link(path, "FITS"), btn(t("fsDelete"), () => del(path, t("fsDelFile", it.name), $("imDarkMsg"), afterMaster, shown), "danger")));
}
// After a master delete: the master darks, and every dark run line (their Delete RAW offer follows the master).
const afterMaster = async () => {
  await loadDarks(true);
  if (shown()) await loadRuns(true);
  if (shown()) await loadNights(true); // an older Iris's dark runs, by night
};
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

// ---- Images: the dark runs beside the master darks (OAC/DARKS/RUNS), newest first ----
const RUNS = "OAC/DARKS/RUNS";
let runsOff = 0, runsSeq = 0;
async function loadRuns(first, limit = 5) {
  const my = ++runsSeq;
  if (first) runsOff = 0;
  $("imRunMore").disabled = true;
  const r = await call("/api/images?group=darkruns&offset=" + runsOff + "&limit=" + limit);
  $("imRunMore").disabled = false;
  if (my !== runsSeq) return;
  if (r.status !== 200) return void ($("imRunMsg").textContent = fail(r));
  const items = r.j.items || [], total = r.j.total || 0;
  if (first) $("imRuns").textContent = "";
  // After a delete or a re-stack: as many rows as it showed (Iris pages 20 at most).
  const reload = () => loadRuns(true, Math.min(20, Math.max(5, runsOff)));
  $("imRuns").append(...items.map((it) => runRow("darkruns", RUNS, it, $("imRunMsg"), reload)));
  runsOff += items.length;
  $("imRunMore").hidden = runsOff >= total;
  $("imRunMore").textContent = t("imDarkRunsMore", total - runsOff);
  if (first || !items.length) $("imRunMsg").textContent = $("imRuns").children.length ? "" : t("imNoDarkRuns");
}
$("imRunMore").onclick = () => loadRuns(false);

// ---- A card with files from an older layout or another tool (GET /api/sd "check":{"state":"unknown"}): Iris
// writes nothing to it until the choice here, Format (POST /api/sd/format) or Use anyway (POST /api/sd/layout: a marker
// on the card; the old files stay untouched and are never listed). ----
async function layoutUnknown() {
  const r = await call("/api/sd");
  const c = r.status === 200 && r.j.check;
  const unknown = !!c && c.state === "unknown";
  $("imLayout").hidden = !unknown;
  // The marker /OAC/LAYOUT could not be written (Use anyway, or a new card): the card is write-protected or failing.
  $("imLayoutMsg").textContent = c && c.error === "marker" ? t("imMarkerFail") : "";
  if (unknown) {
    const names = c.foreign || [];
    $("imLayoutNames").textContent = names.length ? names.join(", ") + (c.strangers > names.length ? ", …" : "") : "";
  }
  return unknown;
}
// After a choice: the card again once Iris is through (a format takes a while), then the lists.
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
  notify("sd", r.status === 202 ? t("sdStarted") : fail(r), r.status === 202);
  if (r.status !== 202) return;
  emit("sdFormat"); // net.js waits for its end
  afterChoice((sd) => !sd.busy);
};
$("imLayoutUse").onclick = async () => {
  if (!(await ask(t("imLayoutAsk"), t("imLayoutUse")))) return;
  const r = await call("/api/sd/layout", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ confirm: "use" }) });
  notify("imLayoutUse", r.status === 202 ? "" : fail(r));
  if (r.status === 202) afterChoice((sd) => !(sd.check && sd.check.state === "unknown") || (sd.check && sd.check.error === "marker"));
};

// One after the other: Iris's card worker takes one listing at a time. Iris's own images are listed (and can be
// viewed and downloaded) before the choice too; deletes wait for it. Each step only while the page still shows (leaving
// it aborts the request in flight, not the next one).
const loadImages = async () => {
  await layoutUnknown();
  if (shown()) await loadNights(true);
  if (shown()) await loadDarks(true);
  if (shown()) await loadRuns(true);
};
on("page", (p) => { if (p === "images") loadImages(); else closeView(); });
on("lang", () => { if (S.page === "images") loadImages(); });
// The SD card's folders, read each time that tab shows: picked, or Settings opened on it (setup.js sends "sub" then too).
on("sub", (s) => { if (s === "sd") openDir(cwd); });
