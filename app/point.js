// Point: the Arrived card (after a GoTo with the camera on an eyepiece: Iris's automatic Centre, then one frame),
// Camera view, RA/Dec editors, the catalog search (common names first; with the object catalog on the card, GET
// /api/objects too), the confirm card (Alt, Az, Sun distance, the ready-made session), its star chart (GET /api/stars,
// Wide, the reachable objects marked) and GO / SYNC. What the active optics preset can reach (m22,
// plans/m22-reach-filter/design.md): the object catalog read once per page load (GET /api/objects?raw=1), the switch on
// the search, the Tonight / Next 5 nights lists and the site's sky; the model is reachplan.js.
import { t, getLang, errText } from "./text.js";
import { send } from "./lx.js";
import { $, notify, S, L, lockText, on, emit, el, fillGrid, fmtDeg, stopMark, stopped, getJson, postJson, setText, sleep, fetchApi, runFile, darkCheck } from "./ui.js";
import * as A from "./astro.js";
import { OBJECTS } from "./catalog.js";
import { oneFrame, centreText, targetOf, utcNow, sesBusy } from "./cam.js";
import { getOptics, presetName } from "./optics.js";
import { refusedText } from "./prime.js";
import { tonight, skyOf } from "./images.js";
import { PLAN, opticsOf, rigKey, matrix, reachable, nightScan, pickPreset, planOf, fitsCard, parseObjects, pairsOf, idKey, byKey, byFit, tick, haveOf } from "./reachplan.js";

const SUN_LIMIT = 15; // the firmware's GoTo check (core/ui/SkyMath.cpp)
let target = null; // {name, meta, label, id, kind: object|solar|typed, get: (jd) => {ra, dec} of date, j2000?}
let cache = null; // the list's positions, recomputed every 30 s
let camOk = false, objOk = false; // GET /api/cam, /api/catalog "objects" (read when Point opens)

const minAlt = () => {
  const r = S.rows.find((x) => x.key === "minalt");
  return r ? r.value : 0;
};
const nameOf = (o) => (getLang() === "tr" ? o.nameTr : o.name);
const site = () => S.site || { lat: 0, lonEast: 0 };
const eyepiece = () => camOk && (getOptics() || {}).position !== "finder";
const typeText = (o) => (o.type ? t("ty_" + o.type) : o.rawType || "");
// The catalog number beside the common name ("M42 · Nebula"); none when the name is the number.
const metaOf = (o) => [...(o.ids || []), typeText(o)].filter(Boolean).join(" · ");
// Of date -> J2000 (one step back through astro.js's precession: arcsecond-close over decades), for /api/stars.
// ponytail: one fixed-point step, no rigorous inverse; upgrade: the inverse rotation if the chart ever needs arcseconds.
function j2000(p, jd) {
  const q = A.precess(p.ra, p.dec, jd);
  return { ra: A.norm360(p.ra - (((q.ra - p.ra + 540) % 360) - 180)), dec: p.dec - (q.dec - p.dec) };
}

// Sun, Moon and planets first, then the catalog; each with its position of date and altitude now.
function objects() {
  const jd = A.jdOf(new Date());
  if (cache && jd - cache.jd < 30 / 86400) return cache.list;
  const s = site();
  const sky = ["sun", "moon", ...A.PLANETS].map((id) => ({
    id, name: t("b_" + id), nameTr: t("b_" + id), type: id === "sun" || id === "moon" ? id : "planet", mag: -30, kind: "solar",
    get: (j) => A.body(id, j, s.lat, s.lonEast),
  }));
  const list = [...sky, ...OBJECTS.map((o) => ({ ...o, kind: "object", ids: o.id !== o.name && o.type !== "star" ? [o.id] : [],
    j2000: { ra: o.ra, dec: o.dec }, get: (j) => A.precess(o.ra, o.dec, j) }))].map(withAlt(jd));
  cache = { jd, list };
  return list;
}
const withAlt = (jd) => (o) => {
  const p = o.get(jd), s = site();
  return { ...o, alt: A.altAz(p.ra, p.dec, s.lat, A.lst(jd, s.lonEast)).alt };
};

// ---- Search "from the card": the object catalog on Iris (OpenNGC with common names), debounced ----
// OpenNGC types -> the page's type texts; the rest show as OpenNGC writes them. Cl+N as reachplan.js plans it: an open
// cluster, except M 42.
const NGC_TYPE = { G: "gx", GPair: "gx", GTrpl: "gx", GGroup: "gx", OCl: "oc", GCl: "gc", PN: "pn", SNR: "sn", Neb: "neb",
  HII: "neb", EmN: "neb", RfN: "neb", "Cl+N": "oc", DrkN: "neb", "*": "star", "**": "ds", "*Ass": "ast" };
