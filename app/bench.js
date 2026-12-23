// Camera page: the Sky test card (m21, plans/m21-sky-benchmark/design.md). One fixed field (NPS1) and one fixed
// sequence: the phone checks, asks the location for this test, offers the missing master darks, does the ordinary GoTo
// and Centre, then POST /api/cam/bench; from the first exposure Iris shoots on its own (GET /api/cam/bench for its
// state). At the end the phone downloads each stack, measures it in the Worker (measwork.js: the docked STOP never
// waits) and the controlling phone saves the result on the card; a watching phone only shows it. Tests not measured yet
// (GET /api/images?group=bench "unmeasured") are offered when the page opens again. Pure helpers: benchkit.js.
import { t, errText } from "./text.js";
import { $, notify, S, L, on, el, fillGrid, getJson, postJson, fetchApi, stopMark, stopped, sleep, darkCheck, runStart, runSeen, runEnd, stopCam } from "./ui.js";
import { send } from "./lx.js";
import * as A from "./astro.js";
import { watching } from "./prime.js";
import { getOptics } from "./optics.js";
import { setTarget, MS_REPLY } from "./point.js";
import { stopLoop, holdLoop, utcNow, sesBusy } from "./cam.js";
import { benchDarks } from "./ses.js";
import { startWorker } from "./measwork.js";
import * as K from "./benchkit.js";

let test = "short", st = null, cat = null, solveSt = null, items = [], timer = 0;
let flow = 0, going = false, measuring = false, msg = "", saw = false, byCode = false;
const mine = new Map(); // "<night>/<id>" -> a result this phone measured but could not save (a watcher): shown here
const skipped = new Set(); // tests that could not be measured on this page visit: not tried again by themselves
const RUNNING = ["checking", "shooting"];
const running = () => !!st && RUNNING.includes(st.state);
const say = (s) => { msg = s; render(); }; // where it is, on the card
const tell = (s, ok) => { msg = ""; notify("bnTitle", s, ok); render(); }; // how it went: an alert box; "": nothing to say

// ---- checks, render ----
function ctx() {
  const xu = S.xu, lock = (xu && xu.lock) || "";
  const solving = !!solveSt && ["exposing", "solving", "moving"].includes(solveSt.state);
  return {
    prime: !watching(), clock: L.clock() && lock !== "c", site: !!S.site && (xu && xu.siteSet != null ? xu.siteSet : lock !== "s"),
    home: L.home() && lock !== "h", lat: S.site ? S.site.lat : null, stars: !!cat && !!cat.present,
    scale: (getOptics() || {}).scale,
    idle: !sesBusy() && !running() && !solving && !(S.af && S.af.state === "running") && L.noFault() && !L.moving(),
  };
}
let checksKey = "";
function renderChecks(list) {
  const key = list.map((x) => x.k + x.lv).join("|") + t("bnRdIdle");
  if (key === checksKey) return;
  checksKey = key;
  $("bnChecks").replaceChildren(...list.map((x) => el("li", { class: x.lv === "ok" ? "ok" : "no" },
    el("span", { class: "mk", "aria-hidden": "true" }, { ok: "✓", warn: "!", no: "✗" }[x.lv]), el("span", null, t(x.k)))));
}
function render() {
  if (!$("bnCard").open && !running()) return;
  const list = K.checks(ctx());
  renderChecks(list);
  for (const b of $("bnTest").querySelectorAll("button")) b.setAttribute("aria-pressed", String(b.dataset.v === test));
  $("bnTime").textContent = t(test === "long" ? "bnTimeLong" : "bnTimeShort", K.minutesOf(test), K.REPEAT_MIN);
  const run = running();
  $("bnStart").hidden = $("bnForm").hidden = run;
  $("bnStart").disabled = going || measuring || !K.ready(list);
  $("bnCancel").hidden = !run || watching();
  $("bnMsg").textContent = run ? progress() : msg;
  renderResults();
}
function progress() {
  if (st.state === "checking") return t("bnChecking");
  return t("bnShooting", st.pair || 1, st.n || 1) + (st.try > 1 ? " · " + t("bnRepeat") : "") + " " + t("bnOwn");
}

