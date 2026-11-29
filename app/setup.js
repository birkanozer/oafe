// Settings > Setup (clock, site through the GitHub Pages hop or typed, Polar alt) and the firmware settings rows (:XC).
import { t, getLang } from "./text.js";
import { link, send } from "./lx.js";
import { $, S, on, emit, ask, el, fillGrid, fmtDeg } from "./ui.js";
import { pad } from "./astro.js";

// The location hop (pages/loc.html, design section 8). Only messages from this origin, from the window we opened, count.
const HOP_URL = "https://birkanozer.github.io/oae-firmware/loc.html";
const HOP_ORIGIN = "https://birkanozer.github.io";
let hopWin = null, pending = null; // pending: {lat, lon, alt, acc, src} waiting for the user's Apply
let sub = "setup";

// ---- sub-pages ----
function showSub(name) {
  sub = name;
  for (const d of document.querySelectorAll("section[data-page=settings] > div[data-sub]")) d.hidden = d.dataset.sub !== name;
  for (const b of $("setTabs").children) b.classList.toggle("on", b.dataset.sub === name);
  emit("sub", name);
  renderSetup();
}
for (const b of $("setTabs").children) b.onclick = () => showSub(b.dataset.sub);

// ---- Setup ----
function phoneAlt() {
  try {
    const v = parseFloat(localStorage.getItem("oae-alt"));
    return isNaN(v) ? null : v;
  } catch (e) {
    return null;
  }
}
function renderSetup() {
  if (S.page !== "settings" || sub !== "setup") return;
  const now = new Date(), s = S.site;
  const local = S.utcOff === null ? "-" : new Date(now.getTime() + S.utcOff * 3600e3).toISOString().replace("T", " ").slice(0, 19);
  const clock = !S.xu ? "-" : !(S.xu.date && S.xu.time) ? t("suClockUnset") : S.clockOff ? t("bClockOff", Math.round(S.clockOff)) : t("suClockOk");
  const alt = phoneAlt();
  fillGrid($("suGrid"), [
    [t("suClock"), clock], [t("localTime"), local],
    [t("suUtcOff"), S.utcOff === null ? "-" : (S.utcOff >= 0 ? "+" : "") + S.utcOff + " h"],
    [t("suLat"), s ? fmtDeg(s.lat, 2) : "-"], [t("suPolar"), s ? fmtDeg(Math.abs(s.lat), 1) : "-"],
    [t("suLon"), s ? fmtDeg(s.lonEast, 2) : "-"], [t("suElev"), alt === null ? "-" : Math.round(alt) + " m"],
  ]);
  $("suTime").disabled = $("suYes").disabled = !link.up;
  $("suConfirm").hidden = !pending;
  if (pending) {
    const p = pending;
    $("suAsk").textContent = t("suAsk", p.lat.toFixed(4), p.lon.toFixed(4)) +
      (p.alt != null ? " " + t("suAskAlt", Math.round(p.alt)) : "") + (p.acc != null ? " " + t("suAskAcc", Math.round(p.acc)) : "") +
      (S.xu && S.xu.synced ? " " + t("clearsSync") : "");
  }
}

$("suTime").onclick = async () => {
  if (S.xu && S.xu.synced && !(await ask(t("askClock"), t("suPushTime")))) return; // :SG/:SC/:SL clear a Sync
  emit("pushTime");
};

// Degrees -> ":St+41*01#" / ":Sg-028*59#" (the wire's longitude is west-positive). Rounded to the arc-minute.
function dm(v, w) {
  let a = Math.round(Math.abs(v) * 60);
  return pad(Math.floor(a / 60), w) + "*" + pad(a % 60);
}
async function applySite(p) {
  const a = await send(":St" + (p.lat < 0 ? "-" : "+") + dm(p.lat, 2) + "#");
  const b = await send(":Sg" + (p.lon > 0 ? "-" : "+") + dm(p.lon, 3) + "#");
  $("suMsg").textContent = a === "1" && b === "1" ? t("suApplied") : t("refused");
  if (p.alt != null) try { localStorage.setItem("oae-alt", String(p.alt)); } catch (e) { /* not kept */ }
  emit("siteChanged");
}
$("suYes").onclick = async () => {
  const p = pending;
  pending = null;
  renderSetup();
  if (p) await applySite(p);
};
$("suNo").onclick = () => {
  pending = null;
  renderSetup();
};

function offer(p) {
  const ok = p && p.lat >= -90 && p.lat <= 90 && p.lon >= -180 && p.lon <= 180;
  if (!ok) return void ($("suMsg").textContent = t("suBad"));
  pending = {
    lat: p.lat, lon: p.lon, alt: p.alt >= -500 && p.alt <= 9000 ? p.alt : null, acc: p.acc >= 0 && p.acc < 1e6 ? p.acc : null,
  };
  $("suMsg").textContent = "";
  if (location.hash !== "#settings") location.hash = "#settings";
  showSub("setup");
}

