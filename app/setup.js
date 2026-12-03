// Settings > Setup (clock, site through the GitHub Pages hop or typed, Polar alt) and the firmware settings rows (:XC).
import { t, getLang, TEXT } from "./text.js";
import { link, send } from "./lx.js";
import { $, S, L, on, emit, ask, el, fillGrid, fmtDeg } from "./ui.js";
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
async function applySite(p) {
  const a = await send(":St" + (p.lat < 0 ? "-" : "+") + dm(p.lat, 2) + "#");
  const b = await send(":Sg" + (p.lon > 0 ? "-" : "+") + dm(p.lon, 3) + "#");
  $("suMsg").textContent = a === "1" && b === "1" ? t("suApplied") : t("refused");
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
  for (const [g, box] of [["S", "rowsS"], ["N", "rowsN"], ["L", "rowsL"], ["M", "rowsM"]])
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
  $({ N: "netMsg", L: "lvMsg", M: "motMsg" }[r.group] || "rowsMsg").textContent = ok ? t("savedRow") : t("refusedRow", r.min / k, r.max / k);
  emit("rows");
}

// ---- Level: the MPU-6050 on the RA housing (:XLGS#, :XLR#, :XLA#, :XLH#, :XLD#, :XLC<alt>#, :XLCD#,
// docs/lx200-extensions.md); the optional DEC sensor adds decSensor and dec (absent from older firmware: 0) ----
let lv = null; // {sensor, alt, ra, temp, run, result, decSensor, dec} from the last :XLGS#
async function pollLevel() {
  if (S.page !== "settings" || sub !== "setup" || !link.up) return;
  const f = ((await send(":XLGS#")) || "").split(",");
  lv = f.length >= 6 ? { sensor: +f[0], alt: +f[1], ra: +f[2], temp: +f[3], run: +f[4], result: +f[5],
    decSensor: +(f[6] || 0), dec: +(f[7] || 0) } : null;
  renderLevel();
}
function renderLevel() {
  const ok = !!lv && lv.sensor === 1, s = S.site;
  const word = !lv ? "-" : lv.run ? t("lvRuns")[lv.run] : t("lvRes")[lv.result] || "-";
  fillGrid($("lvGrid"), [
    [t("lvSensor"), lv ? t("lvSensors")[lv.sensor] || "-" : "-", "help_lvSensor"],
    [t("lvPolarNow"), ok ? fmtDeg(lv.alt, 2) + (s ? " (" + t("suPolar") + " " + fmtDeg(Math.abs(s.lat), 2) + ")" : "") : "-", "help_lvPolarNow"],
    [t("lvRaAngle"), ok ? fmtDeg(lv.ra, 1) : "-", "help_lvRaAngle"], [t("lvTemp"), lv && lv.sensor ? lv.temp + " °C" : "-", "help_lvTemp"],
    [t("lvDecAngle"), !lv || !lv.decSensor ? t("lvSensors")[0] : lv.decSensor === 1 ? fmtDeg(lv.dec, 1) : t("lvSensors")[2], "help_lvDecAngle"],
    [t("lvLast"), word, "help_lvLast"],
  ]);
  $("lvHint").hidden = !(lv && lv.sensor === 0); // the MPU-6050 is an optional add-on: home and level by hand without it
  const can = link.up && ok && !lv.run && L.idle() && L.noFault();
  for (const id of ["lvSeq", "lvAlt", "lvRa"]) $(id).disabled = !can;
  const dec = !!lv && lv.decSensor === 1;
  $("lvDec").hidden = $("lvDecCal").hidden = !lv || !lv.decSensor; // only with the DEC sensor fitted
  $("lvDec").disabled = !(can && dec);
  $("lvDecCal").disabled = !(link.up && ok && dec && !lv.run && L.idle());
  $("lvCal").querySelector("button").disabled = !(link.up && ok && !lv.run && L.idle());
}
async function startLevel(cmd) {
  const r = await send(cmd);
  if (r === null) return void ($("lvMsg").textContent = t("noReply"));
  await pollLevel();
  $("lvMsg").textContent = r === "1" ? t("lvStarted") : t("lvRefused", lv ? t("lvRes")[lv.result] : "?");
}
$("lvSeq").onclick = () => startLevel(":XLR#");
$("lvAlt").onclick = () => startLevel(":XLA#");
$("lvRa").onclick = () => startLevel(":XLH#");
$("lvDec").onclick = () => startLevel(":XLD#");
$("lvDecCal").onclick = async () => {
  if (!(await ask(t("lvAskDecCal"), t("lvDecCal")))) return;
  const r = await send(":XLCD#");
  await pollLevel();
  $("lvMsg").textContent = r === "1" ? t("lvCalOk") : t("lvRefused", lv ? t("lvRes")[lv.result] : "?");
  if (r === "1") loadRows(); // the new DEC zero
};
$("lvCal").onsubmit = async (e) => {
  e.preventDefault();
  const v = parseFloat(String($("lvKnown").value).replace(",", "."));
  if (!(v >= 5 && v <= 80)) return void ($("lvMsg").textContent = t("lvBad"));
  if (!(await ask(t("lvAskCal"), t("lvCalibrate")))) return;
  const r = await send(":XLC" + v.toFixed(2) + "#");
  await pollLevel();
  $("lvMsg").textContent = r === "1" ? t("lvCalOk") : t("lvRefused", lv ? t("lvRes")[lv.result] : "?");
  if (r === "1") loadRows(); // the new offsets
};
renderLevel();
setInterval(pollLevel, 1000);

on("linkUp", loadRows);
on("site", renderSetup);
on("xu", renderSetup);
on("lang", () => { renderRows(); renderSetup(); renderLevel(); });
on("page", (p) => {
  if (p !== "settings") return;
  showSub(sub);
  if (link.up && !S.rows.length) loadRows();
});
setInterval(renderSetup, 1000);