// The newest result and the earlier tests (newest first), each with its limit, marks and, for the newest, its rig mark.
const keyOf = (it) => it.night + "/" + it.id;
// "Short" or "Long · 20 s x4" (a long test's run is one of its six presets: its folder name says which).
const nameOf = (it) => {
  const m = /_([\d.]+)s_x(\d+)_n/.exec(it.id);
  return it.bench.test === "long" ? t("bnLong") + (m ? " · " + m[1] + " s x" + m[2] : "") : t("bnShort");
};
const resOf = (it) => it.result || mine.get(keyOf(it)) || null;
function limText(r) {
  const l = K.limitOf(r);
  return l ? l.mag.toFixed(1) + " mag" + (l.zenith ? "" : " " + t("bnRaw")) : r && r.lim != null ? t("bnNoMag", r.lim.toPrecision(3)) : "-";
}
function marks(it, r, newest) {
  return [!K.standard(it) && t("bnNotStd"), it.bench.campos === "finder" && t("bnFinder"), K.noMag(r) && !newest && t("bnNoMagShort"),
    newest && newest !== it && K.sameRig(newest, it) && t("bnSame")].filter(Boolean).join(" · ");
}
function renderResults() {
  const done = items.filter(resOf), top = done[0];
  $("bnRes").hidden = !top;
  if (top) {
    const r = resOf(top);
    fillGrid($("bnGrid"), [
      [t("bnWhen"), top.night + " · " + nameOf(top)],
      [t("bnStars"), r.stars != null ? String(r.stars) : "-"],
      [t("bnFwhm"), r.fwhm != null ? r.fwhm.toFixed(1) + "″" : r.fwhmpx != null ? r.fwhmpx.toFixed(1) + " px" : "-"],
      [t("bnLimit"), limText(r), "help_bnLimit"],
      [t("bnSky"), r.sqmz != null ? r.sqmz.toFixed(2) + " mag/″²" : r.sqm != null ? r.sqm.toFixed(2) + " mag/″² " + t("bnRaw") : "-"],
      [t("bnAm"), r.am != null ? r.am.toFixed(2) : "-"],
    ]);
    $("bnMarks").textContent = [marks(top, r, null), !top.result && watching() && t("bnWatchOnly")].filter(Boolean).join(" · ");
  }
  const past = done.slice(1);
  $("bnPast").hidden = !past.length;
  $("bnList").replaceChildren(...past.map((it) => el("li", { class: "frow" },
    el("span", { class: "name" }, it.night + " · " + nameOf(it),
      el("span", { class: "meta" }, marks(it, resOf(it), top))),
    el("span", { class: "meta" }, limText(resOf(it))))));
  const todo = items.filter((it) => it.unmeasured && !mine.has(keyOf(it))).length;
  $("bnTodo").hidden = !todo || measuring || running();
  $("bnTodoText").textContent = todo ? t("bnUnmeasured", todo) : "";
}

// ---- loads ----
async function loadState() {
  const asked = performance.now(), s = await getJson("/api/cam/bench");
  st = s || st;
  if (running()) {
    saw = true;
    runSeen("bench");
  }
  const end = s && !running() && runEnd("bench", asked);
  if (end) ended(end.own);
  render();
}
async function loadList() {
  const r = await getJson("/api/images?group=bench&offset=0&limit=10");
  if (r && Array.isArray(r.items)) items = r.items;
  // A test still shooting, or one not measured yet, opens the card (no scroll): its offer must be seen.
  if (!$("bnCard").open && (running() || items.some((it) => it.unmeasured && !mine.has(keyOf(it)) && !skipped.has(keyOf(it))))) {
    byCode = true;
    $("bnCard").open = true;
  }
  render();
}
// The page opens: the batch and the test list; while the card is open the checks' own reads too.
async function enter() {
  await loadState();
  await loadList();
  if ($("bnCard").open) await checksLoad();
}
async function checksLoad() {
  [cat, solveSt] = await Promise.all([getJson("/api/catalog"), getJson("/api/cam/solve")]);
  render();
}
// The batch ended while this page watched it: a refusal from its checks, else measure what it made.
async function ended(own) {
  const out = own ? () => say("") : watching() ? say : tell; // a watching phone reads it on the card
  if (st.state === "failed" && st.err === "nodark") out(t("bnFailed", errText("nodark")) + (st.missing ? " (" + st.missing + ")" : ""));
  else if (st.state === "failed" && st.err) out(t("bnFailed", errText(st.err)));
  else if (st.end === "tracking") out(errText("trackoff")); // also a STOP before the first exposure: no run, no result
  else say("");
  await sleep(1500); // the run's end line reaches the card
  await loadList();
  if (saw) measureAll();
}

