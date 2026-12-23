// The calculator page (calc.html): reads the site, the night and the rig (rig.js), draws the list of what can be shot, a
// session on the picked object, the setups side by side and the coming year. The model is reach.js, the list's logic
// tonight.js; nothing leaves the browser (the inputs are kept in localStorage).
import * as M from "./reach.js";
import * as Rig from "./rig.js";
import { at, bestSetup, judge, KINDS, list, reached, start } from "./tonight.js";
import { alertBox, alertSays, clearAlert } from "./alert.js";
import { init, t, lang } from "./text.js";

const $ = (id) => document.getElementById(id);
const LIST_MAX = 100;
const TRY_FRAMES = 20; // a session's frames at first on a nebula worth trying (tonight.js): a short look
const PLAN_ROW_MS = 15 * 60000; // one planner row per quarter hour
const DATE_KEY = "oac-calc-date"; // the planned date, kept for this tab only (sessionStorage)
const DATE_RE = /^(19\d\d|[2-9]\d{3})-(\d{2})-(\d{2})$/;

let objs = null, dataErr = "";
let res = null; // the last calculation: { p, combos: [{o, eye, cnt}], site, tonight, night, year, days, scanned }
let mine = null; // the setup the user picked ({ f, afov, b }); null: the one that reaches the most objects that night
let kind = "all"; // the list's type button (KINDS)
let target = -1; // the picked object (index into objs)
const typed = new Set(); // the session fields the user changed for it (ids); the others follow the setup and the night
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
const comboLabel = (c) => Rig.comboLabel(c.eye, c.o.b, res.p.eyepieces);
const optionLabel = (c) => (res.tonight ? t("comboCount", comboLabel(c), reached(c)) : comboLabel(c));
const setup = () => res.combos[+$("combo").value];
const obName = (ob) => [ob.m ? "M " + ob.m : "", ob.name, ob.common].filter(Boolean).join(" · ");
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

// The form as the model's rig plus the site, or the first bad field and its label (as Rig.read).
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
  if (bad.length) return { el: $(bad[0]), bad: $(bad[0]).closest("label").querySelector("span").textContent };
  if (site) Object.assign(site, { y: +dm[1], m: +dm[2], d: +dm[3] });
  return { p, site };
}

function td(tr, text, th) {
  const c = document.createElement(th ? "th" : "td");
  c.textContent = text;
  tr.appendChild(c);
  return c;
}
// A table row's first cell: a button, so the keyboard reaches the row (the click is the row's).
function rowButton(tr, text, sel) {
  const b = document.createElement("button");
  b.type = "button";
  b.textContent = text;
  if (sel) { tr.className = "sel"; b.setAttribute("aria-current", "true"); }
  td(tr, "").append(b);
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
    rowButton(tr, comboLabel(c), c === setup());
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
  if (!objs) return;
  const tb = $("list"), c = setup(), q = $("q").value.trim(), night = res.tonight;
  const rows = list(res.p, c.o, objs, night, q, $("order").value, kind), shown = Math.min(rows.length, LIST_MAX);
  const tries = rows.filter((r) => r.tryIt).length, n = rows.length - tries, last = shown - n; // last: the tries shown
  $("listWhat").hidden = !night;
  $("order").querySelector("[value=up]").disabled = !night;
  const names = { all: t("kindAll"), neb: t("grp")[M.NEB], gal: t("grp")[M.GAL], clu: t("kindClu") };
  $("kinds").querySelectorAll("button").forEach((b) => {
    b.textContent = names[b.dataset.kind] + (night ? " " + reached(c, b.dataset.kind) : "");
    b.setAttribute("aria-pressed", String(b.dataset.kind === kind));
  });
  $("listInfo").textContent = !q && !night ? "" : !rows.length && kind !== "all" ? t("kindEmpty", names[kind], names.all)
    : q ? t(rows.length ? "listFound" : "listNone", rows.length, shown) : !rows.length ? t("listEmpty")
      : (n ? t("listCount", n, KINDS[kind].map((g) => [c.cnt.cnt[g][0], t("grp")[g]]).filter((x) => x[0]).map((x) => x[1] + " " + x[0]).join(", "), Math.min(n, shown))
        : kind === "all" ? t("listEmpty") : "") + (last > 0 ? " " + t("listTry", tries, last) : "");
  tb.textContent = "";
  if (!rows.length) return;
  const h = tb.createTHead().insertRow();
  for (const k of night ? ["thName", "thType", "thTotal", "thUp"] : ["thName", "thType", "thTotal"]) td(h, t(k), true);
  const body = tb.createTBody();
  for (const r of rows.slice(0, LIST_MAX)) {
    const ob = r.ob, tr = body.insertRow(), ocl = ob.group === M.OCL;
    tr.dataset.k = r.k;
    rowButton(tr, obName(ob), r.k === target);
    td(tr, t("grp1")[ob.group]);
    const notes = [r.tryIt ? t("tryIt") : r.n == null ? t(ocl && ob.mag != null ? "starsFaint" : "noSb") : r.n > M.K.maxFrames ? t("over", M.K.maxFrames) : ocl ? t("starsOk") : hm(r.n)];
    if (!r.tryIt && r.n != null && r.n <= M.K.maxFrames && !r.ok && r.up) notes.push(t("tooLong"));
    if (!ocl && r.n != null && M.presetSb(res.p, c.o, ob) !== ob.sb) notes.push(t("core"));
    if (ob.a && ob.a > c.o.fw) notes.push(t("wide"));
    td(tr, notes.join(" · "));
    if (night) td(tr, r.up ? t("hours", num(r.up / 60, 1)) : t("notUp"));
  }
}

