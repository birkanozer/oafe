// Settings > Setup (clock, site through the GitHub Pages hop or typed, Polar alt) and the firmware settings rows (:XC).
import { t, getLang, TEXT } from "./text.js";
import { link, send } from "./lx.js";
import { $, S, on, emit, ask, el, fillGrid, fmtDeg } from "./ui.js";
import { pad } from "./astro.js";

// The location hop (pages/loc.html, design section 8). Only messages from this origin, from the window we opened, count.
const HOP_URL = "https://birkanozer.github.io/oafe/loc.html";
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
    [t("suClock"), clock, "help_suClock"], [t("localTime"), local, "help_localTime"],
    [t("suUtcOff"), S.utcOff === null ? "-" : (S.utcOff >= 0 ? "+" : "") + S.utcOff + " h", "help_suUtcOff"],
    [t("suLat"), s ? fmtDeg(s.lat, 2) : "-", "help_suLat"], [t("suPolar"), s ? fmtDeg(Math.abs(s.lat), 1) : "-", "help_suPolar"],
    [t("suLon"), s ? fmtDeg(s.lonEast, 2) : "-", "help_suLon"], [t("suElev"), alt === null ? "-" : Math.round(alt) + " m", "help_suElev"],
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
// The site to the Drive (lon east-positive): true when both halves were taken.
async function sendSite(lat, lon) {
  const a = await send(":St" + (lat < 0 ? "-" : "+") + dm(lat, 2) + "#");
  const b = await send(":Sg" + (lon > 0 ? "-" : "+") + dm(lon, 3) + "#");
  return a === "1" && b === "1";
}
// One tap from the "Set the site first" banner (the LCD's one-click SET SITE): the Drive's own stored site, read by
// :Gt/:Gg, sent back so it counts since this boot. The phone's full-precision copy (oae-site) is left as it is.
export async function confirmSite() {
  const s = S.site;
  if (!s) return false;
  if (S.xu && S.xu.synced && !(await ask(t("clearsSync"), t("lkSiteUse", fmtDeg(s.lat, 2), fmtDeg(s.lonEast, 2))))) return true;
  return sendSite(s.lat, s.lonEast);
}
async function applySite(p) {
  const ok = await sendSite(p.lat, p.lon);
  $("suMsg").textContent = ok ? t("suApplied") : t("refused");
  try { // full precision for the plane look angles (the mount keeps whole arc-minutes)
    localStorage.setItem("oae-site", JSON.stringify({ lat: p.lat, lon: p.lon }));
    if (p.alt != null) localStorage.setItem("oae-alt", String(p.alt));
  } catch (e) { /* not kept */ }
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
// "41.0082", "41,0082", "41 0 29", "41°00'29\" N", "28.97 E", "-73.98"; a trailing S or W makes it negative. A comma
// between two digits is a decimal comma when it is the only comma (phones in tr/fr/de/es type one); "41,0,29" stays fields.
function parseCoord(text, hemis) {
  let s = String(text).trim().toUpperCase();
  if (s.split(",").length === 2) s = s.replace(/(\d),(\d)/, "$1.$2");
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
// <id>,<type>,<min>,<max>,<def>,<value>,<group>,<key>,<unit>|<label EN>|<label TR>|<choices EN>|<choices TR>|<decimals>
function parseRow(s) {
  const p = (s || "").split("|"), h = p[0].split(",");
  if (p.length < 5 || h.length < 9 || !"EIB".includes(h[1])) return null;
  return {
    id: +h[0], type: h[1], min: +h[2], max: +h[3], def: +h[4], value: +h[5], group: h[6], key: h[7], unit: h[8],
    label: [p[1], p[2]], choices: [p[3] ? p[3].split("/") : [], p[4] ? p[4].split("/") : []], dec: +(p[5] || 0) || 0,
  };
}
const scale = (r) => 10 ** r.dec; // an I row's value is digits / 10^dec of its unit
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
// The help text of a table row: help_<key>, else the motor text of its kind (rasteps and decsteps share help_mot_steps).
const kind = (r) => r.key.replace(/^(ra|dec|az|alt)/, "");
const rowHelp = (r) => ("help_" + r.key in TEXT.en ? "help_" + r.key : "help_mot_" + kind(r));
// A row's name and choice words: English from the firmware table; any other language from its own file (row_<key> or
// the axis plus row_mot_<kind>, opt_<key> or opt_mot_<kind>, same scheme as the help texts), else the firmware's English.
function rowWords(r) {
  const own = getLang() === "en" ? {} : TEXT[getLang()];
  const opt = own["opt_" + r.key] ?? own["opt_mot_" + kind(r)];
  const mot = own["row_mot_" + kind(r)] && (r.key.match(/^(ra|dec|az|alt)/) || [""])[0].toUpperCase();
  return {
    label: own["row_" + r.key] ?? (mot ? mot + " " + own["row_mot_" + kind(r)] : r.label[0]),
    choices: Array.isArray(opt) && opt.length === r.choices[0].length ? opt : r.choices[0],
  };
}
function renderRows() {
  $("rowsNone").hidden = S.rows.length > 0; // the Mount tab without a link (rows load on link up)
  for (const [g, box] of [["S", "rowsS"], ["N", "rowsN"], ["M", "rowsM"]]) // group L: the retired level rows, not shown
    $(box).replaceChildren(...S.rows.filter((r) => r.group === g).map((r) => {
      let input;
      if (r.type === "I") {
        const k = scale(r);
        input = el("input", { type: "number", inputmode: r.dec ? "decimal" : "numeric", min: r.min / k, max: r.max / k,
          step: 1 / k, value: (r.value / k).toFixed(r.dec) });
        input.onchange = () => setRow(r, input);
      } else {
        input = el("select", null, ...rowWords(r).choices.map((w, i) => el("option", { value: r.min + i, selected: r.min + i === r.value }, w)));
        input.onchange = () => setRow(r, input);
      }
      return el("label", { "data-help": rowHelp(r) }, el("span", null, rowWords(r).label + (r.unit ? " (" + r.unit + ")" : "")), input);
    }));
}
async function setRow(r, input) {
  const k = r.type === "I" ? scale(r) : 1;
  const v = Math.round(parseFloat(input.value) * k);
  const ok = v >= r.min && v <= r.max && (await send(":XCS" + r.id + "," + v + "#")) === "1";
  const back = parseInt(await send(":XCG" + r.id + "#"), 10);
  if (!isNaN(back)) r.value = back;
  input.value = r.type === "I" ? (r.value / k).toFixed(r.dec) : r.value;
  $({ N: "netMsg", M: "motMsg" }[r.group] || "rowsMsg").textContent = ok ? t("savedRow") : t("refusedRow", r.min / k, r.max / k);
  emit("rows");
}

// ---- Drivers: the last driver check (:XCD<id>#; started on the LCD, Settings > Drivers) ----
const DRV_AXES = [[0, "RA"], [1, "DEC"], [2, "AZ"], [4, "ALT"]]; // firmware axis ids; Focus is never checked
let drv = null; // the last read: [[axis name, :XCD reply]]; null before the first
// "<health>,<A %>,<B %>,<n>,<gstat>" in words; a health number past the list shows as the number
function drvText(r) {
  const f = (r || "").split(",");
  return f.length === 5 ? (t("drvRes")[+f[0]] ?? f[0]) + " (" + t("drvLine", f[1], f[2], f[3], f[4]) + ")" : "-";
}
function renderDrv() {
  const none = drv && drv.every(([, r]) => r === ""), down = drv && drv.every(([, r]) => r === null); // "" = a v0.19 Drive (no :XCD)
  $("drvMsg").textContent = none ? t("drvNone") : down ? t("noReply") : "";
  fillGrid($("drvGrid"), drv && !none && !down ? drv.map(([name, r]) => [name, drvText(r)]) : []); // a failed row shows "-"
}
$("drvRead").onclick = async () => {
  $("drvRead").disabled = true; // one read at a time
  try {
    const rows = [];
    for (const [id, name] of DRV_AXES) if (!(S.xu && S.xu.fitted[id] === "0")) rows.push([name, await send(":XCD" + id + "#")]);
    drv = rows.length ? rows : null;
    renderDrv();
  } finally {
    $("drvRead").disabled = false;
  }
};

on("linkUp", loadRows);
on("site", renderSetup);
on("xu", renderSetup);
on("lang", () => { renderRows(); renderSetup(); renderDrv(); });
on("page", (p) => {
  if (p !== "settings") return;
  showSub(sub);
  if (link.up && !S.rows.length) loadRows();
});
setInterval(renderSetup, 1000);