// ---- Start: darks, GoTo, Centre, Iris's batch ----
async function slewEnd(m, my) {
  let seen = false;
  for (const t0 = Date.now(); ; ) {
    await sleep(1000);
    if (my !== flow || stopped(m)) return false;
    const s = S.xu ? S.xu.state : -1;
    if (s === 2) seen = true;
    else if (s === 1 && (seen || Date.now() - t0 > 4000)) return true;
    else if (s === 0 && (seen || Date.now() - t0 > 4000)) return tell(t("msStopped")), false;
    if (Date.now() - t0 > 600000) return false;
  }
}
// The next Centre after seq0 from src ("goto": Iris's automatic one; "page": ours, renewing its lease) until it ends.
async function centreEnd(seq0, src, run, m, my) {
  for (const t0 = Date.now(); ; ) {
    await sleep(1000);
    if (my !== flow || stopped(m)) return null;
    const c = ((await getJson("/api/cam/frame" + (run ? "?centre=" + run : ""))) || {}).centre;
    if (stopped(m)) return null;
    const ours = !!c && c.seq !== seq0 && c.source === src;
    if (ours && ["done", "failed", "skipped"].includes(c.state)) return c;
    if ((!ours && Date.now() - t0 > 25000) || Date.now() - t0 > 300000) return null; // none came (after the settle time)
  }
}
async function start() {
  const m = stopMark(), my = ++flow, loc = $("bnLoc").value, tst = test;
  going = true;
  msg = "";
  notify("bnTitle", "");
  render();
  try {
    say(t("bnDarkChecking"));
    const c = await darkCheck({ bench: tst });
    if (my !== flow) return;
    if (!c) return tell(t("fail", errText("timeout")));
    if (c.todo) {
      say("");
      return void (await benchDarks(tst, c));
    }
    const p = K.fieldOfDate(A.jdOf(new Date()));
    const f0 = await getJson("/api/cam/frame"), seq0 = f0 && f0.centre ? f0.centre.seq : null;
    // A star field, not a typed position: Iris's automatic Centre follows the GoTo.
    await postJson("/api/cam/frame", { mark: "object", ra: +p.ra.toFixed(5), dec: +p.dec.toFixed(5) });
    if (!(await setTarget(p, m))) return tell(stopped(m) ? "" : t("ptRefused"));
    const r = await send(":MS#");
    if (r !== "0") return tell(r === null ? t("noReply") : MS_REPLY[r] ? t(MS_REPLY[r]) : t("msOther", r.slice(1)));
    S.goto = { label: t("bnField"), id: "", name: "", ra: p.ra, dec: p.dec }; // the Camera page's target line
    say(t("bnGoto"));
    if (!(await slewEnd(m, my))) return;
    say(t("bnCentring"));
    let ce = await centreEnd(seq0, "goto", 0, m, my);
    if (my !== flow || stopped(m)) return;
    if (!ce || ce.state === "skipped") { // Centre after GoTo is off (or the finder): ours, with a lease
      const q = await postJson("/api/cam/frame", { centre: true, lease: true, time: utcNow() });
      if (q.status !== 202) return tell(t("ctFailed", errText(q.j.error ?? q.status)));
      ce = await centreEnd(ce ? ce.seq : seq0, "page", q.j.run || 0, m, my);
      if (my !== flow || stopped(m)) return;
    }
    await stopLoop(); // the Frame loop holds the camera
    const s = await postJson("/api/cam/bench", { test: tst, loc, time: utcNow(), tz: -new Date().getTimezoneOffset() });
    if (s.status !== 202) {
      holdLoop(0);
      return tell(t("fail", errText(s.j.error ?? s.status)) + (s.j.error === "notpointed" ? " " + t("bnCentreAgain") : ""));
    }
    $("bnLoc").value = "lat";
    saw = true;
    runStart("bench", m);
    say(t("bnStarted", K.minutesOf(tst)));
    await loadState();
  } finally {
    going = false;
    // A STOP, a page change or a locked phone ended it: no progress line left that looks alive (the user's own STOP needs no alert).
    if ((my !== flow || stopped(m)) && [t("bnDarkChecking"), t("bnGoto"), t("bnCentring")].includes(msg)) tell(stopped(m) ? "" : t("fail", errText("stopped")));
    render();
  }
}

