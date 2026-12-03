// Align page (section "start"): its cards (one open at a time), the Home card and Easy start. Solve & sync, Polar
// alignment and Advanced are solve.js's.
// Easy start: with home set at the OAE marks (the Home card), a first star (pick, GoTo, centre on the live view's cross
// with the pad or by plate solving, Sync), then a second star far away whose offset before its Sync shows how good the
// alignment is. The pick is align.js; the target commands and GoTo replies are point.js's; the pad is adjust.js's.
import { t, getLang, errText } from "./text.js";
import { link, send } from "./lx.js";
import { $, S, L, on, ask, el, fmtDeg, getJson, postJson, stopMark, stopped } from "./ui.js";
import * as A from "./astro.js";
import { BODIES, position, rank, sunAlt, compass, offArcmin } from "./align.js";
import { MS_REPLY, setTarget } from "./point.js";
import { jogButton, jogHeld } from "./adjust.js";

const RATES = [["RG", "rGuide"], ["RC", "rCenter"], ["RM", "rFind"]];
const SOLVING = ["exposing", "solving", "moving"]; // GET /api/cam/solve states of a run still going (no other "busy")
let step = "pick1"; // pick1, centre1, pick2, centre2, done
let list = [], bright = false, listKey = ""; // the top 3 now; the Sun above -6 degrees; what the list shows
let cur = null; // the body being centred: {b, name, at (GoTo time), seen (moving seen), wait (slew not over)}
let first = null, second = null, secondOff = null; // the synced bodies; the second one's offset before its Sync
let solveOk = false, solving = false, streaming = false;
const img = $("esImg");

const say = (k, ...a) => ($("esMsg").textContent = k ? t(k, ...a) : "");
const minAlt = () => {
  const r = S.rows.find((x) => x.key === "minalt");
  return r ? r.value : 0;
};
const nameOf = (b) => (b.type === "star" ? (getLang() === "tr" ? b.nameTr : b.name) : t("b_" + b.id));
const posNow = (b) => position(b, A.jdOf(new Date()), S.site.lat, S.site.lonEast);
const sleep = (ms) => new Promise((ok) => setTimeout(ok, ms));
// The mount's own position now (fresh :GR/:GD), or null.
async function mountNow() {
  const ra = A.parseSexa((await send(":GR#")) || ""), dec = A.parseSexa((await send(":GD#")) || "");
  return isNaN(ra) || isNaN(dec) ? null : { ra: ra * 15, dec };
}

// ---- pick ----
function computeList() {
  if (!S.site) return void (list = []);
  const s = S.site, jd = A.jdOf(new Date());
  const from = S.ra != null && S.dec != null && !isNaN(S.ra) && !isNaN(S.dec) ? { ra: S.ra, dec: S.dec } : null;
  const awayFrom = step === "pick2" && first ? position(first.b, jd, s.lat, s.lonEast) : null;
  list = rank(BODIES, { jd, lat: s.lat, lonEast: s.lonEast, minAlt: minAlt(), from, awayFrom }).slice(0, 3);
  bright = sunAlt(jd, s.lat, s.lonEast) > -6;
}
function where(c) {
  const k = compass(c.az, c.alt);
  return t(k.level === "low" ? "esLow" : k.level === "high" ? "esHigh" : "esMid", t("esDir")[k.dir]);
}
function renderPick() {
  const two = step === "pick2";
  $("esPickTitle").textContent = t(two ? "esPick2" : "esPick1");
  $("esPickHint").textContent = t(two ? "esPick2Hint" : "esPick1Hint");
  $("esBright").textContent = bright ? t("esBright") : "";
  $("esFinish").hidden = !two;
  const can = L.goto() && !L.moving();
  // Rebuilt only when it changes (a row replaced under a finger loses the tap; :XU comes every second).
  const key = [can, getLang(), ...list.map((c) => c.b.id + Math.round(c.alt) + "/" + Math.round(c.az))].join();
  if (key === listKey) return;
  listKey = key;
  $("esList").replaceChildren(...(list.length ? list.map((c) => el("li", { onclick: can ? () => goto(c.b) : null },
    el("span", { class: "name" }, nameOf(c.b)),
    el("span", { class: "meta" }, (c.b.type === "star" ? c.b.mag.toFixed(1) + " · " : "") + t("alt") + " " + fmtDeg(c.alt, 0) +
      " · " + t("az") + " " + fmtDeg(c.az, 0) + " · " + where(c)))) : [el("li", null, t("esNone"))]));
}
async function goto(b) {
  const name = nameOf(b), m = stopMark(); // a STOP before the :MS# sends no GoTo
  $("esMsg").textContent = "…";
  if (!(await setTarget(posNow(b), m))) return stopped(m) ? say("fail", errText("stopped")) : say("ptRefused");
  const r = await send(":MS#");
  if (r !== "0") return void ($("esMsg").textContent = r === null ? t("noReply") : MS_REPLY[r] ? t(MS_REPLY[r]) : t("msOther", r.slice(1)));
  cur = { b, name, at: Date.now(), seen: false, wait: true };
  step = step === "pick1" ? "centre1" : "centre2";
  say("esSlewing", name);
  render();
}
$("esFinish").onclick = () => {
  step = "done";
  render();
};

