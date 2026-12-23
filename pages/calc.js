// The calculator page (calc.html): reads the rig (rig.js) and site, draws the eyepiece x Barlow table, the object list
// and the session planner. The model is reach.js; nothing leaves the browser (the inputs are kept in localStorage).
import * as M from "./reach.js";
import * as Rig from "./rig.js";
import { alertBox, alertSays, clearAlert } from "./alert.js";
import { init, t, lang } from "./text.js";

const $ = (id) => document.getElementById(id);
const LIST_MAX = 100;
const PLAN_ROW_MS = 15 * 60000; // one planner row per quarter hour
const DATE_KEY = "oac-calc-date"; // the planned date, kept for this tab only (sessionStorage)
const DATE_RE = /^(19\d\d|[2-9]\d{3})-(\d{2})-(\d{2})$/;

let objs = null, dataErr = "";
let res = null; // the last calculation: { p, combos: [{o, eye, cnt}], site, tonight, night, year, days, scanned }
let target = -1; // the planner's object (index into objs)
let run = 0;   // a newer Calculate stops an older year scan

const dataReady = fetch("ngc.json").then((r) => {
  if (!r.ok) throw new Error("HTTP " + r.status);
  return r.json();
}).then((j) => { objs = j.rows.map(M.obj); }).catch((e) => { dataErr = e.message || String(e); });

const num = (x, d) => x.toLocaleString(lang, { minimumFractionDigits: d, maximumFractionDigits: d });
const secs = (s) => {
  const m = Math.round(s / 60);
  return s < 60 ? t("sec", Math.round(s)) : m < 60 ? t("min", m) : t("hmin", Math.floor(m / 60), String(m % 60).padStart(2, "0"));
};
const hm = (n) => secs(n * M.expOf(res.p));
const comboLabel = (c) => t("combo", Rig.eyeLabel(c.eye, res.p.eyepieces), Rig.barlowLabel(c.o.b));
const clock = (ms) => new Date(ms).toLocaleTimeString(lang, { hour: "2-digit", minute: "2-digit" });
const day = (i, opt) => new Date(Date.UTC(res.site.y, res.site.m - 1, res.site.d + i)).toLocaleDateString(lang, { timeZone: "UTC", ...opt });
const pct = (x) => x.toLocaleString(lang, { style: "percent", maximumFractionDigits: 0 });
const pad = (n) => String(n).padStart(2, "0");
const ymd = (y, m, d) => y + "-" + pad(m) + "-" + pad(d);
// The evening the current night started on: nights run noon to noon, local solar time from the site's longitude
// (this device's clock without one), as the model's nights; before noon it is still last night.
function today() {
  const lo = $("lon").value, solar = lo !== "" && Math.abs(+lo) <= 180;
  const d = new Date(Date.now() + (solar ? +lo / 15 * 3600e3 : 0) - 12 * 3600e3);
  return solar ? ymd(d.getUTCFullYear(), d.getUTCMonth() + 1, d.getUTCDate()) : ymd(d.getFullYear(), d.getMonth() + 1, d.getDate());
}
// The date field's value as [, y, m, d] when it is a real date (no 02-30), else null.
function validDate(v) {
  const m = DATE_RE.exec(v), u = m && new Date(Date.UTC(+m[1], +m[2] - 1, +m[3]));
  return m && u.getUTCMonth() === +m[2] - 1 && u.getUTCDate() === +m[3] ? m : null;
}
// The planned date; kept for this tab unless it is today (a tab restored tomorrow then starts on its own today).
function setDate(v) {
  $("date").value = v;
  try { if (v === today()) sessionStorage.removeItem(DATE_KEY); else sessionStorage.setItem(DATE_KEY, v); } catch (e) { /* not kept */ }
}

// The form as the model's rig plus the site, or the label of the first bad field.
function read() {
  const r = Rig.read();
  if (r.bad) return r;
  const p = r.p, bad = [];
  let site = null;
  const la = $("lat").value, lo = $("lon").value;
  if (la !== "" || lo !== "") {
    if (!(+la >= -90 && +la <= 90) || la === "") bad.push("lat");
    else if (!(+lo >= -180 && +lo <= 180) || lo === "") bad.push("lon");
    else site = { lat: +la, lon: +lo };
  }
  const dm = validDate($("date").value);
  if (!dm) bad.push("date");
  if (bad.length) return { bad: $(bad[0]).closest("label").querySelector("span").textContent };
  if (site) Object.assign(site, { y: +dm[1], m: +dm[2], d: +dm[3] });
  return { p, site };
}