// ---- measuring: one stack at a time, in the Worker ----
let worker = null, wseq = 0;
function measureBuf(buf) {
  worker ||= startWorker("measwork.js");
  if (!worker) return Promise.reject(new Error("noworker")); // never measured on the page's own thread
  const id = ++wseq, w = worker;
  return new Promise((ok, fail) => {
    const end = (e) => { clearTimeout(tm); w.terminate(); if (worker === w) worker = null; fail(e); };
    const tm = setTimeout(() => end(new Error("timeout")), 120000);
    w.onerror = () => end(new Error("noworker"));
    w.onmessage = ({ data }) => {
      if (data.id !== id) return;
      clearTimeout(tm);
      data.ok ? ok(data) : fail(new Error(data.error));
    };
    w.postMessage({ id, buf }, [buf]);
  });
}
// One test: its stack FITS downloaded, measured in the Worker, the result kept here and (controlling phone) saved.
async function measureOne(it) {
  // The airmass needs the site now (Motus's, read at link-up): without it the zenith values would be lost for good.
  if (!S.site && it.bench.loc !== "off") throw new Error("nosite");
  const path = "OAC/NIGHTS/" + it.night + "/RAWS/" + it.id + "/" + it.id + ".fits";
  const buf = await fetchApi("/api/cam/file?path=" + encodeURIComponent(path), { cache: "no-store", long: true, ms: 600000 },
    async (r) => (r.ok ? r.arrayBuffer() : null));
  if (!buf) throw new Error("gone");
  const { meas, cards } = await measureBuf(buf);
  const rec = K.resultOf(meas, cards, K.altOf(it.id, it.bench.loc, S.site));
  if (!watching()) {
    const r = await postJson("/api/cam/bench", { result: { night: it.night, id: it.id, meas: rec } });
    if (r.status !== 202) throw Object.assign(new Error(r.j.error ?? String(r.status)), { save: true });
  }
  mine.set(keyOf(it), rec);
}
// manual: Measure now (the tests skipped on this visit are tried again too).
async function measureAll(manual) {
  if (measuring) return;
  saw = false;
  if (manual === true) skipped.clear();
  const todo = items.filter((it) => it.unmeasured && !mine.has(keyOf(it)) && !skipped.has(keyOf(it)));
  if (!todo.length) return;
  measuring = true;
  if (manual === true) notify("bnTitle", ""); // else the batch's own failure may still stand there
  try {
    const aborted = (e) => e && e.name === "AbortError"; // a STOP or a page change: the rest waits for the next open
    const failed = await K.measureEach(todo, measureOne, aborted, (i, n) => say(t("bnMeasuring", i + 1, n)));
    for (const f of failed) if (!aborted(f.err)) skipped.add(keyOf(f.it));
    const f = failed.find((x) => !aborted(x.err)), why = f && errText(f.err.message);
    let end = !f ? "" : (f.err.save ? t("bnSaveFail", why) : t("bnNoMeasure", why)) + (failed.length > 1 ? " (+" + (failed.length - 1) + ")" : "");
    say("");
    await sleep(1500); // Iris appends the lines on its own task
    await loadList();
    // A 202 is only "queued": a result Iris then dropped (logged there) shows as not measured again.
    const stillOpen = () => todo.filter((it) => !watching() && mine.has(keyOf(it)) && items.some((x) => keyOf(x) === keyOf(it) && x.unmeasured));
    let lost = stillOpen();
    if (lost.length) { // Iris's writes may still be queued (one card job each): one more look before saying so
      await sleep(4000);
      await loadList();
      lost = stillOpen();
    }
    for (const it of lost) mine.delete(keyOf(it));
    if (lost.length) end = t("bnNotSaved", lost.length);
    // Done is said once all of it went well (the values are on the card); after a STOP or a page change the offer stays.
    if (end || (!failed.length && (manual === true || st.state !== "failed"))) tell(end || t("done2"), !end);
  } finally {
    measuring = false;
    render();
  }
}

// ---- wiring ----
$("bnTest").onclick = (e) => {
  const b = e.target.closest("button");
  if (!b || going) return;
  test = b.dataset.v;
  render();
};
$("bnStart").onclick = start;
$("bnCancel").onclick = async () => {
  const r = await stopCam(); // the session's stop ends the batch
  notify("bnTitle", r.status === 200 ? "" : t("fail", errText(r.j.error ?? r.status)));
  setTimeout(loadState, 500);
};
$("bnMeasure").onclick = () => measureAll(true);
$("bnCard").addEventListener("toggle", () => {
  const code = byCode;
  byCode = false;
  if (!$("bnCard").open) return;
  $("bnLoc").value = "lat"; // asked again for every test: Latitude only by default
  checksLoad();
  if (code) return;
  // its first screen: the test choice, the checks and Start under the header
  window.scrollTo({ top: $("bnCard").getBoundingClientRect().top + scrollY - document.querySelector("header").offsetHeight - 8, behavior: "smooth" });
});
on("page", (p) => {
  clearInterval(timer);
  if (p !== "camera") return void flow++; // a start under way ends here: nothing is sent after the page is left
  enter();
  let n = 0;
  timer = setInterval(() => {
    if (document.hidden || !($("bnCard").open || running() || saw)) return;
    loadState();
    if ($("bnCard").open && !going && ++n % 2 === 0) checksLoad(); // a solve or the catalog changes meanwhile
  }, 3000);
});
on("hide", () => { flow++; });
on("xu", () => { if (S.page === "camera") render(); });
on("ses", () => { if (S.page === "camera") render(); });
on("lang", () => { checksKey = ""; render(); });
