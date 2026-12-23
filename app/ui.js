// Shared page state, small DOM helpers and the confirm box.
import { t } from "./text.js";
import { pid } from "./pid.js";

export const $ = (id) => document.getElementById(id);

// Mount state from the polls. xu: parsed :XU# (null until read). site: from :Gt#/:Gg# (lonEast east-positive).
export const S = {
  xu: null, xuAt: 0, ra: null, dec: null, site: null, utcOff: null, rows: [], steps: [], info: null,
  clockOff: 0, page: "status",
  goto: null, // the last GoTo the page sent: {label, id, ra, dec} (point.js; the Camera page names its target from it)
};

// :XU# -> object (docs/lx200-extensions.md); null when the reply is not one.
export function parseXu(s) {
  const f = (s || "").split(",");
  if (f.length < 12) return null;
  const b = (i) => f[i] === "1";
  return {
    state: +f[0], date: b(1), time: b(2), synced: b(3), rebooted: b(4), low: b(5), fault: +f[6], axisFaults: f[7],
    fitted: f[8], target: b(9), tgtRa: +f[10], tgtDec: +f[11],
    unsaved: b(12), // v0.18 Motus: a settings change waits for the flash write (absent from older Motus: false)
    // v0.20 Motus: home per axis ("1" set, "0" not, "-" not counted; axis-id order) and the setup lock ("0" ready, else the
    // first missing: c date/time, s site, h home). Absent from older Motus: "", no lock info, nothing locked for it.
    home: f[14] || "", lock: f[16] || "",
    siteSet: f[15] === undefined ? null : f[15] === "1", // v0.20: a site set since this boot (null: an older Motus)
    lcd: b(20), // m15 Motus (field 21): an LCD move runs, Motus refuses the phone's moves meanwhile (absent from older Motus: false)
  };
}

// The LCD's locks, from :XU (docs/lx200-extensions.md "The LCD's locks").
export const L = {
  clock: () => !!S.xu && S.xu.date && S.xu.time,
  noFault: () => !!S.xu && S.xu.fault === 0 && S.xu.state !== 7,
  setup: () => !!S.xu && "csh".indexOf(S.xu.lock || "0") < 0, // date/time, site and home since boot (v0.20)
  home: () => !!S.xu && !S.xu.home.includes("0"), // Go home: home on every counted axis (v0.20)
  goto: () => L.clock() && L.noFault() && L.setup(),
  moving: () => !!S.xu && [2, 3, 4, 5].includes(S.xu.state),
  axis: (id) => L.noFault() && S.xu.fitted[id] === "1" && S.xu.axisFaults[id] === "0",
  idle: () => !!S.xu && S.xu.state === 0,
};
// Why GoTo, tracking or a sync is locked (homeOnly: Go home), as text; "" when it is not. Motus's setup lock first, the
// clock alone for an older Motus. The one helper for every refused start (bar, Point, Sync, Go home, Set home from solve).
export function lockText(homeOnly) {
  if (!S.xu) return "";
  if (homeOnly) return L.home() ? "" : t("lkHome");
  const k = { c: "bClock", s: "lkSite", h: "lkHome" }[S.xu.lock] || (L.clock() ? "" : "bClock");
  return k ? t(k) : "";
}

// Pub/sub between the page modules: "xu" (each poll), "link" (up/down), "lang", "page" (name), "site", "rows".
const subs = {};
export const on = (ev, fn) => (subs[ev] ||= []).push(fn);
export const emit = (ev, arg) => (subs[ev] || []).forEach((fn) => fn(arg));
// The pinned STOP's count: a sequence that ends in motion takes stopMark() first and sends nothing once stopped(mark)
// (a STOP pressed between its steps must not be followed by a GoTo); its waits end there too.
let stops = 0, stopAt = 0;
on("stop", () => { stops++; stopAt = Date.now(); if (askDone) answer(false); });
export const LINGER_MS = 2500; // after a STOP (or motion, a fault, a bar tap) a start waits this long: a panic second tap starts nothing
export const lingering = () => Date.now() - stopAt < LINGER_MS; // for starts outside the bar (the Align readiness list)
export const stopMark = () => stops;
export const stopped = (m) => m !== stops;

