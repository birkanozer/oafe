// The calculator page (calc.html): reads the rig and site, draws the eyepiece x Barlow table and the object list.
// The model is reach.js; nothing leaves the browser (the inputs are kept in localStorage for the next visit).
import * as M from "./reach.js";
import { init, t, lang } from "./text.js";

const $ = (id) => document.getElementById(id);
const KEY = "oafe-calc";
const NUMS = ["d", "fl", "afov", "camFl", "pupil", "pixUm", "w", "h", "sky"];
const LIST_MAX = 100;

let objs = null, dataErr = "";
let res = null; // the last calculation: { p, combos: [{o, label}], site, tonight, dark, best, bestK, scanned }
let run = 0;   // a newer Calculate stops an older year scan

const dataReady = fetch("ngc.json").then((r) => {
  if (!r.ok) throw new Error("HTTP " + r.status);
  return r.json();
}).then((j) => { objs = j.rows.map(M.obj); }).catch((e) => { dataErr = e.message || String(e); });

const num = (x, d) => x.toLocaleString(lang, { minimumFractionDigits: d, maximumFractionDigits: d });
const barlow = (b) => (b === 1 ? t("none") : num(b, b % 1 ? 1 : 0) + "×");
const hm = (n) => {
  const m = Math.round(n * M.K.exp / 60);
  return n * M.K.exp < 60 ? t("sec", n * M.K.exp) : m < 60 ? t("min", m) : t("hmin", Math.floor(m / 60), String(m % 60).padStart(2, "0"));
};

// "25 12.5 8" or "25; 12,5; 8" (a comma inside a number is a decimal comma); null unless 1-8 numbers in [lo, hi].
function list(s, lo, hi) {
  const v = s.split(/[\s;/]+/).filter(Boolean).map((x) => Number(x.replace(",", ".")));
  return v.length && v.length <= 8 && v.every((x) => x >= lo && x <= hi) ? v : null;
}

function fill(v) {
  for (const k of NUMS.concat(["lat", "lon"])) if (v[k] != null) $(k).value = v[k];
  $("eyepieces").value = Array.isArray(v.eyepieces) ? v.eyepieces.join(" ") : v.eyepieces;
  $("barlows").value = Array.isArray(v.barlows) ? v.barlows.join(" ") : v.barlows;
}

// The form as the model's rig plus the site, or the label of the first bad field.
function read() {
  const p = {}, bad = [];
  for (const k of NUMS) {
    const el = $(k), v = Number(el.value);
    if (el.value === "" || !(v >= +el.min && v <= +el.max)) bad.push(k); else p[k] = v;
  }
  p.eyepieces = list($("eyepieces").value, 2, 60);
  p.barlows = list($("barlows").value, 0.2, 6);
  if (!p.eyepieces) bad.push("eyepieces");
  if (!p.barlows) bad.push("barlows");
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

function save() {
  const v = {};
  for (const k of NUMS.concat(["lat", "lon", "eyepieces", "barlows"])) v[k] = $(k).value;
  try { localStorage.setItem(KEY, JSON.stringify(v)); } catch (e) { /* not kept */ }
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
    td(tr, t("combo", num(o.e, o.e % 1 ? 1 : 0), barlow(o.b)));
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
    const ok = fits && res.tonight && res.tonight[k] > 0 && res.tonight[k] >= n * M.K.exp / 60;
    if (only && !ok) continue;
    rows.push({ k, ob, n: fits ? n : Infinity, ok });
  }
  rows.sort((a, b) => (b.ok - a.ok) || (a.n - b.n) || (a.ob.mag ?? 99) - (b.ob.mag ?? 99));
  $("listInfo").textContent = t("listCount", Math.min(rows.length, LIST_MAX), rows.length);
  tb.textContent = "";
  const h = tb.createTHead().insertRow();
  td(h, t("thName"), true); td(h, t("thType"), true); td(h, t("thPresets", M.K.exp), true);
  if (res.tonight) { td(h, t("thUp"), true); td(h, t("thBest"), true); }
  const body = tb.createTBody();
  for (const r of rows.slice(0, LIST_MAX)) {
    const ob = r.ob, tr = body.insertRow();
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
    $("night").textContent = t("night", new Date(Date.UTC(s.y, s.m - 1, s.d)).toLocaleDateString(lang, { timeZone: "UTC", dateStyle: "long" }), num(res.dark / 60, 1));
    for (const c of res.combos) c.cnt = M.count(res.p, c.o, objs, res.tonight, res.best);
  } else $("night").textContent = objs ? t("noSite") : t("noData", dataErr || "…");
  drawCombos();
  $("list").closest("section").querySelectorAll("h2, .grid, label, #listInfo, #list").forEach((el) => { el.hidden = !objs; });
  drawList();
}

async function calculate() {
  const r = read();
  if (r.bad) { $("msg").textContent = t("bad", r.bad); return; }
  save();
  const id = ++run, { p, site } = r;
  $("msg").textContent = t("busy");
  await dataReady;
  const combos = [];
  for (const e of p.eyepieces) for (const b of p.barlows) combos.push({ o: M.optics(p, e, b) });
  res = { p, combos, site, tonight: null, best: null, scanned: false };
  const sel = $("combo"), prev = sel.value;
  sel.textContent = "";
  combos.forEach((c, i) => sel.add(new Option(t("combo", num(c.o.e, c.o.e % 1 ? 1 : 0), barlow(c.o.b)), i)));
  sel.value = prev !== "" && +prev < combos.length ? prev : "0";
  if (!objs || !site) { $("msg").textContent = ""; draw(); return; }
  const night = M.darkMinutes(objs, site.lat, site.lon, site.y, site.m, site.d);
  res.tonight = night.mins; res.dark = night.dark;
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
  $("assumed").textContent = t("assumed", M.K.exp, M.K.maxFrames);
  if (res) {
    [...$("combo").options].forEach((op, i) => { const o = res.combos[i].o; op.text = t("combo", num(o.e, o.e % 1 ? 1 : 0), barlow(o.b)); });
    draw();
  }
}

let stored = null;
try { stored = JSON.parse(localStorage.getItem(KEY) || "null"); } catch (e) { stored = null; }
fill(Object.assign({}, M.DEFAULTS, stored || {}));
const now = new Date();
$("date").value = now.getFullYear() + "-" + String(now.getMonth() + 1).padStart(2, "0") + "-" + String(now.getDate()).padStart(2, "0");
$("f").onsubmit = (e) => { e.preventDefault(); calculate(); };
$("reset").onclick = () => { fill(Object.assign({}, M.DEFAULTS, { lat: $("lat").value, lon: $("lon").value })); calculate(); };
$("combo").onchange = () => { drawCombos(); drawList(); };
$("combos").onclick = (e) => {
  const tr = e.target.closest("tr[data-i]");
  if (tr) { $("combo").value = tr.dataset.i; drawCombos(); drawList(); }
};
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
