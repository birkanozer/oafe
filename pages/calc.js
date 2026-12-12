// The calculator page (calc.html): reads the rig (rig.js) and site, draws the eyepiece x Barlow table, the object list
// and the session planner. The model is reach.js; nothing leaves the browser (the inputs are kept in localStorage).
import * as M from "./reach.js";
import * as Rig from "./rig.js";
import { init, t, lang } from "./text.js";

const $ = (id) => document.getElementById(id);
const LIST_MAX = 100;
const PLAN_ROW_MS = 15 * 60000; // one planner row per quarter hour

let objs = null, dataErr = "";
let res = null; // the last calculation: { p, combos: [{o, eye}], site, tonight, dark, moon, best, bestK, scanned }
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
  const dm = /^(19\d\d|[2-9]\d{3})-(\d{2})-(\d{2})$/.exec($("date").value);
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
    td(tr, Math.round(100 * o.light) + " %");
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
    const ok = fits && res.tonight && res.tonight[k] > 0 && res.tonight[k] >= n * M.expOf(res.p) / 60;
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
      td(tr, t("hours", num(res.tonight[r.k] / 60, 1)));
      td(tr, res.scanned && res.best[r.k] > 0
        ? new Date(Date.UTC(res.site.y, res.site.m - 1, res.site.d + 7 * res.bestK[r.k])).toLocaleString(lang, { month: "long", timeZone: "UTC" })
        : res.scanned ? "–" : "…");
    }
  }
}

function draw() {
  if (!res) return;
  $("out").hidden = false;
  if (objs && res.tonight) {
    const s = res.site;
    $("night").textContent = t("night", new Date(Date.UTC(s.y, s.m - 1, s.d)).toLocaleDateString(lang, { timeZone: "UTC", dateStyle: "long" }), num(res.dark / 60, 1)) +
      " " + t("nightMoon", Math.round(100 * res.moon.illum), num(res.moon.up / 60, 1));
    for (const c of res.combos) c.cnt = M.count(res.p, c.o, objs, res.tonight, res.best);
  } else $("night").textContent = objs ? t("noSite") : t("noData", dataErr || "…");
  drawCombos();
  $("list").closest("section").querySelectorAll("h2, .grid, label, #listInfo, #list, #planner").forEach((el) => { el.hidden = !objs; });
  drawList();
  drawPlan();
}

// The Moon over the night of the site's date: its lit share at the darkest step and the hours it is up while the Sun
// is below K.sunAlt (the same steps as darkMinutes).
function moonNight(site) {
  const t0 = Date.UTC(site.y, site.m - 1, site.d, 12) - Math.round(site.lon / 15 * 3600e3);
  let up = 0, illum = 0, low = 99;
  for (let i = 0; i < 24 * 60; i += M.K.stepMin) {
    const s = M.skyAt(20, 0, 0, site.lat, site.lon, (t0 + i * 60000) / 86400000 + 2440587.5);
    if (s.sunAlt < low) { low = s.sunAlt; illum = s.illum; }
    if (s.sunAlt <= M.K.sunAlt && s.moonAlt > 0) up += M.K.stepMin;
  }
  return { up, illum };
}