// One confirm box for the whole page. Resolves true on yes, false on the last button, STOP, Escape or another box over
// it. altLabel adds a middle button (resolves "alt", stacked) and then the last one (noLabel, default Cancel) resolves
// "no", so false is only an abort.
let askDone = null, askFrom = null; // askFrom: where the focus was, back there on close
export function ask(text, yesLabel, altLabel, noLabel) {
  if (askDone) askDone(false);
  $("askText").textContent = text;
  $("askYes").textContent = yesLabel || t("ok");
  $("askAlt").hidden = !altLabel;
  $("askAlt").textContent = altLabel || "";
  $("askNo").textContent = noLabel || t("cancel");
  $("askRow").className = altLabel ? "col" : "row";
  $("ask").hidden = false;
  tabbar.inert = true; // the box answers first; STOP above it stays live
  askFrom = document.activeElement;
  $("askNo").focus(); // keyboard and screen readers land in the box, on the safe answer
  emit("ask");
  return new Promise((res) => (askDone = res));
}
const tabbar = document.querySelector(".tabbar");
function answer(v) {
  $("ask").hidden = true;
  tabbar.inert = false;
  $("jobs").inert = false; // the banner is under the box too (jobs.js): lifted before the focus goes back to it
  if (askFrom && askFrom.isConnected && $("ask").contains(document.activeElement)) askFrom.focus({ preventScroll: true });
  askFrom = null;
  emit("ask");
  const d = askDone;
  askDone = null;
  if (d) d(v);
}
// Closes the box as Cancel would (its caller gets false): a question that no longer stands (prime.js).
export function closeAsk() {
  if (askDone) answer(false);
}
$("askYes").onclick = () => answer(true);
$("askAlt").onclick = () => answer("alt");
$("askNo").onclick = () => answer($("askAlt").hidden ? false : "no");
// Escape answers "no"; Tab stays inside the box (STOP above it stays live by touch, not by Tab).
document.addEventListener("keydown", (e) => {
  if (!askDone) return;
  if (e.key === "Escape") answer(false);
  else if (e.key === "Tab") {
    const b = [...$("ask").querySelectorAll("button")].filter((x) => !x.hidden);
    const i = b.indexOf(document.activeElement), n = b.length;
    e.preventDefault();
    b[i < 0 ? (e.shiftKey ? n - 1 : 0) : (i + (e.shiftKey ? n - 1 : 1)) % n].focus();
  }
});

// ---- Alert boxes: the outcome of what the user just did, at the top of the screen on every page ----
// Progress, states a poll repaints, hints and empty lists stay in their place; only a tap's own answer (or the end of a job
// it started) comes here, so a repaint never raises one. src names the subject and is shown first ("Motors: Saved."): a text
// key, or a ready text. One box per src: a new text replaces it, "" takes it away (the same action starts again). A failure
// stays until it is tapped away, at most NOTE_MAX of them: the oldest goes first. Beside them stands one success (ok), the
// newest; it leaves after NOTE_MS that count only while it can be read. While the confirm box asks, no alert shows: the
// ones up and the ones raised meanwhile come (back) with the answer.
const NOTE_MS = 5000, NOTE_MAX = 3;
const notes = new Map(); // src -> {box, ok}, oldest first
let noteTimer = 0;
export function notify(src, text, ok = false) {
  const drop = (k) => { if (notes.has(k)) notes.get(k).box.remove(); notes.delete(k); };
  drop(src);
  if (text) {
    const same = [...notes.keys()].filter((k) => notes.get(k).ok === ok);
    if (same.length >= (ok ? 1 : NOTE_MAX)) drop(same[0]);
    notes.set(src, { ok, box: el("div", { class: "card" + (ok ? " ok" : "") }, el("span", { class: "mk", "aria-hidden": "true" }, ok ? "✓" : "!"),
      el("p", null, el("b", null, t(src) + ":"), " " + text), el("button", { type: "button", "aria-label": t("close"), onclick: () => notify(src, "") }, "✕")) });
  }
  showNotes();
}
function showNotes() {
  const asking = !$("ask").hidden;
  $("alerts").hidden = asking;
  clearTimeout(noteTimer);
  if (asking) return;
  for (const n of notes.values()) if (!n.box.isConnected) { // two live regions: a failure interrupts, a success waits
    $(n.ok ? "alertsOk" : "alertsNo").prepend(n.box);
    $("alerts").scrollTop = 0;
  }
  const done = [...notes.keys()].find((k) => notes.get(k).ok);
  if (done && !document.hidden) noteTimer = setTimeout(() => notify(done, ""), NOTE_MS);
}
on("ask", showNotes);
document.addEventListener("visibilitychange", showNotes);