// ---- centre ----
// The slew is over once :XU showed it moving and then not, or 3 s after the GoTo when it never showed (a short one).
function slewCheck() {
  if (!cur || !cur.wait) return;
  if (L.moving()) cur.seen = true;
  else if (cur.seen || Date.now() - cur.at > 3000) {
    cur.wait = false;
    say("");
  }
}
function renderCentre() {
  $("esBody").textContent = t("esCentre", cur.name);
  const busy = cur.wait || L.moving();
  $("esSync").disabled = busy || solving || !L.goto();
  $("esSolve").hidden = !solveOk;
  $("esSolve").disabled = busy || solving || !L.goto();
  const off = !cur.wait && S.ra != null && S.dec != null ? offArcmin({ ra: S.ra, dec: S.dec }, posNow(cur.b)) : NaN;
  $("esOff").textContent = isNaN(off) ? "" : t("esOff", off.toFixed(1));
  const held = jogHeld();
  for (const b of $("esPad").children)
    b.disabled = held ? held !== b.dataset.dir : !link.up || !L.axis("ew".includes(b.dataset.dir) ? 0 : 1) || L.moving() || cur.wait;
  const rate = $("esRate");
  if (!rate.options.length) RATES.forEach(([c], i) => rate.append(el("option", { value: c, selected: i === 1 }, "")));
  RATES.forEach(([, k], i) => (rate.options[i].textContent = t(k)));
  if (!solving) startStream();
}
for (const b of $("esPad").children) jogButton(b, () => $("esRate").value);

// Synced on cur: the first moves on to the second pick, the second ends it. off: arc-minutes before the Sync, or null.
function synced(off, text) {
  if (step === "centre1") {
    first = cur;
    step = "pick2";
    computeList();
  } else {
    second = cur;
    secondOff = off;
    step = "done";
  }
  $("esMsg").textContent = t("syncOk", cur.name) + (text ? " " + text : "");
  cur = null;
  render();
}
$("esSync").onclick = async () => {
  const p = posNow(cur.b), m = await mountNow();
  const off = m ? offArcmin(m, p) : null;
  const r = await send(":SY" + A.fmtDec(p.dec) + "." + A.fmtRa(p.ra) + "#");
  if (r !== "1") return say("ptRefused");
  synced(off, off === null ? "" : t("esOff", off.toFixed(1)));
};
$("esOther").onclick = () => {
  step = step === "centre1" ? "pick1" : "pick2";
  cur = null;
  say("");
  computeList();
  render();
};

// ---- plate solving (hw/Solve, docs/architecture.md: GET /api/cam/solve answers when it is built in; POST {exp, gain,
// time} solves, state exposing -> solving -> done | failed with raDeg/decDeg (JNow, degrees); POST {sync: true} syncs
// the Robin to it, "sync" busy -> ok | failed) ----
const utcNow = () => new Date().toISOString().replace(/[-:]/g, "").replace(/\.\d+Z$/, "Z"); // as solve.js
async function solveUntil(done, m) {
  for (let i = 0; i < 120; i++) {
    await sleep(1000);
    if (stopped(m)) throw "stopped"; // a STOP ends the wait (and the bridge's run): no Sync after it
    const j = await getJson("/api/cam/solve");
    if (j && done(j)) return j;
  }
  throw "timeout";
}
async function checkSolve() {
  const j = await getJson("/api/cam/solve");
  solveOk = !!j && typeof j.state === "string"; // a status body: the solver is built in (the catalog is checked at POST)
}
$("esSolve").onclick = async () => {
  solving = true;
  stopStream(); // the solve takes the camera
  render();
  $("esMsg").textContent = t("esSolving");
  try {
    const sm = stopMark();
    const r = await postJson("/api/cam/solve", { exp: 2, gain: 8, time: utcNow() }); // the Solve card's defaults
    if (r.status !== 202) throw r.j.error ?? r.status;
    const j = await solveUntil((x) => !SOLVING.includes(x.state), sm);
    if (j.state !== "done" || typeof j.raDeg !== "number") throw j.error || "failed";
    const m = await mountNow();
    const off = m ? offArcmin(m, { ra: j.raDeg, dec: j.decDeg }) : null;
    if (stopped(sm)) throw "stopped";
    const s = await postJson("/api/cam/solve", { sync: true });
    if (s.status !== 202) throw s.j.error ?? s.status;
    const y = await solveUntil((x) => x.sync !== "busy", sm);
    if (y.sync !== "ok") throw y.syncError || "failed";
    synced(off, off === null ? "" : t("esSolved", off.toFixed(1)));
  } catch (e) {
    $("esMsg").textContent = t("esSolveFail", errText(e));
  } finally {
    solving = false;
    render();
  }
};