function td(tr, text, th) {
  const c = document.createElement(th ? "th" : "td");
  c.textContent = text;
  tr.appendChild(c);
  return c;
}

function drawCombos() {
  const tb = $("combos"), counts = objs && res.tonight;
  tb.textContent = "";
  const h = tb.createTHead().insertRow();
  for (const k of ["thCombo", "thField", "thScale", "thLight"]) td(h, t(k), true);
  if (counts) { for (const g of t("grp")) td(h, g, true); td(h, t("thMessier"), true); }
  const body = tb.createTBody();
  res.combos.forEach((c, i) => {
    const tr = body.insertRow(), o = c.o;
    tr.dataset.i = i;
    if (i === +$("combo").value) tr.className = "sel";
    td(tr, comboLabel(c));
    td(tr, num(o.fw, 0) + "′ × " + num(o.fh, 0) + "′");
    td(tr, num(o.scale, 2) + "″/px");
    td(tr, pct(o.light));
    if (!counts) return;
    const yr = (v) => (res.scanned ? String(v) : "…");
    for (const g of c.cnt.cnt) td(tr, g[0] + " / " + yr(g[1]));
    td(tr, c.cnt.mes[0] + " / " + yr(c.cnt.mes[1]));
  });
}

function drawList() {
  const tb = $("list"), c = res.combos[+$("combo").value];
  if (!objs || !c) return;
  const q = $("q").value.toLowerCase().replace(/\s+/g, ""), only = $("only").checked && !!res.tonight;
  const rows = [];
  for (let k = 0; k < objs.length; k++) {
    const ob = objs[k];
    if (q && !(ob.name + "|m" + ob.m + "|" + ob.common).toLowerCase().replace(/\s+/g, "").includes(q)) continue;
    const n = M.neededFrames(res.p, c.o, ob);
    const fits = n != null && n <= M.K.maxFrames;
    const ok = !!res.tonight && M.fits(res.p, c.o, ob, n, res.tonight, k);
    if (only && !ok) continue;
    rows.push({ k, ob, n: fits ? n : Infinity, ok });
  }
  rows.sort((a, b) => (b.ok - a.ok) || (a.n - b.n) || (a.ob.mag ?? 99) - (b.ob.mag ?? 99));
  $("listInfo").textContent = t("listCount", Math.min(rows.length, LIST_MAX), rows.length);
  tb.textContent = "";
  const h = tb.createTHead().insertRow();
  td(h, t("thName"), true); td(h, t("thType"), true); td(h, t("thPresets", M.expOf(res.p)), true);
  if (res.tonight) { td(h, t("thUp"), true); td(h, t("thBest"), true); }
  const body = tb.createTBody();
  for (const r of rows.slice(0, LIST_MAX)) {
    const ob = r.ob, tr = body.insertRow();
    tr.dataset.k = r.k;
    if (r.k === target) tr.className = "sel";
    td(tr, [ob.m ? "M " + ob.m : "", ob.name, ob.common].filter(Boolean).join(" · "));
    td(tr, t("grp1")[ob.group]);
    let pre;
    if (ob.group === M.OCL) pre = t(ob.mag != null && ob.mag <= M.K.oclMag ? "starsOk" : "starsFaint");
    else {
      const sb = M.presetSb(res.p, c.o, ob);
      if (sb == null) pre = t("noSb");
      else {
        pre = M.SNR.map((s) => { const n = M.frames(res.p, c.o, sb, s); return n > M.K.maxFrames ? t("over", M.K.maxFrames) : "×" + n + " (" + hm(n) + ")"; }).join(" / ");
        if (sb !== ob.sb) pre += " · " + t("core");
      }
    }
    if (ob.a && ob.a > c.o.fw) pre += " · " + t("wide");
    td(tr, pre);
    if (res.tonight) {
      const f = res.tonight.moon[r.k], bi = res.scanned ? M.bestNight(res.p, c.o, ob, r.k, res.year) : -1;
      td(tr, t("hours", num(res.tonight.mins[r.k] / 60, 1)) + (f > 1.005 ? " · " + t("upMoon", num(res.p.sky - 2.5 * Math.log10(f), 1)) : ""));
      td(tr, !res.scanned ? "…" : bi < 0 ? "–" : day(7 * bi, { month: "long", day: "numeric" }));
    }
  }
}

