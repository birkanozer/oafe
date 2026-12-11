// Point: the Arrived card (after a GoTo with the camera on an eyepiece: the Link's automatic Centre, then one frame),
// Camera view, RA/Dec editors, the catalog search (common names first; with the object catalog on the card, GET
// /api/objects too), the confirm card (Alt, Az, Sun distance), its star chart (GET /api/stars) and GO / SYNC.
import { t, getLang, errText } from "./text.js";
import { send } from "./lx.js";
import { $, S, L, lockText, on, el, fillGrid, fmtDeg, stopMark, stopped, getJson, postJson, setText, sleep } from "./ui.js";
import * as A from "./astro.js";
import { OBJECTS } from "./catalog.js";
import { oneFrame, centreText, targetOf, utcNow } from "./cam.js";
import { getOptics } from "./optics.js";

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

// ---- Search "from the card": the object catalog on the Link (OpenNGC with common names), debounced ----
// OpenNGC types -> the page's type texts; the rest show as OpenNGC writes them.
const NGC_TYPE = { G: "gx", GPair: "gx", GTrpl: "gx", GGroup: "gx", OCl: "oc", GCl: "gc", PN: "pn", SNR: "sn", Neb: "neb",
  HII: "neb", EmN: "neb", RfN: "neb", "Cl+N": "neb", DrkN: "neb", "*": "star", "**": "ds", "*Ass": "ast" };