// ---- The end of a long job on Iris ----
// One rule for all: an end is said once, when this page started that run (runStart, once Iris accepted it) or saw it going
// (runSeen). runEnd() takes it from an answer that was asked for after that; no answer is no end (ask again), nor is a
// result with the id of the one before the run (was). own: the user's STOP or Cancel here ended it, so "stopped" is not news.
const runs = new Map(); // job -> {at, was, own}
export const runStart = (job, m = stops, was) => runs.set(job, { at: performance.now(), was, own: stopped(m) });
export const runSeen = (job, was) => { if (runs.has(job)) runs.get(job).was = was; else runStart(job, stops, was); }; // while it goes, the last result is the run before
export const runOpen = (job) => runs.has(job);
export const runOwn = (job, own = true) => { if (runs.has(job)) runs.get(job).own = own; };
export function runEnd(job, asked, id) { // asked: performance.now() before the request. The run ({own}), or null: not its end
  const r = runs.get(job);
  if (!r || asked < r.at || (id !== undefined && id === r.was)) return null;
  runs.delete(job);
  return r;
}
const STOP_ENDS = ["check", "af", "cal", "bench"]; // the docked STOP ends these; sessions, darks, stacks and updates run on
for (const ev of ["stop", "trackOff"]) on(ev, () => STOP_ENDS.forEach((job) => runOwn(job))); // trackOff: the bar's Stop tracking
// The user's Stop of what the camera does (a session, dark run, stack or sky test): Iris's answer.
export async function stopCam() {
  const jobs = ["light", "dark", "restack", "bench"];
  jobs.forEach((job) => runOwn(job));
  const r = await postJson("/api/cam/session", { stop: true });
  if (r.status !== 200) jobs.forEach((job) => runOwn(job, false));
  return r;
}

// Element builder: el("li", {class: "x", onclick}, "text", child). Text always as text nodes.
export function el(tag, attrs, ...kids) {
  const e = document.createElement(tag);
  for (const [k, v] of Object.entries(attrs || {})) {
    if (k.startsWith("on")) e[k] = v;
    else if (v !== false && v != null) e.setAttribute(k, v === true ? "" : v);
  }
  e.append(...kids.filter((k) => k != null));
  return e;
}

// <dl> rows from [[label, value, helpKey?], ...]. The same labels as last time only update the values, so the 1 Hz
// Status grid keeps its ? buttons (and their keyboard focus).
export function fillGrid(dl, rows) {
  const key = rows.map((r) => r[0] + "\u0001" + (r[2] || "")).join("\u0002");
  const dd = dl.querySelectorAll("dd");
  if (dl._rows === key && dd.length === rows.length) {
    rows.forEach((r, i) => { if (dd[i].textContent !== String(r[1])) dd[i].textContent = r[1]; });
    return;
  }
  dl._rows = key;
  dl.replaceChildren(...rows.flatMap(([k, v, h]) => [el("dt", h ? { "data-help": h } : null, k), el("dd", null, v)]));
}

// Sets an element's text without touching a ? button inside it (help.js appends one to headings and status fields).
export function setText(e, v) {
  const f = e.firstChild;
  if (f && f.nodeType === 3) {
    if (f.nodeValue !== v) f.nodeValue = v;
  } else e.prepend(v);
}