// The planner: the clicked object through a session from the start time on the evening's date (a time before noon is
// the next morning; this device's clock), with the combination picked above.
function drawPlan() {
  const tb = $("planT"), c = res && res.combos[+$("combo").value], ob = objs && objs[target];
  tb.textContent = "";
  $("pexp").max = M.expOf(res.p);
  if (!$("pexp").value || +$("pexp").value > M.expOf(res.p)) $("pexp").value = M.expOf(res.p);
  $("planTarget").textContent = ob ? t("planTarget", [ob.m ? "M " + ob.m : "", ob.name, ob.common].filter(Boolean).join(" · "), comboLabel(c)) : t("planPick");
  $("planMsg").textContent = "";
  if (!ob) return;
  if (!res.site) { $("planMsg").textContent = t("noSite"); return; }
  const exp = +$("pexp").value, n = +$("pn").value, tm = /^(\d{2}):(\d{2})/.exec($("t0").value);
  if (!(exp >= 1 && exp <= M.expOf(res.p))) { $("planMsg").textContent = t("bad", $("pexp").closest("label").querySelector("span").textContent); return; }
  if (!(Number.isInteger(n) && n >= 1 && n <= M.K.maxFrames)) { $("planMsg").textContent = t("bad", $("pn").closest("label").querySelector("span").textContent); return; }
  if (!tm) { $("planMsg").textContent = t("bad", $("t0").closest("label").querySelector("span").textContent); return; }
  const sb = M.presetSb(res.p, c.o, ob);
  if (sb == null) { $("planMsg").textContent = t(ob.group === M.OCL ? "planStars" : "noSb"); return; }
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

async function calculate() {
  const r = read();
  if (r.bad) { $("msg").textContent = t("bad", r.bad); return; }
  const id = ++run, { p, site } = r;
  Rig.store({ ...p, lat: $("lat").value, lon: $("lon").value });
  $("msg").textContent = t("busy");
  await dataReady;
  const combos = M.combos(p);
  res = { p, combos, site, tonight: null, best: null, scanned: false };
  const sel = $("combo"), prev = sel.value;
  sel.textContent = "";
  combos.forEach((c, i) => sel.add(new Option(comboLabel(c), i)));
  sel.value = prev !== "" && +prev < combos.length ? prev : "0";
  if (!objs || !site) { $("msg").textContent = ""; draw(); return; }
  const night = M.darkMinutes(objs, site.lat, site.lon, site.y, site.m, site.d);
  res.tonight = night.mins; res.dark = night.dark; res.moon = moonNight(site);
  res.best = new Int32Array(objs.length); res.bestK = new Uint8Array(objs.length);
  draw();
  // The year (one night a week, as reach_estimate.py), a few nights per frame so the page stays responsive.
  for (let k = 0; k < 365; k += 7) {
    const m = k ? M.darkMinutes(objs, site.lat, site.lon, site.y, site.m, site.d + k).mins : night.mins;
    for (let i = 0; i < m.length; i++) if (m[i] > res.best[i]) { res.best[i] = m[i]; res.bestK[i] = k / 7; }
    if (k % 28 === 21) {
      $("msg").textContent = t("yearBusy", Math.round(100 * k / 365));
      await new Promise((ok) => setTimeout(ok));
      if (id !== run) return;
    }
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
const kept = Rig.stored();
Rig.fill(Object.assign({}, M.DEFAULTS, kept));
for (const k of ["lat", "lon"]) if (kept[k] != null) $(k).value = kept[k];
const now = new Date();
$("date").value = now.getFullYear() + "-" + String(now.getMonth() + 1).padStart(2, "0") + "-" + String(now.getDate()).padStart(2, "0");
$("f").onsubmit = (e) => { e.preventDefault(); calculate(); };
$("reset").onclick = () => { Rig.fill(M.DEFAULTS); calculate(); };
$("combo").onchange = () => { drawCombos(); drawList(); drawPlan(); };
$("combos").onclick = (e) => {
  const tr = e.target.closest("tr[data-i]");
  if (tr) { $("combo").value = tr.dataset.i; drawCombos(); drawList(); drawPlan(); }
};
$("list").onclick = (e) => {
  const tr = e.target.closest("tr[data-k]");
  if (tr) { target = +tr.dataset.k; drawList(); drawPlan(); $("planTarget").scrollIntoView({ block: "nearest" }); }
};
$("plan").onclick = () => { if (res) drawPlan(); };
$("q").oninput = $("only").onchange = drawList;
$("gps").onclick = () => {
  if (!navigator.geolocation) { $("gpsMsg").textContent = t("gpsFail", "Geolocation"); return; }
  $("gpsMsg").textContent = t("gpsAsk");
  navigator.geolocation.getCurrentPosition((pos) => {
    $("lat").value = pos.coords.latitude.toFixed(3);
    $("lon").value = pos.coords.longitude.toFixed(3);
    $("gpsMsg").textContent = "";
    calculate();
  }, (e) => { $("gpsMsg").textContent = t("gpsFail", e.message || "?"); }, { timeout: 30000, maximumAge: 600000 });
};

init(redrawText).then(() => { redrawText(); calculate(); });
if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {});