let card = { q: "", list: [] }, cardTimer = 0, cardSeq = 0;
function cardObj(c) {
  const m = c.m ? "M" + c.m : "", name = (c.names && c.names[0]) || m || c.id;
  return { id: m || c.id, name, nameTr: name, type: NGC_TYPE[c.type] || "", rawType: c.type, mag: typeof c.mag === "number" ? c.mag : 99,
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
  const up = $("ptUp").checked;
  let list = objects().filter((o) => !up || o.alt > 0);
  if (q) list = list.filter((o) => o.id.toLowerCase() === qId || o.name.toLowerCase().includes(q) ||
    o.nameTr.toLowerCase().includes(q) || (qId.length > 1 && o.id.toLowerCase().startsWith(qId)));
  else list = list.slice().sort((a, b) => a.mag - b.mag);
  list = list.slice(0, 40);
  cardSearch(raw);
  if (q && card.q === raw) { // after the built-in ones, without the objects already listed
    const ids = new Set(list.map((o) => o.id.toLowerCase())), names = new Set(list.map((o) => o.name.toLowerCase()));
    list.push(...card.list.filter((o) => (!up || o.alt > 0) && !ids.has(o.id.toLowerCase()) && !names.has(o.name.toLowerCase())));
  }
  $("ptList").replaceChildren(...list.map((o) => el("li", { onclick: () => pick(o) },
    el("span", { class: "name" }, nameOf(o), el("span", { class: "meta" }, [metaOf(o), o.card ? t("ptFromCard") : ""].filter(Boolean).join(" · "))),
    el("span", { class: "meta" }, (o.mag > -30 && o.mag < 99 ? o.mag.toFixed(1) + " · " : "") + fmtDeg(o.alt, 0)))));
}

function pick(o) {
  const name = nameOf(o), meta = metaOf(o);
  // label and id: the Camera page's target line ("Orion Nebula (M42)") and the session's target name (M42, MOON)
  target = { name, meta, label: o.ids && o.ids.length ? name + " (" + o.ids[0] + ")" : name,
    id: o.id.toUpperCase().replace(/[^A-Z0-9-]/g, "").slice(0, 16), kind: o.kind || "object", get: o.get, j2000: o.j2000 };
  const p = o.get(A.jdOf(new Date()));
  $("ptRa").value = A.fmtRa(p.ra);
  $("ptDec").value = A.fmtDec(p.dec, ":");
  $("ptMsg").textContent = "";
  renderConfirm();
}

$("ptCheck").onclick = () => {
  const ra = A.parseSexa($("ptRa").value), dec = A.parseSexa($("ptDec").value);
  if (!(ra >= 0 && ra < 24) || !(dec >= -90 && dec <= 90)) return void ($("ptMsg").textContent = t("ptBad"));
  target = { name: A.fmtRa(ra * 15) + " " + A.fmtDec(dec, ":"), meta: "", kind: "typed", get: () => ({ ra: ra * 15, dec }) };
  $("ptMsg").textContent = "";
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
  $("ptGo").disabled = $("ptSync").disabled = !L.goto() || L.moving(); // the LCD's locks (docs/lx200-extensions.md)
  $("ptChart").hidden = target.kind === "solar"; // the Sun, Moon and planets move against the star field
}

// :MS# refusals (docs/lx200-extensions.md), the firmware's and the bridge's own.
export const MS_REPLY = {
  "1Driver fault": "msFault", "1Set date and time first": "bClock", "1Invalid target": "msInvalid",
  "1Too close to the Sun": "wSun", "1Below minimum altitude": "msLow", "1Queue full": "msQueue", "1Stopped": "msStopped",
  "1Target expired": "msExpired", "1Set the site first": "lkSite", "1Set home first": "lkHome", "1Not in control": "msNotPrime",
};
// m: the caller's stopMark(); a STOP since sends nothing more (false).
export async function setTarget(p, m) {
  return !stopped(m) && (await send(":Sr" + A.fmtRa(p.ra) + "#")) === "1" && !stopped(m) &&
    (await send(":Sd" + A.fmtDec(p.dec) + "#")) === "1" && !stopped(m);
}
$("ptGo").onclick = async () => {
  if (!target) return;
  const tg = target, p = tg.get(A.jdOf(new Date()));
  $("ptMsg").textContent = "…";
  const m = stopMark(), eye = eyepiece();
  const before = eye ? await getJson("/api/cam/frame") : null; // the automatic Centre's count before this GoTo
  // The kind of target, so the Link skips its automatic Centre for the Sun, Moon, planets and typed positions.
  await postJson("/api/cam/frame", { mark: tg.kind, ra: +p.ra.toFixed(5), dec: +p.dec.toFixed(5) });
  if (!(await setTarget(p, m))) return void ($("ptMsg").textContent = stopped(m) ? t("fail", errText("stopped")) : t("ptRefused"));
  const r = await send(":MS#");
  if (r === "0") S.goto = { label: tg.label || tg.name, id: tg.id || "", name: tg.name || "", ra: p.ra, dec: p.dec }; // cam.js
  $("ptMsg").textContent = r === "0" ? t("msOk", tg.name) : r === null ? t("noReply") :
    MS_REPLY[r] ? t(MS_REPLY[r]) : t("msOther", r.slice(1));
  if (r !== "0" || !eye) return;
  target = null; // the card at the top takes over: the confirm card would cover it
  renderConfirm();
  $("ptMsg").textContent = "";
  arrive(tg.name, before && before.centre ? before.centre.seq : null, m);
};
$("ptSync").onclick = async () => {
  if (!target) return;
  const p = target.get(A.jdOf(new Date()));
  const r = await send(":SY" + A.fmtDec(p.dec) + "." + A.fmtRa(p.ra) + "#");
  $("ptMsg").textContent = r === "1" ? t("syncOk", target.name) : lockText() || t("ptRefused");
};
$("ptCancel").onclick = () => {
  target = null;
  renderConfirm();
};

// ---- Arrived card / Camera view: in the page flow at the top. After a GoTo: the slew, the Link's automatic Centre (its
// progress or why it skipped), then one frame. Camera view: one fresh frame. Centre on target: the Link's Centre, then
// one frame. Each run has a number; Close, leaving the page or a STOP ends it. ----
let arrN = 0, arrUrl = "", centreRun = 0;
const ARR_END = ["done", "failed", "skipped"];
function arrOpen(head) {
  setText($("arrH"), head);
  $("arrCard").hidden = false;
  $("ptCamRow").hidden = true;
  $("arrTL").textContent = $("arrBL").textContent = "";
  window.scrollTo({ top: 0, behavior: "smooth" });
  return ++arrN;
}
function arrBusy(b) {
  $("arrCentre").disabled = b;
}
function arrEnd() {
  arrN++;
  arrBusy(false);
  if (centreRun) postJson("/api/cam/frame", { centre: false }); // our leased Centre: not left to its lease
  centreRun = 0;
}
// One frame into the card (the centre's last offset beside it, when it has one).
async function arrFrame(my, label, c) {
  $("arrMsg").textContent = [c ? centreText(c) : "", t("arrTaking")].filter(Boolean).join(" · ");
  let f = await oneFrame();
  if (f.error === "busy" && my === arrN) { // the Centre's solve job may hold the camera a moment longer: once more
    await sleep(2000);
    if (my === arrN) f = await oneFrame();
  }
  if (my !== arrN) return f.url && URL.revokeObjectURL(f.url);
  arrBusy(false);
  $("arrMsg").textContent = [c ? centreText(c) : "", f.url ? "" : t("arrNoFrame", errText(f.error))].filter(Boolean).join(" · ");
  if (!f.url) return;
  if (arrUrl) URL.revokeObjectURL(arrUrl);
  arrUrl = f.url;
  $("arrImg").src = f.url;
  $("arrTL").textContent = label + (c && c.state === "done" && typeof c.off === "number" ? "\n" + t("camOff", c.off.toFixed(1)) : "");
  $("arrBL").textContent = t("arrOne", f.exp, f.gain);
  $("arrImg").alt = $("arrTL").textContent.replace(/\n/g, ", ") + ", " + $("arrBL").textContent; // the card's content
}
// The next Centre after sequence number seq0 from src ("goto": the Link's automatic one; "page": ours, run renewing its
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
    const c = s && s.centre;
    const ours = c && seq0 !== null && c.seq !== seq0 && c.source === src;
    if (ours) {
      last = c;
      $("arrMsg").textContent = centreText(c) || t("arrCentring");
      if (ARR_END.includes(c.state)) return c;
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
    else if (st === 0 && (seen || Date.now() - t0 > 4000)) return void ($("arrMsg").textContent = t("msStopped"), arrBusy(false));
    if (Date.now() - t0 > 600000) return void arrBusy(false);
  }
  setText($("arrH"), t("arrTitle", label));
  $("arrMsg").textContent = t("arrCentring");
  const c = await arrCentre(my, seq0, "goto", 0, m);
  if (my === arrN && !stopped(m)) arrFrame(my, label, c);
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
  const s0 = await getJson("/api/cam/frame");
  const r = await postJson("/api/cam/frame", { centre: true, lease: true, time: utcNow() }); // the Drive's target
  if (my !== arrN) return;
  if (r.status !== 202) return void ($("arrMsg").textContent = t("ctFailed", errText(r.j.error ?? r.status)), arrBusy(false));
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

// ---- Star chart: the stars of the camera field around the target (GET /api/stars: J2000, at most 300, mag 11), drawn
// here; tap a star (or arrow keys) for its name, Point here picks it like a catalog entry. ----
let chart = null; // {ra, dec (J2000 centre), r, stars, sel, name}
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
  c.fillStyle = cssVar("--fg");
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
function chartPick(s) {
  chart.sel = s;
  drawChart();
  $("chInfo").textContent = [s.name, s.tyc ? "TYC " + s.tyc : "", s.name || s.tyc ? t("chMag", s.mag.toFixed(1)) : t("chStar", s.mag.toFixed(1))]
    .filter(Boolean).join(" · ");
  $("chGo").disabled = false;
}
$("ptChart").onclick = async () => {
  if (!target) return;
  const jd = A.jdOf(new Date()), c = target.j2000 || j2000(target.get(jd), jd), o = getOptics();
  const r = o && o.fovW > 0 ? Math.hypot(o.fovW, o.fovH) : 2; // the Link caps it to the camera field (5° at most)
  chart = { ra: c.ra, dec: c.dec, r, stars: [], sel: null, name: target.name };
  setText($("chH"), t("chTitle", target.name));
  $("chInfo").textContent = t("fsLoading");
  $("chGo").disabled = true;
  $("chart").hidden = false;
  $("chCv").focus({ preventScroll: true });
  drawChart();
  const want = chart;
  const j = await getJson("/api/stars?ra=" + c.ra.toFixed(4) + "&dec=" + c.dec.toFixed(4) + "&r=" + r.toFixed(3));
  if (chart !== want) return;
  if (!j || !j.stars) return void ($("chInfo").textContent = t("chNone"));
  chart.r = j.r > 0 ? j.r : r;
  chart.stars = j.stars.filter((s) => s.mag <= 11).sort((a, b) => a.mag - b.mag);
  $("chInfo").textContent = t("chHint", chart.stars.length);
  drawChart();
};
$("chCv").onclick = (e) => {
  if (!chart) return;
  const b = e.target.getBoundingClientRect(), W = $("chCv").width, x = ((e.clientX - b.left) * W) / b.width, y = ((e.clientY - b.top) * W) / b.height;
  let best = null, bd = 30;
  for (const s of chart.stars) {
    const [sx, sy] = chartXY(s), d = Math.hypot(sx - x, sy - y);
    if (d < bd) { bd = d; best = s; }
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
  const name = starName(s);
  chartClose();
  pick({ id: s.name || (s.tyc ? "TYC" + s.tyc : "STAR"), name, nameTr: name, type: "star", kind: "object", ids: s.name && s.tyc ? ["TYC " + s.tyc] : [],
    j2000: { ra: s.ra, dec: s.dec }, get: (j) => A.precess(s.ra, s.dec, j) });
};
document.addEventListener("keydown", (e) => { if (e.key === "Escape") chartClose(); });
on("stop", chartClose);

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
  const [c, cat] = await Promise.all([getJson("/api/cam"), getJson("/api/catalog")]);
  camOk = !!c && c.ok;
  objOk = !!cat && !!cat.objects && cat.objects.present;
  renderCamRow();
  renderList();
});
on("hide", () => { if (!$("arrCard").hidden) $("arrX").click(); }); // the run ends: no card left that looks alive
on("optics", () => { if (S.page === "point") renderCamRow(); });
on("site", () => { cache = null; });
on("lang", () => { if (S.page === "point") { cache = null; renderList(); renderConfirm(); } });
on("render", () => {
  if (S.page !== "point") return;
  $("ptSearch").placeholder = t("ptSearchPh");
  $("chCv").setAttribute("aria-label", t("chKeys"));
});
on("xu", () => { if (S.page === "point") renderConfirm(); });
setInterval(() => {
  if (S.page === "point" && !document.hidden) renderList();
}, 30000);