// The gain dropdowns' options (the OV5640's analog gain stops at x8): a stored or reported value between them, or above,
// shows as the nearest lower one.
export const gainOpt = (g) => [1, 2, 4, 8].reduce((a, x) => (x <= g ? x : a), 1);
export const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms)); // the one wait helper

// The screen stays on while a long job runs (keepAwake(key, true) ... keepAwake(key, false); one key per kind of job).
// The browser drops the lock when the page is hidden: it is asked again when the page shows. Silent where unsupported.
const holds = new Set();
let lock = null, asking = false;
async function grab() {
  if (!holds.size || lock || asking || document.hidden || !navigator.wakeLock) return;
  asking = true;
  try {
    const l = await navigator.wakeLock.request("screen");
    l.onrelease = () => { if (lock === l) lock = null; };
    lock = l;
    if (!holds.size) drop(); // the job ended while it was asked
  } catch (e) { /* refused (low battery, no gesture yet): the next change asks again */ }
  asking = false;
}
function drop() {
  const l = lock;
  lock = null;
  if (l) l.release().catch(() => {});
}
export function keepAwake(key, on) {
  if (on) holds.add(key);
  else holds.delete(key);
  if (holds.size) grab();
  else drop();
}
document.addEventListener("visibilitychange", grab);

// A run folder's name on the card (Iris's core/Nights). New form: "<target>_<exp>s_x<gain>_n<count>_<start>", the start a
// 14-digit UTC time or Snnnn (NT = no target, auto50s = an Auto session), its files named after it: <name>.jpg, .fits, .txt.
// Old form: "<HHMMSS|Snnnn>[_<target>]_<exp>s_x<gain>_n<count>", with stack.jpg, stack.fits and session.txt in it.
const NEW_RUN = /^([A-Za-z0-9-]+)_(auto)?[\d.]+s_x\d+_n\d+_(?:\d{14}|S\d{4})(?:-\d+)?$/;
export const runFile = (name, kind) => (NEW_RUN.test(name) ? name + "." + kind : { jpg: "stack.jpg", fits: "stack.fits", txt: "session.txt" }[kind]);
export const runAuto = (name) => !!(NEW_RUN.exec(name || "") || [])[2]; // an Auto session's folder says so
export function runTarget(name) { // "" for none
  const m = NEW_RUN.exec(name || "");
  if (m) return m[1] === "NT" ? "" : m[1];
  const p = (name || "").split("_");
  return p.length > 4 ? p.slice(1, -3).join("_") : "";
}
export const fmtDeg = (d, n = 1) => (d == null || isNaN(d) ? "-" : d.toFixed(n) + "°");