function draw() {
  if (!res) return;
  $("out").hidden = false;
  if (objs && res.tonight) {
    const n = res.night;
    $("night").textContent = t("night", day(0, { dateStyle: "long" }), num(n.dark / 60, 1)) +
      " " + t("nightMoon", Math.round(100 * n.illum), num(n.moonless / 60, 1));
  } else $("night").textContent = objs ? t("noSite") : t("noData", dataErr || "…");
  drawCombos();
  $("list").closest("section").querySelectorAll("h2, .grid, label, #listInfo, #list, #planner").forEach((el) => { el.hidden = !objs; });
  drawYear();
  drawList();
  drawPlan();
}

// The coming year by month (after the scan): each month's night with the most dark hours without the Moon, and the
// most objects the picked combination reaches on one of its scanned nights. A row plans that night.
function drawYear() {
  const tb = $("yearT"), c = res.combos[+$("combo").value];
  $("yearBox").hidden = !(res.scanned && c);
  tb.textContent = "";
  if ($("yearBox").hidden) return;
  $("yearInfo").textContent = t("yearNote", comboLabel(c));
  const h = tb.createTHead().insertRow();
  for (const k of ["thMonth", "thBestNight", "thMoonLit", "thMoonless", "thObjects"]) td(h, t(k), true);
  const body = tb.createTBody();
  for (const mo of M.months(res.site.y, res.site.m, res.site.d, res.days, c.cnt.nights)) {
    const tr = body.insertRow(), n = mo.night;
    tr.dataset.day = mo.best;
    td(tr, new Date(mo.t).toLocaleDateString(lang, { timeZone: "UTC", month: "long", year: "numeric" }));
    td(tr, day(mo.best, { weekday: "short", day: "numeric", month: "short" }));
    td(tr, pct(n.illum));
    td(tr, t("ofHours", num(n.moonless / 60, 1), num(n.dark / 60, 1)));
    td(tr, mo.objs == null ? "–" : String(mo.objs));
  }
}