let card = { q: "", list: [] }, cardTimer = 0, cardSeq = 0;
function cardObj(c) {
  const m = c.m ? "M" + c.m : "", name = (c.names && c.names[0]) || m || c.id;
  return { id: m || c.id, name, nameTr: name, type: +c.m === 42 ? "neb" : NGC_TYPE[c.type] || "", rawType: c.type, mag: typeof c.mag === "number" ? c.mag : 99,
    kind: "object", card: true, ids: [m, c.id].filter((x) => x && x !== name), j2000: { ra: c.ra, dec: c.dec },
    get: (j) => A.precess(c.ra, c.dec, j) };
}
function cardSearch(q) {
  clearTimeout(cardTimer);
  if (!objOk || !/^[A-Za-z0-9 '\-.&+]{1,32}$/.test(q)) return void (card = { q: "", list: [] });
  if (card.q === q) return;
  cardTimer = setTimeout(async () => {
    const my = ++cardSeq;
    const j = await getJson("/api/objects?q=" + encodeURIComponent(q) + "&limit=20");
    if (my !== cardSeq) return;
    const jd = A.jdOf(new Date());
    card = { q, list: j && j.results ? j.results.map(cardObj).map(withAlt(jd)) : [] }; // none (busy, an error): the built-in list
    renderList();
  }, 300);
}

function renderList() {
  const raw = $("ptSearch").value.trim().replace(/\s+/g, " "), q = raw.toLowerCase();
  const qId = q.replace(/\s/g, "");
  if (mode && (reachWhy() || nightWhy())) mode = "";
  renderReach();
  if (mode) return void renderNights(q);
  nightsSeq++; // a list build still running ends: the search list is shown
  if (!reachWhy() && !nightWhy()) ensureScan(1); // tonight's Moon for every plan shown (once; it renders again when done)
  const up = $("ptUp").checked, r = $("ptOnly").checked && !reachWhy() ? rigOf() : null;
  // the switch hides only the table's objects it cannot reach; the Sun, Moon, planets, stars and the rest stay, unmarked
  const shows = (o) => { const ob = tableOf(o); return !r || !ob || reachable(r.mx.get(ob.id)); };
  let list = objects().filter((o) => (!up || o.alt > 0) && shows(o));
  if (q) list = list.filter((o) => o.id.toLowerCase() === qId || o.name.toLowerCase().includes(q) ||
    o.nameTr.toLowerCase().includes(q) || (qId.length > 1 && o.id.toLowerCase().startsWith(qId)));
  else list = list.slice().sort((a, b) => a.mag - b.mag);
  list = list.slice(0, 40);
  cardSearch(raw);
  if (q && card.q === raw) { // after the built-in ones, without the objects already listed
    const ids = new Set(list.map((o) => o.id.toLowerCase())), names = new Set(list.map((o) => o.name.toLowerCase()));
    list.push(...card.list.filter((o) => (!up || o.alt > 0) && shows(o) && !ids.has(o.id.toLowerCase()) && !names.has(o.name.toLowerCase())));
  }
  $("ptList").replaceChildren(...list.map((o) => {
    const ob = r && tableOf(o), p = ob ? planAt(ob, R.pairs, scan && scan.rig === r ? 0 : -1, false) : null;
    return el("li", { onclick: () => pick(o) },
      el("span", { class: "name" }, nameOf(o), el("span", { class: "meta" }, [metaOf(o), o.card ? t("ptFromCard") : ""].filter(Boolean).join(" · ")),
        p ? el("span", { class: "meta" }, "✓ " + planText(p)) : ""),
      el("span", { class: "meta" }, (o.mag > -30 && o.mag < 99 ? o.mag.toFixed(1) + " · " : "") + fmtDeg(o.alt, 0)));
  }));
}

// ---- What the active optics preset can reach ----
const keep = (k, v) => { try { localStorage.setItem(k, v); } catch (e) { /* not kept */ } };
const kept = (k) => { try { return localStorage.getItem(k); } catch (e) { return null; } };
// The site's sky (SQM), per phone and origin; 20.5 until set.
const skyNow = () => { const v = +kept("oac-reach-sky"); return v >= 16 && v <= 22.5 ? v : 20.5; };
// The object catalog (state: "" not read yet, loading, ok, v1, none, bad, fail), its records by idKey, the Frame
// presets (pairs) and their dark marks, the card's free MB (null: not known).
const R = { state: "", table: null, keys: new Map(), pairs: [], have: "", freeMB: null };
let rig = null; // {key, o, sky, table, po, mx}: the active preset as the model's rig, the frames each record needs
let mode = ""; // the list: "" the search, "tonight", "next5"
let scan = null, scanBusy = false; // {rig, night, n, list: [{ob, mins, moon, best}], byId}: the nights of the reachable records
const LIST_MAX = 40, HINT_WALK = 200;
$("ptOnly").checked = kept("oac-reach-only") === "1";

// Once per page load (the browser revalidates by the ETag: 304 when the catalog is unchanged). v1 or none: the rebuild
// line, no download. A STOP or another page aborts it: the next Point open asks again.
async function loadTable(cat) {
  if (!cat) return; // no answer: as it was
  const c = cat.objects;
  if (!c || !c.present || c.ver === 1) {
    Object.assign(R, { state: c && c.present ? "v1" : "none", table: null, keys: new Map() });
    return;
  }
  if (R.table || R.state === "loading") return;
  R.state = "loading";
  renderReach();
  let res = null;
  try {
    res = await fetchApi("/api/objects?raw=1", { ms: 60000, long: true }, async (r) => (r.status === 200 ? parseObjects(await r.arrayBuffer()) : null));
  } catch (e) { /* aborted or no answer */ }
  // the parse, the index and the first matrix (in the render) each in a task of its own: a STOP waits for one at most
  await tick();
  const state = !res ? "fail" : res.err ? "bad" : res.ver !== 2 ? "v1" : "ok";
  if (state === "ok") {
    const keys = byKey(res.objs);
    await tick();
    Object.assign(R, { table: res, keys });
  }
  R.state = state;
  if (state === "ok") emit("reach");
  if (S.page === "point") { renderList(); renderConfirm(); }
}
function rigOf() {
  const op = getOptics(), sky = skyNow();
  if (!R.table) return null;
  const key = rigKey(op, sky);
  if (!rig || rig.key !== key || rig.table !== R.table) {
    const po = op ? opticsOf(op, op.active, sky) : null;
    rig = { key, o: op, sky, table: R.table, po, mx: po && po.p ? matrix(R.table.objs, po.p, po.o) : null };
  }
  rig.o = op;
  return rig;
}
// Why nothing can be judged ("" when it can): the catalog, then the optics preset.
function reachWhy() {
  const s = { v1: "ptRebuild", none: "ptRebuild", bad: "ptCatBad", loading: "ptCatLoading", fail: "ptCatFail" }[R.state];
  if (s) return t(s);
  const r = rigOf();
  return !r ? " " : !r.po ? t("ptNoOptics") : r.po.finder ? t("ptFinder") : "";
}
// Why the night lists are off: no site, clock or home (Motus's setup lock words).
const nightWhy = () => (!S.site ? t("lkSite") : !L.clock() || !L.setup() ? lockText() || t("bClock") : "");
const tableOf = (o) => (o.kind === "object" && o.type !== "star" ? R.keys.get(idKey(o.id)) : null);
// Whether {exp, gain} has a master dark (the Frame presets' marks): true, false, null (not known).
// The ready-made session of record ob from pairs, under the Moon of the scanned night (-1: none, a clear sky); hint:
// from now (that night's date) at the site. {plan..., ob, night} or null.
function planAt(ob, pairs, night, hint) {
  const sc = night >= 0 && scan && scan.byId.get(ob.id), pick = pickPreset(pairs, rig.po.p, rig.po.o, ob, sc ? sc.moon[night] : 1);
  if (!pick) return null;
  // tonight from now; a later night from its local noon (the hint looks ahead from there into that night)
  const t0 = night > 0 && scan ? Date.parse(scan.night + "T12:00:00Z") + night * 864e5 - (S.site ? S.site.lonEast : 0) * 240000 : Date.now();
  const now = hint && S.site && L.clock() ? { lat: S.site.lat, lonEast: S.site.lonEast, t: t0 } : null;
  return { ...planOf(ob, pick, now), ob, night };
}
// The ready-made session for target tg ({id}, as pick and the GoTo name it) from pairs (the Frame presets): when its
// record is in the table and reachable with the active preset; tonight's Moon once Tonight was worked out. The Point
// list, the confirm card and the Camera page's picker all take it from here.
export function planFor(tg, pairs, hint = true) {
  const ob = tg && tg.id && !reachWhy() ? R.keys.get(idKey(tg.id)) : null;
  return ob && reachable(rig.mx.get(ob.id)) ? planAt(ob, pairs, scan && scan.rig === rig ? 0 : -1, hint) : null;
}
export const HINT = { flip: "ptFlip", long: "ptLong", gone: "ptGone" }; // planOf's hints as text keys (ses.js too)
export const dur = (s) => { const m = Math.max(1, Math.round(s / 60)); return m < 60 ? t("ptM", m) : t("ptHM", Math.floor(m / 60), m % 60); };
const planText = (p) => t("ptPlanShort", p.exp, p.gain, p.frames) + " · " + dur(p.shootS);
const notes = (p) => [p.capped ? t("ptCapped", Math.floor(p.snr)) : "", p.hint ? t(HINT[p.hint]) : "",
  { true: t("ptDarkOk"), false: t("ptNoDark") }[haveOf(R.pairs, R.have, p.exp, p.gain)] || ""].filter(Boolean);

// The nights of every reachable record, n nights from Iris's night (tonight), one night per chunk.
async function ensureScan(n) {
  const r = rigOf(), night = tonight();
  if (scan && scan.rig === r && scan.night === night && scan.n >= n) return;
  if (scanBusy) return;
  scanBusy = true;
  let done = false; // a scan that threw renders nothing more (no retry loop)
  try {
    const objs = R.table.objs.filter((ob) => reachable(r.mx.get(ob.id)));
    const res = await nightScan(objs, S.site, new Date(night + "T00:00:00Z"), n, r.po);
    if (rig === r) {
      const list = objs.map((ob, k) => ({ ob, ...res[k] }));
      scan = { rig: r, night, n, list, byId: new Map(list.map((x) => [x.ob.id, x])) };
    }
    done = true;
  } finally {
    scanBusy = false;
  }
  if (done && S.page === "point") { renderList(); renderConfirm(); } // a rig changed meanwhile: this starts its scan
}
const matchOb = (ob, q, qId) => !q || idKey(ob.id).toLowerCase().includes(qId) || (ob.m && "m" + ob.m === qId) ||
  ob.names.some((x) => x.toLowerCase().includes(q));
// Tonight: listed when up in the dark tonight; Next 5 nights: on any of them, at its best night. Fits first by shooting
// time, then the hinted and capped ones.
let nightsSeq = 0, base = null; // base: {scan, n, pairs, rows} the listed records with their plans (no hints), sorted
async function renderNights(q) {
  const n = mode === "next5" ? 5 : 1, my = ++nightsSeq;
  if (!(scan && scan.rig === rigOf() && scan.night === tonight() && scan.n >= n)) {
    $("ptList").replaceChildren();
    $("ptReach").textContent = t("ptWorking");
    ensureScan(n);
    return;
  }
  // in pieces with a tick between them (a few thousand records: about 100 ms on a desktop in one go), so STOP stays live
  if (!base || base.scan !== scan || base.n !== n || base.pairs !== R.pairs) {
    const rows = [];
    let k = 0;
    for (const s of scan.list) {
      if (++k % 200 === 0 && (await tick(), my !== nightsSeq)) return;
      const night = n === 1 ? (s.mins[0] > 0 ? 0 : -1) : s.best, plan = night < 0 ? null : planAt(s.ob, R.pairs, night, false);
      if (plan) rows.push({ ob: s.ob, plan });
    }
    base = { scan, n, pairs: R.pairs, rows: rows.sort(byFit) };
  }
  const qId = q.replace(/\s/g, ""), rows = base.rows.filter((r) => matchOb(r.ob, q, qId)).map((r) => ({ ...r }));
  // shortcut: the hints (up to ~160 sky positions each) only for the rows in time order until LIST_MAX fit (HINT_WALK at
  // most); the rest are not shown. Upgrade: a Worker if the bench shows a long list is needed.
  let fit = 0, i = 0;
  for (; i < rows.length && i < HINT_WALK && fit < LIST_MAX; i++) {
    if (i % 10 === 9 && (await tick(), my !== nightsSeq)) return;
    rows[i].plan = planAt(rows[i].ob, R.pairs, rows[i].plan.night, true);
    if (!rows[i].plan.hint && !rows[i].plan.capped) fit++;
  }
  if (my !== nightsSeq || !mode) return;
  // after midnight an evening object has set: "gone" is not tonight (Next 5 nights shows it with the note)
  const shown = rows.slice(0, i).filter((r) => n > 1 || r.plan.hint !== "gone").sort(byFit).slice(0, LIST_MAX);
  if (!shown.length) $("ptReach").textContent = t("ptNone");
  $("ptList").replaceChildren(...shown.map(({ ob, plan }) => {
    const o = cardObj(ob);
    return el("li", { onclick: () => pick(o) },
      el("span", { class: "name" }, nameOf(o), el("span", { class: "meta" }, metaOf(o)),
        el("span", { class: "meta" }, [planText(plan), ...notes(plan)].join(" · "))),
      el("span", { class: "meta" }, n > 1 ? nightDate(plan.night) : ob.mag != null ? ob.mag.toFixed(1) : ""));
  }));
}
const nightDate = (i) => new Date(Date.parse(scan.night + "T12:00:00Z") + i * 864e5)
  .toLocaleDateString(getLang(), { month: "short", day: "numeric", timeZone: "UTC" });

// The switch, the list buttons, the sky button and the line under them (why they are off, else the estimate label).
function renderReach() {
  const why = reachWhy(), nw = why || nightWhy();
  $("ptOnly").disabled = !!why;
  $("ptTonight").disabled = $("ptNext5").disabled = !!nw;
  for (const [id, m] of [["ptTonight", "tonight"], ["ptNext5", "next5"]]) {
    $(id).classList.toggle("on", mode === m);
    $(id).setAttribute("aria-pressed", String(mode === m));
  }
  $("ptSkyBtn").textContent = t("ptSkyBtn", skyNow().toFixed(1));
  const pr = !why && rig.o.presets[rig.o.active];
  $("ptReach").textContent = why.trim() || [nw, (pr ? presetName(pr) + " · " : "") + t("ptEst", PLAN.label)].filter(Boolean).join(" ");
}

// ---- The site's sky: typed, or the sky meter's newest value offered (never applied unasked) ----
function setSky(v) {
  keep("oac-reach-sky", v.toFixed(1));
  notify("ptSkyLabel", "");
  $("ptSkyIn").value = v.toFixed(1);
  renderList();
  renderConfirm();
}
// The newest sky value of the 5 newest light sessions' texts (one at a time): {sqm, flags, night} or null.
async function measuredSky() {
  const j = await getJson("/api/images"), runs = [];
  for (const n of (j && j.nights) || []) {
    for (const it of (n.sessions && n.sessions.items) || []) {
      if (runs.length < 5 && it.txt && !it.running) runs.push([n.night, "OAC/NIGHTS/" + n.night + "/RAWS/" + it.name + "/" + runFile(it.name, "txt")]);
    }
  }
  for (const [night, path] of runs) {
    const v = await skyOf(path);
    if (v && Number.isFinite(v.sqm)) return { ...v, night };
  }
  return null;
}
let skySeq = 0;
$("ptSkyBtn").onclick = async () => {
  const open = $("ptSky").hidden, box = $("ptSkyOffer"), my = ++skySeq;
  $("ptSky").hidden = !open;
  $("ptSkyBtn").setAttribute("aria-expanded", String(open));
  if (!open) return;
  $("ptSkyIn").value = skyNow().toFixed(1);
  box.textContent = t("fsLoading");
  const m = await measuredSky();
  if (my !== skySeq || $("ptSky").hidden) return;
  if (!m) return void (box.textContent = t("ptSkyNone"));
  const bright = m.flags.includes("moon") || m.flags.includes("twilight");
  box.replaceChildren(t(m.flags.includes("floor") ? "ptSkyFloor" : "ptSkyMeasured", m.sqm.toFixed(1), m.night) +
    (bright ? " " + t("ptSkyBright") : "") + " ",
  el("button", { type: "button", onclick: () => setSky(Math.min(22.5, Math.max(16, m.sqm))) }, t("ptSkyUse")));
};
$("ptSkyIn").onchange = () => {
  const v = +$("ptSkyIn").value;
  if (!(v >= 16 && v <= 22.5) || $("ptSkyIn").value === "") notify("ptSkyLabel", t("ptSkyBad"));
  else setSky(v);
};
$("ptOnly").onchange = () => { keep("oac-reach-only", $("ptOnly").checked ? "1" : "0"); renderList(); };
for (const [id, m] of [["ptTonight", "tonight"], ["ptNext5", "next5"]]) $(id).onclick = () => { mode = mode === m ? "" : m; renderList(); };

function pick(o) {
  const name = nameOf(o), meta = metaOf(o);
  // label and id: the Camera page's target line ("Orion Nebula (M42)") and the session's target name (M42, MOON)
  target = { name, meta, label: o.ids && o.ids.length ? name + " (" + o.ids[0] + ")" : name, id: idKey(o.id), kind: o.kind || "object", get: o.get, j2000: o.j2000 };
  const p = o.get(A.jdOf(new Date()));
  $("ptRa").value = A.fmtRa(p.ra);
  $("ptDec").value = A.fmtDec(p.dec, ":");
  renderConfirm();
}

$("ptCheck").onclick = () => {
  const ra = A.parseSexa($("ptRa").value), dec = A.parseSexa($("ptDec").value);
  if (!(ra >= 0 && ra < 24) || !(dec >= -90 && dec <= 90)) return notify("ptCoords", t("ptBad"));
  target = { name: A.fmtRa(ra * 15) + " " + A.fmtDec(dec, ":"), meta: "", kind: "typed", get: () => ({ ra: ra * 15, dec }) };
  notify("ptCoords", "");
  renderConfirm();
};

function renderConfirm() {
  $("ptConfirm").hidden = !target;
  if (!target) return;
  const jd = A.jdOf(new Date()), s = site(), p = target.get(jd), sun = A.sun(jd);
  const h = A.altAz(p.ra, p.dec, s.lat, A.lst(jd, s.lonEast)), sd = A.separation(p.ra, p.dec, sun.ra, sun.dec);
  $("ptName").textContent = target.name;
  $("ptMeta").textContent = target.meta;
  fillGrid($("ptInfo"), [[t("ra"), A.fmtRa(p.ra), "help_ra"], [t("dec"), A.fmtDec(p.dec, ":"), "help_dec"],
    [t("alt"), fmtDeg(h.alt), "help_alt"], [t("az"), fmtDeg(h.az), "help_az"], [t("sunDist"), fmtDeg(sd), "help_sunDist"]]);
  const w = [];
  if (!S.site) w.push(t("wNoSite"));
  if (sd < SUN_LIMIT) w.push(t("wSun"));
  else if (h.alt < minAlt()) w.push(t("wLow", minAlt()));
  if (lockText()) w.push(lockText());
  else if (!L.noFault()) w.push(t("stFault"));
  $("ptWarn").textContent = w.join(" ");
  const rp = target.kind === "object" ? planFor(target, R.pairs) : null, fit = rp && R.freeMB != null ? fitsCard(rp, R.freeMB) : null;
  $("ptPlan").textContent = !rp ? "" : [t("ptReady", rp.exp, rp.gain, rp.frames, dur(rp.shootS), dur(rp.totalS), Math.max(0.1, rp.mb / 1000).toFixed(1)),
    ...notes(rp), fit && !fit.frames ? t("ptCardFull") : fit && fit.shortened ? t("ptCardShort", fit.frames) : "",
    t("ptEst", PLAN.label)].filter(Boolean).join(" · ") + ". " + t("ptReadyStart");
  $("ptGo").disabled = $("ptSync").disabled = !L.goto() || L.moving(); // the LCD's locks (docs/lx200-extensions.md)
  $("ptChart").hidden = target.kind === "solar"; // the Sun, Moon and planets move against the star field
}

// :MS# refusals (docs/lx200-extensions.md), the firmware's and Iris's own.
export const MS_REPLY = {
  "1Driver fault": "msFault", "1Set date and time first": "bClock", "1Invalid target": "msInvalid",
  "1Too close to the Sun": "wSun", "1Below minimum altitude": "msLow", "1Queue full": "msQueue", "1Stopped": "msStopped",
  "1Target expired": "msExpired", "1Set the site first": "lkSite", "1Set home first": "lkHome", "1Not in control": "msNotPrime",
  "1LCD in use": "bLcd",
};
// m: the caller's stopMark(); a STOP since sends nothing more (false).
export async function setTarget(p, m) {
  return !stopped(m) && (await send(":Sr" + A.fmtRa(p.ra) + "#")) === "1" && !stopped(m) &&
    (await send(":Sd" + A.fmtDec(p.dec) + "#")) === "1" && !stopped(m);
}
$("ptGo").onclick = async () => {
  if (!target) return;
  notify("go", "");
  $("ptMsg").textContent = "…";
  await goTo().finally(() => { $("ptMsg").textContent = ""; });
};
async function goTo() {
  const tg = target, p = tg.get(A.jdOf(new Date()));
  const m = stopMark(), eye = eyepiece();
  const before = eye ? await getJson("/api/cam/frame") : null; // the automatic Centre's count before this GoTo
  // The kind of target, so Iris skips its automatic Centre for the Sun, Moon, planets and typed positions.
  await postJson("/api/cam/frame", { mark: tg.kind, ra: +p.ra.toFixed(5), dec: +p.dec.toFixed(5) });
  if (!(await setTarget(p, m))) return notify("go", stopped(m) ? "" : refusedText("ptRefused"));
  const r = await send(":MS#");
  if (r === "0") S.goto = { label: tg.label || tg.name, id: tg.id || "", name: tg.name || "", ra: p.ra, dec: p.dec }; // cam.js
  if (r !== "0") return notify("go", r === null ? t("noReply") : MS_REPLY[r] ? t(MS_REPLY[r]) : t("msOther", r.slice(1)));
  if (!eye) return notify("go", t("msOk", tg.name), true);
  target = null; // the card at the top takes over: the confirm card would cover it
  renderConfirm();
  arrive(tg.name, before && before.centre ? before.centre.seq : null, m);
}
$("ptSync").onclick = async () => {
  if (!target) return;
  const tg = target, p = tg.get(A.jdOf(new Date()));
  const r = await send(":SY" + A.fmtDec(p.dec) + "." + A.fmtRa(p.ra) + "#");
  notify("sync", r === "1" ? t("syncOk", tg.name) : lockText() || refusedText("ptRefused"), r === "1");
};
$("ptCancel").onclick = () => {
  target = null;
  renderConfirm();
};

// ---- Arrived card / Camera view: in the page flow at the top. After a GoTo: the slew, Iris's automatic Centre (its
// progress or why it skipped), then one frame. Camera view: one fresh frame. Centre on target: Iris's Centre, then
// one frame. Each run has a number; Close, leaving the page or a STOP ends it. ----
let arrN = 0, arrUrl = "", centreRun = 0;
const ARR_END = ["done", "failed", "skipped"];
function arrOpen(head) {
  setText($("arrH"), head);
  $("arrCard").hidden = false;
  arrStarted = arrReady = false;
  renderArrStart();
  $("ptCamRow").hidden = true;
  $("arrTL").textContent = $("arrBL").textContent = "";
  window.scrollTo({ top: 0, behavior: "smooth" });
  return ++arrN;
}
function arrBusy(b) {
  $("arrCentre").disabled = $("arrStart").disabled = b; // the slew and the automatic Centre hold the camera
}
// The Arrived card's Start (above the frame, on the first screen): the target's ready-made session after this phone's
// GO, the Camera picker's first option; ses.js runs it the same way (card space, dark box, Custom body). Offered only
// once arrive() saw the slew end in Tracking and reached the frame (arrReady): never after a STOP, tracking off, a
// failed slew or Camera view without a GO.
let arrStarted = false, arrReady = false;
function renderArrStart() {
  const tg = targetOf(), p = arrReady && !$("arrCard").hidden && !arrStarted && !sesBusy() && tg && tg.id ? planFor(tg, R.pairs, false) : null;
  $("arrStartRow").hidden = !p;
  if (p) $("arrStart").textContent = t("arrReady", tg.id, p.exp, p.gain, p.frames);
}
$("arrStart").onclick = () => {
  $("arrStart").disabled = true;
  emit("ready:start", (ok) => { // a refusal: its own alert (ses.js)
    $("arrStart").disabled = false;
    if (ok) arrStarted = true;
    if (ok === "dark") { // its dark run first (cap on): the Camera page asks to uncap and start the session after it
      notify("jobDark", t("arrDarkRun"), true);
      location.hash = "#camera";
    } else if (ok) notify("sesTitle", t("arrStarted"), true);
    renderArrStart();
  });
};
function arrEnd() {
  arrN++;
  arrBusy(false);
  if (centreRun) postJson("/api/cam/frame", { centre: false }); // our leased Centre: not left to its lease
  centreRun = 0;
}
// One frame into the card (the centre's last offset beside it, when it has one; why it was skipped stays under it).
async function arrFrame(my, label, c) {
  const skip = c && c.state === "skipped" ? centreText(c) : "";
  $("arrMsg").textContent = [skip, t("arrTaking")].filter(Boolean).join(" · ");
  let f = await oneFrame();
  if (f.error === "busy" && my === arrN) { // the Centre's solve job may hold the camera a moment longer: once more
    await sleep(2000);
    if (my === arrN) f = await oneFrame();
  }
  if (my !== arrN) return f.url && URL.revokeObjectURL(f.url);
  arrBusy(false);
  $("arrMsg").textContent = skip;
  notify("ptCamView", f.url ? "" : t("arrNoFrame", errText(f.error)));
  if (!f.url) return;
  if (arrUrl) URL.revokeObjectURL(arrUrl);
  arrUrl = f.url;
  $("arrImg").src = f.url;
  $("arrTL").textContent = label + (c && c.state === "done" && typeof c.off === "number" ? "\n" + t("camOff", c.off.toFixed(1)) : "");
  $("arrBL").textContent = t("arrOne", f.exp, f.gain);
  $("arrImg").alt = $("arrTL").textContent.replace(/\n/g, ", ") + ", " + $("arrBL").textContent; // the card's content
}
// The next Centre after sequence number seq0 from src ("goto": Iris's automatic one; "page": ours, run renewing its
// lease), until it ends: its progress in the card. -> its last status, or null when none came.
async function arrCentre(my, seq0, src, run, m) {
  const g = run ? null : await getJson("/api/guide");
  const quiet = ((g && g.set && g.set.settle) || 5) * 1000 + 15000; // no Centre after the settle time and more: none comes
  const t0 = Date.now();
  for (let last = null; my === arrN; ) {
    await sleep(1000);
    if (my !== arrN) return null;
    if (stopped(m)) return void ($("arrMsg").textContent = t("fail", errText("stopped")));
    const s = await getJson("/api/cam/frame" + (run ? "?centre=" + run : ""));
    if (my !== arrN) return null;
    if (stopped(m)) continue; // the answer was on its way when the user stopped: as above
    const c = s && s.centre;
    const ours = c && seq0 !== null && c.seq !== seq0 && c.source === src;
    if (ours) {
      last = c;
      $("arrMsg").textContent = centreText(c) || t("arrCentring");
      if (ARR_END.includes(c.state)) { // a failure, or the end of the button's own Centre
        if (c.state === "failed" || (run && c.state === "done")) notify("frCentre", centreText(c), c.state === "done");
        return c;
      }
    } else if (!last && Date.now() - t0 > (run ? 20000 : quiet)) return null;
    if (Date.now() - t0 > 300000) return last;
  }
  return null;
}
// ponytail: the frame comes after the automatic Centre, not before it (a loop start is refused "busy" while its solve
// runs); the card shows the Centre's progress meanwhile.
async function arrive(label, seq0, m) {
  const my = arrOpen(t("arrSlewing", label));
  arrBusy(true);
  $("arrImg").removeAttribute("src");
  $("arrMsg").textContent = "";
  // The slew: Slewing seen, then Tracking (a slew shorter than a poll: Tracking after 4 s). Idle after it: stopped.
  let seen = false;
  for (const t0 = Date.now(); ; ) {
    await sleep(1000);
    if (my !== arrN) return;
    if (stopped(m)) return void ($("arrMsg").textContent = t("fail", errText("stopped")), arrBusy(false));
    const st = S.xu ? S.xu.state : -1;
    if (st === 2) seen = true;
    else if (st === 1 && (seen || Date.now() - t0 > 4000)) break;
    else if (st === 0 && (seen || Date.now() - t0 > 4000)) {
      $("arrMsg").textContent = "";
      arrBusy(false);
      return notify("go", t("msStopped"));
    }
    if (Date.now() - t0 > 600000) return void arrBusy(false);
  }
  setText($("arrH"), t("arrTitle", label));
  $("arrMsg").textContent = t("arrCentring");
  const c = await arrCentre(my, seq0, "goto", 0, m);
  if (my !== arrN || stopped(m)) return;
  arrReady = true;
  renderArrStart();
  arrFrame(my, label, c);
}
$("ptCamBtn").onclick = () => {
  const tg = targetOf(), label = tg ? tg.label : t("ptCamView"), my = arrOpen(t("ptCamView"));
  arrBusy(true);
  arrFrame(my, label, null);
};
$("arrCentre").onclick = async () => {
  const tg = targetOf(), label = tg ? tg.label : "", my = ++arrN, m = stopMark();
  arrBusy(true);
  $("arrMsg").textContent = "";
  notify("frCentre", "");
  const s0 = await getJson("/api/cam/frame");
  const r = await postJson("/api/cam/frame", { centre: true, lease: true, time: utcNow() }); // Motus's target
  if (my !== arrN) return;
  if (r.status !== 202) {
    arrBusy(false);
    return notify("frCentre", t("ctFailed", errText(r.j.error ?? r.status)));
  }
  centreRun = r.j.run || 0;
  const c = await arrCentre(my, s0 && s0.centre ? s0.centre.seq : null, "page", centreRun, m);
  centreRun = 0;
  if (my === arrN && !stopped(m)) arrFrame(my, label, c);
  else arrBusy(false);
};
$("arrCam").onclick = () => { location.hash = "#camera"; };
$("arrX").onclick = () => {
  arrEnd();
  $("arrCard").hidden = true;
  $("arrImg").removeAttribute("src");
  if (arrUrl) URL.revokeObjectURL(arrUrl);
  arrUrl = "";
  renderCamRow();
  $("ptCamBtn").focus({ preventScroll: true });
};
const renderCamRow = () => { $("ptCamRow").hidden = !eyepiece() || !$("arrCard").hidden; };

// ---- Star chart: the stars of the camera field around the target (GET /api/stars: J2000, at most 300, mag 11), or
// 10° with Wide (wide=1, the radius Iris used in its reply), drawn here with the reachable objects of the phone's
// table (solid: listed tonight and it fits; hollow: the rest); tap a star or an object (or arrow keys: the stars) for its
// name, Point here picks it like a catalog entry. ----
let chart = null; // {ra, dec (J2000 centre), r, wide, stars, marks: [{ob, solid}], sel, name}
const cssVar = (n) => getComputedStyle(document.documentElement).getPropertyValue(n).trim();
function chartXY(s) {
  const W = $("chCv").width, k = W / 2 / chart.r, d = ((s.ra - chart.ra + 540) % 360) - 180;
  return [W / 2 - d * Math.cos(chart.dec * Math.PI / 180) * k, W / 2 - (s.dec - chart.dec) * k]; // north up, east left
}
function drawChart() {
  const cv = $("chCv"), c = cv.getContext("2d"), W = cv.width, k = W / 2 / chart.r, o = getOptics();
  c.fillStyle = cssVar("--card");
  c.fillRect(0, 0, W, W);
  c.strokeStyle = cssVar("--bd");
  c.lineWidth = 2;
  // ponytail: the camera field axis-aligned (its rotation on the sky is known only after a solve; upgrade: the last rot).
  if (o && o.fovW > 0) c.strokeRect(W / 2 - (o.fovW * k) / 2, W / 2 - (o.fovH * k) / 2, o.fovW * k, o.fovH * k);
  c.beginPath();
  c.moveTo(W / 2, W / 2 - 24); c.lineTo(W / 2, W / 2 + 24); c.moveTo(W / 2 - 24, W / 2); c.lineTo(W / 2 + 24, W / 2);
  c.stroke();
  c.fillStyle = c.strokeStyle = cssVar("--fg");
  for (const { ob, solid } of chart.marks) {
    const [x, y] = chartXY(ob), [rx, ry] = markR(ob, k);
    c.beginPath();
    c.ellipse(x, y, rx, ry, 0, 0, 7);
    c.globalAlpha = 0.45;
    if (solid) c.fill();
    c.globalAlpha = 1;
    c.stroke();
  }
  for (const s of chart.stars) {
    const [x, y] = chartXY(s);
    c.beginPath();
    c.arc(x, y, Math.max(1.5, (11.5 - s.mag) * 1.1), 0, 7);
    c.fill();
  }
  if (chart.sel) {
    const [x, y] = chartXY(chart.sel);
    c.strokeStyle = cssVar("--fg");
    c.strokeRect(x - 14, y - 14, 28, 28);
  }
}
const starName = (s) => s.name || (s.tyc ? "TYC " + s.tyc : t("chStar", s.mag.toFixed(1)));
// An object's ellipse (px) by its axes, at least 6 px across (no position angle in the table: axis-aligned).
const markR = (ob, k) => {
  const cv = $("chCv"), r0 = (3 * cv.width) / (cv.clientWidth || cv.width); // 3 px on screen, in canvas pixels
  return [Math.max(r0, ((ob.maj || 0) / 120) * k), Math.max(r0, ((ob.min || ob.maj || 0) / 120) * k)];
};
// The reachable records inside the chart, solid when tonight's list holds them and their plan fits.
function chartMarks() {
  if (reachWhy()) return [];
  const W = $("chCv").width, tonightOk = scan && scan.rig === rig && !nightWhy(), out = [];
  for (const ob of R.table.objs) {
    if (Math.abs(ob.dec - chart.dec) > chart.r * 1.5 || !reachable(rig.mx.get(ob.id))) continue;
    const [x, y] = chartXY(ob);
    if (x < -20 || y < -20 || x > W + 20 || y > W + 20) continue;
    const sc = tonightOk && scan.byId.get(ob.id), p = sc && sc.mins[0] > 0 && planAt(ob, R.pairs, 0, true);
    out.push({ ob, solid: !!p && !p.hint && !p.capped });
  }
  return out;
}
function chartPick(s) {
  chart.sel = s;
  drawChart();
  if (s.group !== undefined) { // an object of the table
    const o = cardObj(s), p = planAt(s, R.pairs, scan && scan.rig === rig ? 0 : -1, false);
    $("chInfo").textContent = [nameOf(o), metaOf(o), p ? planText(p) : "", p ? t("ptEst", PLAN.label) : ""].filter(Boolean).join(" · ");
  } else {
    $("chInfo").textContent = [s.name, s.tyc ? "TYC " + s.tyc : "", s.name || s.tyc ? t("chMag", s.mag.toFixed(1)) : t("chStar", s.mag.toFixed(1))]
      .filter(Boolean).join(" · ");
  }
  $("chGo").disabled = false;
}
async function chartLoad() {
  const want = chart, o = getOptics();
  // the camera field's diagonal (Iris caps it to the camera field, 5° at most), or Wide: 10°
  const r = chart.wide ? 10 : o && o.fovW > 0 ? Math.hypot(o.fovW, o.fovH) : 2;
  Object.assign(chart, { r, stars: [], sel: null });
  chart.marks = chartMarks();
  $("chInfo").textContent = t("fsLoading");
  $("chGo").disabled = true;
  $("chWide").classList.toggle("on", chart.wide);
  $("chWide").setAttribute("aria-pressed", String(chart.wide));
  drawChart();
  const j = await getJson("/api/stars?ra=" + chart.ra.toFixed(4) + "&dec=" + chart.dec.toFixed(4) + "&r=" + r.toFixed(3) + (chart.wide ? "&wide=1" : ""));
  if (chart !== want) return;
  if (!j || !j.stars) return void ($("chInfo").textContent = t("chNone"));
  chart.r = j.r > 0 ? j.r : r;
  chart.stars = j.stars.filter((s) => s.mag <= 11).sort((a, b) => a.mag - b.mag);
  chart.marks = chartMarks();
  $("chInfo").textContent = t("chHint", chart.stars.length);
  drawChart();
}
$("ptChart").onclick = () => {
  if (!target) return;
  const jd = A.jdOf(new Date()), c = target.j2000 || j2000(target.get(jd), jd);
  chart = { ra: c.ra, dec: c.dec, r: 2, wide: false, stars: [], marks: [], sel: null, name: target.name };
  setText($("chH"), t("chTitle", target.name));
  $("chart").hidden = false;
  $("chCv").focus({ preventScroll: true });
  chartLoad();
};
$("chWide").onclick = () => {
  if (!chart) return;
  chart.wide = !chart.wide;
  chartLoad();
};
$("chCv").onclick = (e) => {
  if (!chart) return;
  const b = e.target.getBoundingClientRect(), W = $("chCv").width, x = ((e.clientX - b.left) * W) / b.width, y = ((e.clientY - b.top) * W) / b.height;
  const k = W / 2 / chart.r;
  let best = null, bd = 30;
  for (const s of chart.stars) {
    const [sx, sy] = chartXY(s), d = Math.hypot(sx - x, sy - y);
    if (d < bd) { bd = d; best = s; }
  }
  for (const { ob } of chart.marks) { // inside its ellipse counts as on it
    const [sx, sy] = chartXY(ob), d = Math.max(0, Math.hypot(sx - x, sy - y) - Math.min(...markR(ob, k)));
    if (d < bd) { bd = d; best = ob; }
  }
  if (best) chartPick(best);
};
$("chCv").onkeydown = (e) => { // the stars brightest first, one per arrow key
  if (!chart || !chart.stars.length || !/^Arrow/.test(e.key)) return;
  e.preventDefault();
  const i = chart.stars.indexOf(chart.sel), d = e.key === "ArrowRight" || e.key === "ArrowDown" ? 1 : -1;
  chartPick(chart.stars[(i + d + chart.stars.length) % chart.stars.length] || chart.stars[0]);
};
const chartClose = () => {
  if ($("chart").hidden) return;
  $("chart").hidden = true;
  chart = null;
  $("ptChart").focus({ preventScroll: true });
};
$("chX").onclick = chartClose;
$("chGo").onclick = () => {
  const s = chart && chart.sel;
  if (!s) return;
  chartClose();
  if (s.group !== undefined) return pick(cardObj(s));
  const name = starName(s);
  pick({ id: s.name || (s.tyc ? "TYC" + s.tyc : "STAR"), name, nameTr: name, type: "star", kind: "object", ids: s.name && s.tyc ? ["TYC " + s.tyc] : [],
    j2000: { ra: s.ra, dec: s.dec }, get: (j) => A.precess(s.ra, s.dec, j) });
};
document.addEventListener("keydown", (e) => { if (e.key === "Escape") chartClose(); });
on("stop", chartClose);
on("stop", () => { arrReady = false; renderArrStart(); });

$("ptSearch").oninput = renderList;
$("ptUp").onchange = renderList;
on("page", async (p) => {
  if (p !== "point") {
    chartClose();
    if (!$("arrCard").hidden) $("arrX").click();
    return;
  }
  cache = null;
  renderList();
  renderConfirm();
  const [c, cat, d, sd] = await Promise.all([getJson("/api/cam"), getJson("/api/catalog"), getJson("/api/cam/darks"), getJson("/api/sd")]);
  camOk = !!c && c.ok;
  objOk = !!cat && !!cat.objects && cat.objects.present;
  if (d) Object.assign(R, { pairs: pairsOf(d.pairs), have: (d.chk && d.chk.have) || "" });
  R.freeMB = sd && sd.present ? sd.freeMB : null;
  renderCamRow();
  renderList();
  renderConfirm();
  loadTable(cat);
  // The "dark" marks need one check of the card after a list change (or an Iris boot), as the Camera page does.
  if (d && R.have.length !== R.pairs.length && marksChecked !== d.pairs) {
    marksChecked = d.pairs;
    const d2 = (await darkCheck(null)) && (await getJson("/api/cam/darks"));
    if (d2) Object.assign(R, { pairs: pairsOf(d2.pairs), have: (d2.chk && d2.chk.have) || "" });
    if (d2 && S.page === "point") { renderList(); renderConfirm(); }
  }
});
let marksChecked = ""; // the Frame presets text whose marks this page asked Iris for
on("hide", () => { if (!$("arrCard").hidden) $("arrX").click(); }); // the run ends: no card left that looks alive
on("optics", () => { if (S.page === "point") { renderCamRow(); renderList(); renderConfirm(); } });
on("site", () => { cache = null; scan = null; });
on("lang", () => { if (S.page === "point") { cache = null; renderList(); renderConfirm(); } });
on("render", () => {
  if (S.page !== "point") return;
  $("ptSearch").placeholder = t("ptSearchPh");
  $("chCv").setAttribute("aria-label", t("chKeys"));
  renderReach();
});
on("xu", () => {
  // tracking off, parked or a fault since the arrival (Stop tracking, the LCD): the Arrived card's Start goes
  if (arrReady && S.xu && [0, 6, 7].includes(S.xu.state)) arrReady = false;
  if (S.page !== "point") return;
  renderConfirm();
  renderArrStart();
  if (mode && nightWhy()) renderList();
  else renderReach();
});
setInterval(() => {
  if (S.page === "point" && !document.hidden) renderList();
}, 30000);