function timeoutSignal(ms, also) {
  if (!also && AbortSignal.timeout) return AbortSignal.timeout(ms);
  const c = new AbortController(); // older Safari, or the caller's own signal too
  setTimeout(() => c.abort(), ms);
  if (also && also.aborted) c.abort();
  else if (also) also.addEventListener("abort", () => c.abort(), { once: true });
  return c.signal;
}
// At most 2 API requests in flight, the rest queue (FIFO). Iris's httpd has 8 sockets and closes the least recently used
// one; when it had 5, the WebSocket, which only receives pushes, was closed ~1 s after 8 parallel GETs (the Camera page
// opens with ~7). A stop or cancel POST and the lease-renewing status GETs (?run=, ?centre=) never wait behind slow
// ones: they go first and may use a 3rd slot, a stop or cancel ahead of the lease GETs. Worst case
// 5 sockets: WebSocket + 2 normal + 1 urgent + 1 long. The live view (GET /stream, one more held socket on the same
// server) lowers the 2 to 1 while it runs (liveView): WebSocket + stream + 1 normal + 1 urgent + 1 long = 5; the other 3
// are for file links, uploads and a second, watching phone. A slot frees when the headers
// arrive (the caller reads a small body after), or, with fetchApi's `read`, once the body is read. Long transfers
// (opts.long: a stack picture, the Images viewer and its card listings and deletes) have a lane of their own, one at a
// time, outside those slots, so they never starve the pollers; STOP and leaving the page abort them, a delete excepted.
let maxFlight = 2;
export function liveView(on) { // the stream holds a socket: one request fewer in flight
  maxFlight = on ? 1 : 2;
  pump();
}
const queues = { urgent: [], normal: [], long: [] };
let inFlight = 0, longBusy = false;
const longs = new Set(); // the long lane's AbortControllers, queued or running
const abortLongs = () => { longs.forEach((c) => c.abort()); longs.clear(); };
on("stop", abortLongs);
on("page", abortLongs);
const isStop = (o) => o && typeof o.body === "string" && /"(stop|cancel)":true/.test(o.body);
function pump() {
  if (!longBusy && queues.long.length) {
    longBusy = true;
    queues.long.shift()();
  }
  for (;;) {
    const q = inFlight <= maxFlight && queues.urgent.length ? queues.urgent : inFlight < maxFlight ? queues.normal : null;
    if (!q || !q.length) return;
    inFlight++;
    q.shift()();
  }
}
const done = (o) => {
  if (o && o.long) longBusy = false;
  else inFlight--;
  pump();
};
// A request that waited `ms` for its slot is dropped with a timeout error (a slow Iris would otherwise pile up the
// pollers' GETs and hold a Start or a setting behind them).
const slot = (url, o, ms) => new Promise((go, fail) => {
  const q = o && o.long ? queues.long : isStop(o) || /[?&](run|centre)=/.test(url) ? queues.urgent : queues.normal;
  const t = setTimeout(() => {
    const i = q.indexOf(start);
    if (i >= 0) q.splice(i, 1);
    fail(new DOMException("queued too long", "TimeoutError"));
  }, ms);
  const start = () => { clearTimeout(t); go(); };
  if (isStop(o)) q.unshift(start);
  else q.push(start);
  pump();
});

// Every request waits at most 8 s for its slot (a long one: its own timeout) and gets 8 s once it goes out (20 s for an
// image, `img=1`; opts.ms sets another; the timer also covers the body); opts.signal aborts it too. read(r), when
// given, reads the body inside the slot and its result is returned instead of the response. A thrown error (timeout,
// abort, link down) reaches the caller. Iris checks Host against its live IPs, republished within ~50 ms of a
// WiFi change: a 403 right after joining a hotspot is retried once.
export async function fetchApi(url, opts, read) {
  const ms = (opts && opts.ms) || (/[?&]img=1/.test(url) ? 20000 : 8000);
  const lane = opts && opts.long ? new AbortController() : null;
  const onAbort = () => lane.abort();
  if (lane && opts.method !== "POST") longs.add(lane); // a POST (an Images delete) runs to its end: STOP does not cut it
  if (lane && opts.signal && opts.signal.aborted) lane.abort();
  else if (lane && opts.signal) opts.signal.addEventListener("abort", onAbort, { once: true });
  const signal = lane ? lane.signal : opts && opts.signal;
  let slotted = false;
  try {
    await slot(url, opts, lane ? ms : 8000);
    slotted = true;
    if (lane && lane.signal.aborted) throw new DOMException("aborted", "AbortError"); // STOP or a page change while queued
    // X-OAC-Id: this phone, for Iris's one-controlling-phone rule (pid.js); same origin, so no preflight.
    const go = () => fetch(url, { ...opts, headers: { ...(opts && opts.headers), "X-OAC-Id": pid }, signal: timeoutSignal(ms, signal) });
    let r = await go();
    if (r.status === 403) {
      await sleep(500);
      r = await go();
    }
    return read ? await read(r) : r;
  } finally {
    if (lane) {
      longs.delete(lane);
      if (opts.signal) opts.signal.removeEventListener("abort", onAbort);
    }
    if (slotted) done(opts);
  }
}
// A picture through the limiter: a blob URL (the caller revokes it), or null for any answer but 200 (a 204: none yet).
// long: the long lane (a stack or a full-size view), else a normal slot (a Frame preview).
export async function fetchBlob(url, ms, signal, long) {
  return fetchApi(url, { cache: "no-store", ms, signal, long }, async (r) => r.status === 200 ? URL.createObjectURL(await r.blob()) : null);
}
// GET -> JSON or null.
export async function getJson(url) {
  try {
    const r = await fetchApi(url, { cache: "no-store" });
    return r.ok ? await r.json() : null;
  } catch (e) {
    return null;
  }
}
// Which Frame presets pairs (the list's, or {exp, gain}) lack a master dark, and how long they take: {todo, skip,
// secs}, or null. The card is read by Iris's own task: this phone's check gets its own seq (another phone's check
// waits its turn) and its answer is read back by it. (ses.js, camset.js, point.js)
export async function darkCheck(pair) {
  const r = await postJson("/api/cam/darks", pair ? { check: true, ...pair } : { check: true });
  if (r.status !== 202 || !r.j.seq) return null;
  for (let i = 0; i < 40; i++) {
    await sleep(250);
    const d = await getJson("/api/cam/darks?chk=" + r.j.seq);
    if (d && d.chk && d.chk.seq === r.j.seq) return d.chk;
  }
  return null;
}