// The planner: the clicked object through a session from the start time on the evening's date (a time before noon is
// the next morning; this device's clock), with the combination picked above. tapped: the user asked for this plan, so a
// refusal drops from the top instead of the line under the button.
function drawPlan(tapped) {
  const tb = $("planT"), c = res && res.combos[+$("combo").value], ob = objs && objs[target];
  tb.textContent = "";
  $("pexp").max = M.expOf(res.p);
  if (!$("pexp").value || +$("pexp").value > M.expOf(res.p)) $("pexp").value = M.expOf(res.p);
  $("planTarget").textContent = ob ? t("planTarget", [ob.m ? "M " + ob.m : "", ob.name, ob.common].filter(Boolean).join(" · "), comboLabel(c)) : t("planPick");
  $("planMsg").textContent = "";
  if (tapped) clearAlert("plan"); // a new try; a redraw leaves the last refusal up
  if (!ob) return;
  const no = (text) => { if (tapped) alertBox("plan", text); if (!alertSays("plan", text)) $("planMsg").textContent = text; };
  if (!res.site) return no(t("noSite"));
  const exp = +$("pexp").value, n = +$("pn").value, tm = /^(\d{2}):(\d{2})/.exec($("t0").value);
  if (!(exp >= 1 && exp <= M.expOf(res.p))) return no(t("bad", $("pexp").closest("label").querySelector("span").textContent));
  if (!(Number.isInteger(n) && n >= 1 && n <= M.K.maxFrames)) return no(t("bad", $("pn").closest("label").querySelector("span").textContent));
  if (!tm) return no(t("bad", $("t0").closest("label").querySelector("span").textContent));
  const sb = M.presetSb(res.p, c.o, ob);
  if (sb == null) return no(t(ob.group === M.OCL ? "planStars" : "noSb"));
  clearAlert("plan");
  const s = res.site, t0 = new Date(s.y, s.m - 1, s.d + (+tm[1] < 12 ? 1 : 0), +tm[1], +tm[2]).getTime();
  const r = M.session(res.p, c.o, ob, sb, s.lat, s.lon, t0, exp, n);
  const marked = r.fr.filter((f) => f.why).length, q = (x) => t("qual")[x >= 20 ? 3 : x >= 10 ? 2 : x >= 5 ? 1 : 0];
  const f0 = r.fr[0], last = r.fr[r.fr.length - 1];
  $("planMsg").textContent = t("planSum", n, num(exp, exp % 1 ? 1 : 0), secs(n * exp), clock(last.t + exp * 1000), num(r.stack, 1), q(r.stack)) +
    (marked ? " " + t("planKept", marked, num(r.kept, 1), q(r.kept)) : "") +
    " " + t("planMoon", Math.round(100 * f0.illum), Math.round(f0.moonSep), f0.moonAlt > 0 ? t("planMoonUp") : t("planMoonDown")) +
    (sb !== ob.sb ? " " + t("core") + "." : "");
  const h = tb.createTHead().insertRow();
  for (const k of ["thTime", "thAlt", "thMoonAlt", "thSky", "thSnr", "thNote"]) td(h, t(k), true);
  const body = tb.createTBody();
  let row = -1;
  for (const f of r.fr) {
    if (Math.floor((f.t - t0) / PLAN_ROW_MS) === row && f !== last) continue;
    row = Math.floor((f.t - t0) / PLAN_ROW_MS);
    const tr = body.insertRow();
    td(tr, clock(f.t));
    td(tr, Math.round(f.alt) + "°");
    td(tr, f.moonAlt > 0 ? Math.round(f.moonAlt) + "°" : t("planMoonDown"));
    td(tr, num(res.p.sky - 2.5 * Math.log10(f.moon), 1));
    td(tr, num(f.snr, 2));
    td(tr, f.why ? t({ low: "whyLow", sun: "whySun", moon: "whyMoon" }[f.why]) : "");
  }
}

// tapped: from a button, so a bad field is an alert box; a change while filling the form stays on the line.
async function calculate(tapped) {
  const r = read();
  if (r.bad) {
    run++; // also stops an older scan writing over it
    const text = t("bad", r.bad);
    if (tapped) alertBox("calc", text);
    $("msg").textContent = alertSays("calc", text) ? "" : text;
    return;
  }
  clearAlert("calc"); // every field reads again
  const id = ++run, { p, site } = r;
  Rig.store({ ...p, lat: $("lat").value, lon: $("lon").value });
  $("msg").textContent = t("busy");
  await dataReady;
  const combos = M.combos(p);
  res = { p, combos, site, tonight: null, year: [], days: [], scanned: false };
  const sel = $("combo"), prev = sel.value;
  sel.textContent = "";
  combos.forEach((c, i) => sel.add(new Option(comboLabel(c), i)));
  sel.value = prev !== "" && +prev < combos.length ? prev : "0";
  if (!objs || !site) { $("msg").textContent = ""; draw(); return; }
  const night = M.darkMinutes(objs, site.lat, site.lon, site.y, site.m, site.d, p.sky);
  Object.assign(res, { tonight: night, night: M.moonNight(site.lat, site.lon, site.y, site.m, site.d), year: [], days: [] });
  for (const c of combos) c.cnt = M.count(p, c.o, objs, night, []); // tonight now, the year after the scan
  draw();
  // The year: the objects one night a week (as reach_estimate.py), the Moon every night, then the counts one
  // combination at a time; one week or one combination per frame so the page stays responsive. draw() only reads
  // the counts (a language switch recomputes nothing).
  const weeks = Math.ceil(365 / 7), steps = weeks + combos.length, busy = async (i) => {
    $("msg").textContent = t("yearBusy", Math.round(100 * i / steps));
    await new Promise((ok) => setTimeout(ok));
    return id === run;
  };
  for (let k = 0; k < 365; k += 7) {
    res.year.push(k ? M.darkMinutes(objs, site.lat, site.lon, site.y, site.m, site.d + k, p.sky) : night);
    for (let i = k; i < Math.min(k + 7, 365); i++) res.days.push(M.moonNight(site.lat, site.lon, site.y, site.m, site.d + i));
    if (!(await busy(k / 7 + 1))) return;
  }
  for (let i = 0; i < combos.length; i++) {
    if (!(await busy(weeks + i))) return;
    combos[i].cnt = M.count(p, combos[i].o, objs, night, res.year);
  }
  res.scanned = true;
  $("msg").textContent = "";
  draw();
}