$("suSite").onsubmit = (e) => {
  e.preventDefault();
  offer({ lat: parseCoord($("suLat").value, "NS"), lon: parseCoord($("suLon").value, "EW") });
};
// "41.0082", "41 0 29", "41°00'29\" N", "28.97 E", "-73.98"; a trailing S or W makes it negative.
function parseCoord(text, hemis) {
  let s = String(text).trim().toUpperCase();
  let sign = 1;
  if (s.endsWith(hemis[1])) sign = -1;
  if (s.endsWith(hemis[0]) || s.endsWith(hemis[1])) s = s.slice(0, -1).trim();
  if (s.startsWith("-")) { sign = -sign; s = s.slice(1); }
  const parts = s.replace(/[°'"′″:,]+/g, " ").trim().split(/\s+/).map(Number);
  if (!parts.length || parts.length > 3 || parts.some((x) => isNaN(x)) || parts.slice(1).some((x) => x >= 60)) return NaN;
  return sign * (parts[0] + (parts[1] || 0) / 60 + (parts[2] || 0) / 3600);
}

// "Use phone location": open the hop in a window (it posts the fix back), or in this tab when popups are blocked (it
// comes back with #loc=). Opened synchronously in the click, without noopener, so window.opener reaches us.
// A fresh nonce per request, kept in localStorage (the #loc= return may land in another tab) and used once.
const NONCE = "oae-loc-nonce";
function takeNonce(n) {
  let want = null;
  try {
    want = localStorage.getItem(NONCE);
    if (want && n === want) localStorage.removeItem(NONCE);
  } catch (e) { /* storage blocked: no reply can match */ }
  return !!want && n === want;
}
$("suLoc").onclick = () => {
  const n = Array.from(crypto.getRandomValues(new Uint8Array(16)), (b) => b.toString(16).padStart(2, "0")).join("");
  try { localStorage.setItem(NONCE, n); } catch (e) { /* the reply will be refused */ }
  const url = HOP_URL + "?r=" + encodeURIComponent(location.origin + location.pathname) + "&n=" + n;
  hopWin = window.open(url, "oae-loc");
  if (!hopWin) location.href = url;
};
addEventListener("message", (ev) => {
  if (ev.origin !== HOP_ORIGIN || !hopWin || ev.source !== hopWin) return;
  const d = ev.data;
  if (!d || d.type !== "oae-loc" || !takeNonce(d.nonce)) return;
  offer({ lat: +d.lat, lon: +d.lon, alt: d.alt == null ? null : +d.alt, acc: d.acc == null ? null : +d.acc });
});
// Back from the hop in this tab: #loc=<lat>,<lon>,<alt>,<acc>,<time>,<nonce>. Taken before the router (this module's
// listener is registered first), then replaced by #settings. A reply without our nonce is dropped.
function takeLocHash() {
  if (!location.hash.startsWith("#loc=")) return;
  const f = location.hash.slice(5).split(",");
  const [lat, lon, alt, acc] = f.slice(0, 4).map((x) => (x === "" ? NaN : Number(x)));
  history.replaceState(null, "", location.pathname + "#settings");
  if (takeNonce(f[5]) && !isNaN(lat) && !isNaN(lon)) setTimeout(() => offer({ lat, lon, alt: isNaN(alt) ? null : alt, acc: isNaN(acc) ? null : acc }));
}
takeLocHash();
addEventListener("hashchange", takeLocHash);

// ---- firmware settings rows (:XCN#, :XCL<id>#, :XCS<id>,<v>#) ----
// <id>,<type>,<min>,<max>,<def>,<value>,<group>,<key>,<unit>|<label EN>|<label TR>|<choices EN>|<choices TR>
function parseRow(s) {
  const p = (s || "").split("|"), h = p[0].split(",");
  if (p.length < 5 || h.length < 9 || !"EIB".includes(h[1])) return null;
  return {
    id: +h[0], type: h[1], min: +h[2], max: +h[3], def: +h[4], value: +h[5], group: h[6], key: h[7], unit: h[8],
    label: [p[1], p[2]], choices: [p[3] ? p[3].split("/") : [], p[4] ? p[4].split("/") : []],
  };
}
async function loadRows() {
  const n = parseInt(await send(":XCN#"), 10);
  const rows = [];
  for (let id = 0; id < (n > 0 && n < 100 ? n : 0); id++) {
    const r = parseRow(await send(":XCL" + id + "#"));
    if (r) rows.push(r);
  }
  S.rows = rows;
  emit("rows");
  renderRows();
}
function renderRows() {
  const tr = getLang() === "tr" ? 1 : 0;
  for (const [g, box] of [["S", "rowsS"], ["N", "rowsN"]])
    $(box).replaceChildren(...S.rows.filter((r) => r.group === g).map((r) => {
      let input;
      if (r.type === "I") {
        input = el("input", { type: "number", inputmode: "numeric", min: r.min, max: r.max, value: r.value });
        input.onchange = () => setRow(r, input);
      } else {
        const words = r.choices[tr].length ? r.choices[tr] : r.choices[0];
        input = el("select", null, ...words.map((w, i) => el("option", { value: r.min + i, selected: r.min + i === r.value }, w)));
        input.onchange = () => setRow(r, input);
      }
      return el("label", null, el("span", null, r.label[tr] + (r.unit ? " (" + r.unit + ")" : "")), input);
    }));
}
async function setRow(r, input) {
  const v = parseInt(input.value, 10);
  const ok = v >= r.min && v <= r.max && (await send(":XCS" + r.id + "," + v + "#")) === "1";
  const back = parseInt(await send(":XCG" + r.id + "#"), 10);
  if (!isNaN(back)) r.value = back;
  input.value = r.value;
  $(r.group === "N" ? "netMsg" : "rowsMsg").textContent = ok ? t("savedRow") : t("refusedRow", r.min, r.max);
  emit("rows");
}

on("linkUp", loadRows);
on("site", renderSetup);
on("xu", renderSetup);
on("lang", () => { renderRows(); renderSetup(); });
on("page", (p) => {
  if (p !== "settings") return;
  showSub(sub);
  if (link.up && !S.rows.length) loadRows();
});
setInterval(renderSetup, 1000);