// Told about each POST: fn(url, done) before it goes (done false) and once it answered or failed (done true).
// push.js holds that route's pushes meanwhile, so a frame built before the change cannot overwrite the fresher state.
const postHooks = [];
export const onPost = (fn) => postHooks.push(fn);
// POST JSON -> {status, j} (status 0: no reply).
export async function postJson(url, body) {
  postHooks.forEach((fn) => fn(url, false));
  try {
    const r = await fetchApi(url, { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify(body) });
    return { status: r.status, j: await r.json().catch(() => ({})) };
  } catch (e) {
    return { status: 0, j: { error: "network" } };
  } finally {
    postHooks.forEach((fn) => fn(url, true));
  }
}

// Own picker instead of the native <select> sheet (iOS draws that one in system colours, a white sheet in the night
// theme; CSS cannot restyle it). Each <select> stays in the DOM, hidden, as the value store: .value, .selectedIndex,
// options added or renamed later, .disabled and the "change" event all keep working. A button in front of it shows the
// current text and opens one bottom sheet (listbox: 44 px rows, the current one marked, arrows / Home / End / Enter /
// Escape, typing a name jumps to it, the phone's Back gesture closes it, focus back on the button). A select with an
// aria-label but no <label> takes its name from that.
let pickN = 0, pk = null, pkOpen = null; // pk: the sheet's elements, built on first use; pkOpen: {sel, btn} while open
let pkType = "", pkTypeAt = 0; // typeahead: what was typed, when the last key came
let pkBack = false; // a history.back() of ours is in flight: its popstate is not a Back gesture and closes nothing
let pkDown = false, pkLate = false; // a finger is down on the list; a re-render waits for it (a tap on a replaced row gives no click)