// ---- live view (one viewer: closed on leaving the page, on hide, while solving, while a solve.js job runs and while
// the Easy start card is closed: the Solve and Polar cards take their own exposures) ----
async function startStream() {
  if (streaming || document.hidden || S.page !== "start" || !$("alEasy").open || S.solveBusy) return;
  streaming = true;
  const cam = await getJson("/api/cam");
  if (!streaming) return;
  if (!cam || !cam.ok) return void ($("esNote").textContent = t("esNoCam"));
  $("esNote").textContent = "";
  img.src = "http://" + location.hostname + ":" + cam.streamPort + "/stream?" + Date.now();
}
function stopStream() {
  streaming = false;
  img.removeAttribute("src");
}
img.onerror = () => {
  if (streaming && img.getAttribute("src")) $("esNote").textContent = t("esNoCam");
};

// ---- the cards: one open at a time (<details name> does it where supported; this covers the other browsers) ----
const cards = [...document.querySelectorAll("section[data-page=start] > details")];
for (const c of cards)
  c.addEventListener("toggle", () => {
    if (c.open) for (const o of cards) if (o !== c && o.open) o.open = false;
    if (c === $("alEasy")) c.open ? render() : stopStream(); // the live view only with Easy start open
  });
function openCard(c) {
  if (c !== $("alEasy")) stopStream(); // before the toggle event: a solve never meets the live view
  c.open = true;
  c.scrollIntoView({ block: "start", behavior: "smooth" });
  c.querySelector("summary").focus({ preventScroll: true });
}
$("alRefine").onclick = () => openCard($("alSolve"));

// ---- Home: the position now as home (the LCD's Set home; at the OAE marks, the mount idle) ----
const sayHome = (k) => ($("alHomeMsg").textContent = t(k));
const clears = (k) => t(k) + (S.xu && S.xu.synced ? " " + t("clearsSync") : "");
const altAz = () => [2, 4].some((id) => S.steps[id] && S.steps[id].fitted); // the AZ or ALT motor is there
const one = async (cmd) => (await send(cmd)) === "1";
function renderHome() {
  $("adHomeRD").disabled = $("adHomeAll").disabled = !L.idle();
  $("adHomeAA").disabled = !L.idle() || !altAz();
}
$("adHomeRD").onclick = async () => {
  if (await ask(clears("askHomeRD"), t("adHomeRD"))) sayHome((await one(":SHP#")) ? "done2" : "refused");
};
$("adHomeAA").onclick = async () => {
  if (await ask(t("askHomeAA"), t("adHomeAA"))) sayHome((await one(":hZ#")) ? "done2" : "refused");
};
$("adHomeAll").onclick = async () => {
  if (!(await ask(clears("askHomeAll"), t("adHomeAll")))) return;
  const a = await one(":SHP#"), b = !altAz() || (await one(":hZ#"));
  sayHome(a && b ? "done2" : "refused");
};

// ---- page ----
function render() {
  if (S.page !== "start") return;
  renderHome();
  const ready = link.up && L.clock() && !!S.site;
  $("esCheck").textContent = !link.up ? t("connDown") : ready ? "" : t("esCheck");
  const pick = ready && (step === "pick1" || step === "pick2");
  $("esPick").hidden = !pick;
  if (pick) renderPick();
  const centre = ready && !!cur && (step === "centre1" || step === "centre2");
  $("esCentre").hidden = !centre;
  if (centre) renderCentre();
  else stopStream();
  $("esDone").hidden = step !== "done";
  if (step === "done")
    $("esDoneText").textContent = (first ? t("esDone", first.name) : "") +
      (second && secondOff != null ? " " + t("esDone2", second.name, secondOff.toFixed(1)) : "");
}
$("esRestart").onclick = () => {
  step = "pick1";
  cur = first = second = secondOff = null;
  say("");
  enter();
};
async function enter() {
  if (link.up) await checkSolve();
  computeList();
  render();
}

on("page", (p) => {
  if (p !== "start") return stopStream();
  enter();
});
on("xu", () => {
  if (S.page !== "start") return;
  slewCheck();
  render();
});
on("linkUp", () => { if (S.page === "start") enter(); });
on("site", () => { if (S.page === "start") { computeList(); render(); } });
on("lang", render);
on("solve", () => (S.solveBusy ? stopStream() : render())); // a solve or polar job (its moves included) holds the camera
on("hide", stopStream);
on("show", render);
setInterval(() => {
  if (S.page === "start" && !document.hidden && (step === "pick1" || step === "pick2")) {
    computeList();
    render();
  }
}, 30000);