function draw() {
  if (!res) return;
  $("out").hidden = false;
  $("rigSum").textContent = Rig.summary(res.p);
  const n = res.night;
  $("night").textContent = !objs ? t("noData", dataErr || "…") : !res.tonight ? t("noSite")
    : t("night", day(0, { dateStyle: "long" }), num(n.dark / 60, 1)) + " " + t("nightMoon", Math.round(100 * n.illum), num(n.moonless / 60, 1));
  $("listBox").hidden = !objs;
  $("cellHint").hidden = !(objs && res.tonight);
  drawCombos();
  drawYear();
  drawList();
  drawPlan();
}

// The coming year by month (after the scan): each month's night with the most dark hours without the Moon, and the
// most objects the picked combination reaches on one of its scanned nights. A row plans that night.
function drawYear() {
  const tb = $("yearT"), c = setup();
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
    rowButton(tr, new Date(mo.t).toLocaleDateString(lang, { timeZone: "UTC", month: "long", year: "numeric" }));
    td(tr, day(mo.best, { weekday: "short", day: "numeric", month: "short" }));
    td(tr, pct(n.illum));
    td(tr, t("ofHours", num(n.moonless / 60, 1), num(n.dark / 60, 1)));
    td(tr, mo.objs == null ? "–" : String(mo.objs));
  }
}

// The best night of the year for the picked object, once the year is scanned.
function drawBest() {
  const ob = objs && objs[target];
  if (!ob) return;
  const i = res.scanned ? M.bestNight(res.p, setup().o, ob, target, res.year) : -1;
  $("planBest").textContent = !res.tonight ? "" : t("planBest", !res.scanned ? "…" : i < 0 ? "–" : day(7 * i, { dateStyle: "long" }));
}