function redrawText() {
  Rig.relabel();
  const p = res ? res.p : M.DEFAULTS;
  $("assumed").textContent = t("assumed", M.expOf(p), M.K.maxFrames, Math.round(100 * (p.tp ?? M.K.throughput)), num(p.noise ?? M.K.noise, 1));
  if (res) {
    [...$("combo").options].forEach((op, i) => { op.text = comboLabel(res.combos[i]); });
    draw();
  }
}

Rig.build($("rig"));
$("rig").addEventListener("change", () => calculate()); // Bortle, SQM, optics: recount at once (a change then submit: the run counter drops the older)
const kept = Rig.stored();
Rig.fill(Object.assign({}, M.DEFAULTS, kept));
for (const k of ["lat", "lon"]) if (kept[k] != null) $(k).value = kept[k];
const measured = M.skyOfQuery(location.search); // "?sky=<sqm>[&floor=1]" from Iris page's session list
if (measured !== null) Rig.setMeasured(measured);
let keptDate = null;
try { keptDate = sessionStorage.getItem(DATE_KEY); } catch (e) { /* blocked */ }
$("date").value = validDate(keptDate || "") ? keptDate : today();
// A complete, real date plans that night; anything else waits for the field to be left (no flash while typing).
$("date").onchange = () => { if (validDate($("date").value)) { setDate($("date").value); calculate(); } };
$("date").onblur = () => { if (!validDate($("date").value)) calculate(); };
$("today").onclick = () => { setDate(today()); calculate(true); };
$("yearT").onclick = (e) => {
  const tr = e.target.closest("tr[data-day]");
  if (!tr) return;
  const d = new Date(Date.UTC(res.site.y, res.site.m - 1, res.site.d + +tr.dataset.day));
  setDate(ymd(d.getUTCFullYear(), d.getUTCMonth() + 1, d.getUTCDate()));
  calculate(true);
  $("night").scrollIntoView({ block: "nearest" });
};
$("f").onsubmit = (e) => { e.preventDefault(); calculate(true); };
$("reset").onclick = () => { Rig.fill(M.DEFAULTS); calculate(true); };
$("combo").onchange = () => { drawCombos(); drawYear(); drawList(); drawPlan(); };
$("combos").onclick = (e) => {
  const tr = e.target.closest("tr[data-i]");
  if (tr) { $("combo").value = tr.dataset.i; drawCombos(); drawYear(); drawList(); drawPlan(); }
};
$("list").onclick = (e) => {
  const tr = e.target.closest("tr[data-k]");
  if (tr) { target = +tr.dataset.k; drawList(); drawPlan(true); $("planTarget").scrollIntoView({ block: "nearest" }); }
};
$("plan").onclick = () => { if (res) drawPlan(true); };
$("q").oninput = $("only").onchange = drawList;
$("gps").onclick = () => {
  clearAlert("gps");
  if (!navigator.geolocation) return alertBox("gps", t("gpsFail", "Geolocation"));
  $("gpsMsg").textContent = t("gpsAsk");
  navigator.geolocation.getCurrentPosition((pos) => {
    $("lat").value = pos.coords.latitude.toFixed(3);
    $("lon").value = pos.coords.longitude.toFixed(3);
    $("gpsMsg").textContent = "";
    calculate(true);
  }, (e) => { $("gpsMsg").textContent = ""; alertBox("gps", t("gpsFail", e.message || "?")); }, { timeout: 30000, maximumAge: 600000 });
};

init(redrawText).then(() => { redrawText(); calculate(); });
if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {});
