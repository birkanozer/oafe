// Shared page state, small DOM helpers and the confirm box.
import { t } from "./text.js";

export const $ = (id) => document.getElementById(id);

// Mount state from the polls. xu: parsed :XU# (null until read). site: from :Gt#/:Gg# (lonEast east-positive).
export const S = {
  xu: null, xuAt: 0, ra: null, dec: null, site: null, utcOff: null, rows: [], steps: [], info: null,
  clockOff: 0, page: "status",
};

// :XU# -> object (docs/lx200-extensions.md); null when the reply is not one.
export function parseXu(s) {
  const f = (s || "").split(",");
  if (f.length < 12) return null;
  const b = (i) => f[i] === "1";
  return {
    state: +f[0], date: b(1), time: b(2), synced: b(3), rebooted: b(4), low: b(5), fault: +f[6], axisFaults: f[7],
    fitted: f[8], target: b(9), tgtRa: +f[10], tgtDec: +f[11],
    unsaved: b(12), // v0.18 Drive: a settings change waits for the flash write (absent from older Drives: false)
  };
}

// The LCD's locks, from :XU (docs/lx200-extensions.md "The LCD's locks").
export const L = {
  clock: () => !!S.xu && S.xu.date && S.xu.time,
  noFault: () => !!S.xu && S.xu.fault === 0 && S.xu.state !== 7,
  goto: () => L.clock() && L.noFault(),
  moving: () => !!S.xu && [2, 3, 4, 5].includes(S.xu.state),
  axis: (id) => L.noFault() && S.xu.fitted[id] === "1" && S.xu.axisFaults[id] === "0",
  idle: () => !!S.xu && S.xu.state === 0,
};

// Pub/sub between the page modules: "xu" (each poll), "link" (up/down), "lang", "page" (name), "site", "rows".
const subs = {};
export const on = (ev, fn) => (subs[ev] ||= []).push(fn);
export const emit = (ev, arg) => (subs[ev] || []).forEach((fn) => fn(arg));
// The pinned STOP's count: a sequence that ends in motion takes stopMark() first and sends nothing once stopped(mark)
// (a STOP pressed between its steps must not be followed by a GoTo); its waits end there too.
let stops = 0;
on("stop", () => { stops++; if (askDone) answer(false); });
export const stopMark = () => stops;
export const stopped = (m) => m !== stops;

// One confirm box for the whole page. Resolves true on yes.
let askDone = null;
export function ask(text, yesLabel) {
  if (askDone) askDone(false);
  $("askText").textContent = text;
  $("askYes").textContent = yesLabel || t("ok");
  $("ask").hidden = false;
  tabbar.inert = true; // the box answers first; STOP above it stays live
  return new Promise((res) => (askDone = res));
}
const tabbar = document.querySelector(".tabbar");
function answer(v) {
  $("ask").hidden = true;
  tabbar.inert = false;
  const d = askDone;
  askDone = null;
  if (d) d(v);
}
$("askYes").onclick = () => answer(true);
$("askNo").onclick = () => answer(false);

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

export const fmtDeg = (d, n = 1) => (d == null || isNaN(d) ? "-" : d.toFixed(n) + "°");

function timeoutSignal(ms) {
  if (AbortSignal.timeout) return AbortSignal.timeout(ms);
  const c = new AbortController(); // older Safari
  setTimeout(() => c.abort(), ms);
  return c.signal;
}
// Every request gets 8 s; a thrown error (timeout, link down) reaches the caller. The bridge checks Host against its live
// IPs, republished within ~50 ms of a WiFi change: a 403 right after joining a hotspot is retried once.
export async function fetchApi(url, opts) {
  const r = await fetch(url, { ...opts, signal: timeoutSignal(8000) });
  if (r.status !== 403) return r;
  await new Promise((ok) => setTimeout(ok, 500));
  return fetch(url, { ...opts, signal: timeoutSignal(8000) });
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