// What the picked object gives: the frames for each result, then a session on it from the start time (this device's
// clock) with the setup picked above. A field the user did not change holds the clear result's numbers. tapped: the user
// asked for this plan, so a refusal drops from the top instead of the line under the button.
function drawPlan(tapped) {
  const ob = objs && objs[target];
  $("planner").hidden = !ob;
  if (tapped) clearAlert("plan"); // a new try; a redraw leaves the last refusal up
  if (!ob) return;
  const c = setup(), tb = $("planT"), s = res.site, max = M.expOf(res.p), sb = M.presetSb(res.p, c.o, ob);
  const { tryIt } = judge(res.p, c.o, ob, res.tonight, target);
  const need = (snr, exp, moon) => Math.ceil((snr / M.snr1(res.p, c.o, sb, exp, moon)) ** 2);
  const moon = res.tonight ? res.tonight.moon[target] : 1;
  $("pexp").max = max;
  if (!typed.has("pexp") || +$("pexp").value > max) $("pexp").value = max;
  const exp = +$("pexp").value, okExp = exp >= 1 && exp <= max;
  const clear = tryIt ? TRY_FRAMES : sb != null && okExp ? Math.min(M.K.maxFrames, need(10, exp, moon)) : 1; // frames
  const from = s && start(s, ob, clear * (okExp ? exp : max) * 1000);
  $("planTarget").textContent = t("planTarget", obName(ob), comboLabel(c));
  $("facts").textContent = tb.textContent = $("planMsg").textContent = "";
  $("planTry").hidden = !tryIt;
  $("planForm").hidden = sb == null && !tryIt;
  $("factsBig").hidden = tryIt || sb == null || !(ob.a > c.o.fw || need(10, max, moon) > M.K.maxFrames);
  $("planMore").hidden = true;
  if (sb != null) M.SNR.forEach((snr, i) => {
    const n = need(snr, max, moon), name = t("qual")[i + 1];
    if (tryIt && n > M.K.maxFrames) return; // only what its mean says it can give
    $("facts").append(Object.assign(document.createElement("li"),
      { textContent: n > M.K.maxFrames ? t("exExOver", name, M.K.maxFrames) : t("exEx", name, n, hm(n)) }));
  });
  $("factsNote").hidden = !$("facts").children.length;
  drawBest();
  const no = (text) => { if (tapped) alertBox("plan", text); if (!alertSays("plan", text)) $("planMsg").textContent = text; };
  if (ob.group === M.OCL && M.neededFrames(res.p, c.o, ob)) { // nothing to plan: one frame is the answer
    clearAlert("plan");
    $("planMsg").textContent = t("planStars") + (!s ? "" : " " + (from ? t("planFrom", clock(from)) : t("planNever")));
    return;
  }
  if (sb == null && !tryIt) return no(t(ob.group === M.OCL && ob.mag != null ? "starsFaint" : "noSb"));
  const d0 = new Date(from ?? 0);
  if (!typed.has("pn") && okExp) $("pn").value = clear;
  if (!typed.has("t0")) $("t0").value = from ? pad(d0.getHours()) + ":" + pad(d0.getMinutes()) : "";
  if (!s) return no(t("planSite"));
  const n = +$("pn").value, tm = /^(\d{2}):(\d{2})/.exec($("t0").value), bad = (id) => no(t("bad", $(id).closest("label").querySelector("span").textContent));
  if (!okExp) return bad("pexp");
  if (!(Number.isInteger(n) && n >= 1 && n <= M.K.maxFrames)) return bad("pn");
  if (!tm) return from || typed.has("t0") ? bad("t0") : no(t("planNever"));
  clearAlert("plan");
  const t0 = at(s, +tm[1], +tm[2]), r = M.session(res.p, c.o, ob, sb ?? 99, s.lat, s.lon, t0, exp, n);
  // without a brightness (sb 99) only the marks count: the Moon's is the sky noise's
  const marked = r.fr.filter((f) => f.why).length,
    q = (x) => t("qual")[M.SNR.filter((snr) => x >= 0.95 * snr).length]; // 5 % short counts: the frames come from the night's mean Moon
  const f0 = r.fr[0], last = r.fr[r.fr.length - 1];
  $("planMsg").textContent = t("planSum", n, num(exp, exp % 1 ? 1 : 0), secs(n * exp), clock(last.t + exp * 1000), tryIt ? t("tryIt") : q(r.stack)) +
    (marked && !tryIt ? " " + t("planKept", marked, q(r.kept)) : "") +
    " " + t("planMoon", Math.round(100 * f0.illum), Math.round(f0.moonSep), f0.moonAlt > 0 ? t("planMoonUp") : t("planMoonDown")) +
    (sb !== ob.sb ? " " + t("planCore") : "");
  $("planMore").hidden = false;
  $("planSnr").textContent = tryIt ? "" : t("planSnr", num(r.stack, 1), num(r.kept, 1));
  const h = tb.createTHead().insertRow();
  for (const k of ["thTime", "thAlt", "thMoonAlt", "thSky", ...(tryIt ? [] : ["thSnr"]), "thNote"]) td(h, t(k), true);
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
    if (!tryIt) td(tr, num(f.snr, 2));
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
    for (let d = r.el.closest("details"); d; d = d.parentElement.closest("details")) d.open = true; // a bad field is never out of sight
    if (tapped) r.el.focus();
    return;
  }
  clearAlert("calc"); // every field reads again
  const id = ++run, { p, site } = r;
  Rig.store({ ...p, lat: $("lat").value, lon: $("lon").value });
  $("msg").textContent = t("busy");
  await dataReady;
  const combos = M.combos(p);
  if (id !== run) return; // a newer one waited for the objects too
  res = { p, combos, site, tonight: null, year: [], days: [], scanned: false };
  if (objs && site) {
    res.tonight = M.darkMinutes(objs, site.lat, site.lon, site.y, site.m, site.d, p.sky);
    res.night = M.moonNight(site.lat, site.lon, site.y, site.m, site.d);
    for (const c of combos) c.cnt = M.count(p, c.o, objs, res.tonight, []); // tonight now, the year after the scan
  }
  const i = mine ? combos.findIndex((c) => c.eye.f === mine.f && c.eye.afov === mine.afov && c.o.b === mine.b) : -1;
  if (i < 0) mine = null; // the eyepiece or the Barlow is gone
  $("combo").textContent = "";
  combos.forEach((c, k) => $("combo").add(new Option(optionLabel(c), k)));
  $("combo").value = i >= 0 ? i : res.tonight ? bestSetup(combos) : 0;
  draw();
  if (!res.tonight) { $("msg").textContent = ""; return; }
  const night = res.tonight;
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
  drawCombos(); // the list and the session do not change: the reader's place in them stays
  drawYear();
  drawBest();
}