function pickBuild() {
  const title = el("div", { id: "pickTitle" });
  const list = el("ul", { id: "pickList", role: "listbox", "aria-labelledby": "pickTitle" });
  const root = el("div", { id: "pick", hidden: true },
    el("div", { id: "pickBack", onclick: () => pickClose(true) }),
    el("div", { id: "pickPanel", role: "dialog", "aria-labelledby": "pickTitle" }, title, list));
  list.onclick = (ev) => {
    const li = ev.target.closest("li");
    if (li) pickChoose([...list.children].indexOf(li));
  };
  document.body.append(root);
  // A tap on the dock (STOP) or anywhere outside closes it and still goes through; the backdrop's own tap only closes.
  document.addEventListener("pointerdown", (ev) => {
    if (pkOpen && !root.contains(ev.target)) pickAway();
    else if (list.contains(ev.target)) pkDown = true;
  }, true);
  const up = () => { // after the click that follows, so a tapped row is still there for it
    pkDown = false;
    setTimeout(() => { if (pkLate && pkOpen) pickRender(false); pkLate = false; });
  };
  document.addEventListener("pointerup", up, true);
  document.addEventListener("pointercancel", up, true);
  document.addEventListener("keydown", (ev) => {
    if (!pkOpen || ev.altKey || ev.ctrlKey || ev.metaKey) return;
    const items = [...list.children], at = items.indexOf(document.activeElement);
    const next = (from, d) => {
      for (let k = from + d; k >= 0 && k < items.length; k += d) if (items[k].getAttribute("aria-disabled") !== "true") return k;
      return from;
    };
    const go = (k) => { if (items[k]) items[k].focus(); ev.preventDefault(); };
    if (ev.key === "Escape") pickClose(true);
    else if (ev.key === "Tab") pickClose(true); // on to the next control, like the native menu
    else if (ev.key === "ArrowDown") go(next(at, 1));
    else if (ev.key === "ArrowUp") go(next(at < 0 ? items.length : at, -1));
    else if (ev.key === "Home") go(next(-1, 1));
    else if (ev.key === "End") go(next(items.length, -1));
    else if (ev.key.length === 1 && ev.key !== " ") { // typeahead: the next enabled row starting with what was typed
      const now = Date.now(), q = (now - pkTypeAt > 800 ? "" : pkType) + ev.key.toLowerCase();
      pkType = q;
      pkTypeAt = now;
      const n = items.length, from = Math.max(at, 0) + (q.length === 1 ? 1 : 0);
      for (let k = 0; k < n; k++) {
        const li = items[(from + k) % n];
        if (li.getAttribute("aria-disabled") !== "true" && li.textContent.toLowerCase().startsWith(q)) { li.focus(); break; }
      }
      ev.preventDefault();
    } else if (ev.key === " ") ev.preventDefault(); // chosen on keyup: a Space chosen on keydown would click the trigger it returns to
    else if (ev.key === "Enter" && at >= 0 && !ev.repeat) { ev.preventDefault(); pickChoose(at); }
  });
  document.addEventListener("keyup", (ev) => {
    if (pkOpen && ev.key === " " && pk.list.contains(document.activeElement)) pickChoose([...pk.list.children].indexOf(document.activeElement));
  });
  // The Back gesture closes it: the open sheet owns one history entry (same URL). Every other close takes the entry
  // off again with history.back() (while it is still the current one) and swallows that popstate, so one Back always
  // does something. A page change has pushed its own entry: the stale one is skipped when Back lands on it.
  addEventListener("popstate", (ev) => {
    if (pkBack) pkBack = false;
    else if (pkOpen) pickClose(true, false);
    else if (ev.state && ev.state.pk) history.back();
  });
  on("page", pickAway);
  on("ask", pickAway);
  return { root, title, list };
}

function pickRender(focusFirst) {
  const { sel } = pkOpen, i = sel.selectedIndex, items = [...pk.list.children];
  const was = items.indexOf(document.activeElement);
  pk.title.textContent = sel._pkName() || sel.options[i]?.text || "–"; // never empty: the dialog and the list are named by it
  pk.list.replaceChildren(...[...sel.options].map((o, k) => el("li", {
    role: "option", tabindex: -1, class: k === i ? "on" : null, "aria-selected": String(k === i), "aria-disabled": o.disabled ? "true" : null,
  }, o.text)));
  const li = pk.list.children[focusFirst || was < 0 ? (i < 0 ? 0 : i) : was];
  if (!li) return;
  li.focus({ preventScroll: true });
  pk.list.scrollTop = li.offsetTop - (pk.list.clientHeight - li.offsetHeight) / 2;
}

function pickOpen(sel, btn) {
  pk ||= pickBuild();
  pickClose(false);
  // Nothing to push while our own back is in flight (the sheet then has no Back gesture, but works).
  const entry = !pkBack;
  if (entry && !(history.state && history.state.pk)) history.pushState({ pk: 1 }, "");
  pkOpen = { sel, btn, entry };
  btn.setAttribute("aria-expanded", "true");
  pk.root.hidden = false;
  pickRender(true);
}

// Closed by a tap elsewhere, a page change or a confirm box: the tap may still navigate (its click comes after this), and a
// history.back() before that would undo it. So the entry goes only later, and only if it is still the current one.
function pickAway() {
  pickClose(false, false);
  setTimeout(() => {
    if (pkOpen || !(history.state && history.state.pk)) return;
    pkBack = true;
    setTimeout(() => { pkBack = false; }, 1000);
    history.back();
  }, 400);
}