function redrawText() {
  Rig.relabel();
  const p = res ? res.p : M.DEFAULTS;
  $("assumed").textContent = t("assumed", M.expOf(p), M.K.maxFrames, Math.round(100 * (p.tp ?? M.K.throughput)), num(p.noise ?? M.K.noise, 1));
  if (res) {
    [...$("combo").options].forEach((op, i) => { op.text = optionLabel(res.combos[i]); });
    draw();
  }
}

// A setup picked in the list's menu or in the table.
function pickSetup(i) {
  const c = res.combos[i];
  mine = { f: c.eye.f, afov: c.eye.afov, b: c.o.b };
  $("combo").value = i;
  drawCombos(); drawYear(); drawList(); drawPlan();
}
// "#rig" (the explainer's link) opens the setup.
function openRig() {
  if (location.hash !== "#rig") return;
  $("rig").open = true;
  $("rig").scrollIntoView();
}

Rig.build($("rigForm"));
$("rig").addEventListener("change", () => calculate()); // Bortle, SQM, optics: recount at once (a change then submit: the run counter drops the older)
const kept = Rig.stored();
Rig.fill(Rig.current());
for (const k of ["lat", "lon"]) if (kept[k] != null) $(k).value = kept[k];
const measured = M.skyOfQuery(location.search); // "?sky=<sqm>[&floor=1]" from Iris page's session list
if (measured !== null) Rig.setMeasured(measured);
let keptDate = null;
try { keptDate = sessionStorage.getItem(DATE_KEY); } catch (e) { /* blocked */ }
$("date").value = validDate(keptDate || "") ? keptDate : today();
// A complete, real date plans that night; anything else waits for the field to be left (no flash while typing).
$("date").onchange = () => { if (validDate($("date").value)) { setDate($("date").value); calculate(); } };
$("date").onblur = () => { if (!validDate($("date").value)) calculate(); };
// The site as soon as both numbers are in.
$("lat").onchange = $("lon").onchange = () => { if (($("lat").value === "") === ($("lon").value === "")) calculate(); };
$("today").onclick = () => { setDate(today()); calculate(true); };
$("yearT").onclick = (e) => {
  const tr = e.target.closest("tr[data-day]");
  if (!tr) return;
  const d = new Date(Date.UTC(res.site.y, res.site.m - 1, res.site.d + +tr.dataset.day));
  setDate(ymd(d.getUTCFullYear(), d.getUTCMonth() + 1, d.getUTCDate()));
  calculate(true);
  $("listH").focus();
};
$("f").onsubmit = (e) => { e.preventDefault(); calculate(true); };
$("reset").onclick = () => { Rig.fill(M.DEFAULTS); calculate(true); };
$("combo").onchange = () => pickSetup(+$("combo").value);
$("combos").onclick = (e) => {
  const tr = e.target.closest("tr[data-i]");
  if (!tr) return;
  pickSetup(+tr.dataset.i);
  $("combos").querySelector("[aria-current]").focus(); // the table was drawn anew
};
$("list").onclick = (e) => {
  const tr = e.target.closest("tr[data-k]");
  if (!tr) return;
  target = +tr.dataset.k;
  typed.clear();
  drawList();
  drawPlan(true);
  $("planH").focus({ preventScroll: true });
  $("planH").scrollIntoView();
};
$("kinds").onclick = (e) => {
  const b = e.target.closest("button");
  if (b) { kind = b.dataset.kind; drawList(); }
};
for (const id of ["t0", "pexp", "pn"]) $(id).addEventListener("input", () => typed.add(id));
$("plan").onclick = () => drawPlan(true);
$("q").oninput = $("order").onchange = drawList;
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

addEventListener("hashchange", openRig);
init(redrawText).then(() => { redrawText(); openRig(); calculate(); });
if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {});