function pickClose(refocus, leave = true) { // leave: also drop the history entry (not when the Back gesture already did)
  if (!pkOpen) return;
  const { btn, entry } = pkOpen;
  pkOpen = null;
  pkType = "";
  if (leave && entry && history.state && history.state.pk) {
    pkBack = true;
    setTimeout(() => { pkBack = false; }, 1000); // no popstate came: do not swallow a real Back later
    history.back();
  }
  btn.setAttribute("aria-expanded", "false");
  pk.root.hidden = true;
  if (refocus && btn.isConnected) btn.focus({ preventScroll: true });
}

function pickChoose(k) {
  const { sel } = pkOpen, o = sel.options[k];
  if (!o || o.disabled) return;
  pickClose(true); // before the handlers run: one that opens the confirm box or moves the focus wins
  if (k === sel.selectedIndex) return;
  sel.selectedIndex = k;
  sel.dispatchEvent(new Event("input", { bubbles: true }));
  sel.dispatchEvent(new Event("change", { bubbles: true }));
}

function pickEnhance(sel) {
  const n = ++pickN, span = sel.closest("label") && sel.closest("label").querySelector("span");
  sel._pkName = () => sel.getAttribute("aria-label") || (span ? span.textContent : ""); // the sheet's title
  const val = el("span", { class: "pv" });
  const btn = el("button", { type: "button", class: "pickbtn " + sel.className, id: "pk" + n, "aria-haspopup": "listbox", "aria-expanded": "false" }, val);
  if (span) { span.id ||= "pl" + n; btn.setAttribute("aria-labelledby", span.id + " pk" + n); } // a label click opens it too (first control in the label)
  btn.onclick = () => {
    if (btn.getAttribute("aria-disabled") === "true") return;
    if (pkOpen && pkOpen.sel === sel) pickClose(true);
    else pickOpen(sel, btn);
  };
  sel.before(btn);
  sel.classList.add("pickv");
  const sync = () => { // the button follows the select; nothing changes (and an open sheet is not rebuilt) unless the select did
    const o = [...sel.options], i = sel.selectedIndex;
    const sig = [i, sel.disabled, sel.getAttribute("aria-label"), ...o.map((x) => x.value + "\u0001" + x.text + "\u0001" + x.disabled)].join("\u0002");
    if (sig === sel._pk) return;
    sel._pk = sig;
    val.textContent = i < 0 ? "–" : o[i].text;
    btn.setAttribute("aria-disabled", String(sel.disabled || !o.length)); // not [disabled]: that would drop the keyboard focus (language load)
    if (!span && sel.getAttribute("aria-label")) btn.setAttribute("aria-label", sel.getAttribute("aria-label") + ": " + val.textContent);
    if (pkOpen && pkOpen.sel === sel) { if (btn.getAttribute("aria-disabled") === "true") pickClose(false); else if (pkDown) pkLate = true; else pickRender(false); }
  };
  for (const p of ["value", "selectedIndex"]) { // set from code: no event, no mutation, so the setters tell the button
    const d = Object.getOwnPropertyDescriptor(HTMLSelectElement.prototype, p);
    Object.defineProperty(sel, p, { configurable: true, get() { return d.get.call(this); }, set(v) { d.set.call(this, v); sync(); } });
  }
  new MutationObserver(sync).observe(sel, { childList: true, subtree: true, characterData: true, attributes: true, attributeFilter: ["disabled", "selected", "label", "value", "aria-label"] });
  sel.addEventListener("change", sync);
  sync();
}
// Every select on the page, now and later (setup.js builds its choice rows as selects); an open sheet's select that leaves the page closes it.
const pickScan = (n) => { for (const s of n.tagName === "SELECT" ? [n] : n.querySelectorAll("select")) if (!s.classList.contains("pickv")) pickEnhance(s); };
new MutationObserver((recs) => {
  for (const r of recs) for (const n of r.addedNodes) if (n.nodeType === 1) pickScan(n);
  if (pkOpen && !pkOpen.sel.isConnected) pickAway();
}).observe(document.body, { subtree: true, childList: true });
pickScan(document.body);
