// Entry: router, header, the docked STOP bar, the mount polls, Status, banners and the automatic clock.
import { t, errText, getLang, setLang, LANGS, ready } from "./text.js";
import { link, onLink, send, stop, connect, hangUp, stopPending, onStopOwed, pageMoving, onMove, lastAct } from "./lx.js";
import { $, S, L, parseXu, lockText, on, emit, ask, el, fillGrid, fmtDeg, getJson, postJson, setText, stopMark, stopped, sleep, LINGER_MS } from "./ui.js";
import "./help.js";
import * as A from "./astro.js";
import "./point.js";
import { focusMoving } from "./adjust.js";
import { pushed } from "./push.js";
import "./cam.js";
import "./ses.js";
import "./bench.js";
import "./zenith.js";
import "./images.js";
import "./camset.js";
import "./temps.js";
import "./optics.js";
import "./guide.js";
import "./solve.js";
import "./mntcheck.js";
import { confirmSite, phoneAlt } from "./setup.js";
import "./net.js";
import "./jobs.js";
import "./fresh.js";
import { watching, refusedText, primeBanner } from "./prime.js";

const PAGES = ["status", "point", "adjust", "camera", "images", "settings"]; // Align is Adjust's third tab
const TITLE = { status: "pStatus", point: "pPoint", adjust: "pAdjust", camera: "pCamera", images: "pImages", settings: "pSettings" };

let routed = false; // the first route() (after the language file, or its timeout) draws the page; render() waits

// ---- router: #page; the hop's #loc= return is taken by setup.js first ----
function route() {
  const name = location.hash.slice(1);
  const page = PAGES.includes(name) ? name : "status";
  for (const s of document.querySelectorAll("section[data-page]")) s.hidden = s.dataset.page !== page;
  document.documentElement.dataset.page = page; // the tab bar marks it (style.css)
  if (S.page !== page) {
    S.page = page;
    emit("page", page);
  }
  render();
}
addEventListener("hashchange", route);

// ---- the docked bar: the mount's mechanical state and the one action it offers ----
// STOP (:Q# with priority; Iris writes it at once and also stops its focuser) whenever anything moves, on a fault,
// with no fresh :XU# (over 4 s old, or none yet) and with the link down (lx.js latches it and sends it first on the
// reconnect; the banner shows it pending till then). Otherwise tracking offers Stop tracking (after a confirm), idle
// Start tracking, parked Unpark (the starts only LINGER_MS after the last STOP reason or tap, and only after a fresh
// :XU# read at the tap still gives them). Iris focuser's own Go to and tap moves count as moving (:Q# stops it too).
// Software jobs (session, guiding, solve, autofocus, catalog) never change it, but while a job of the Align card runs
// (S.autoRun, solve.js: the automatic alignment moves the mount between its solves; S.zenithRun, zenith.js: Measure sky; S.mountRun, mntcheck.js: the mount check) the action is STOP. A network stall (link down or no fresh
// :XU#) keeps the last state words for GRACE_MS, but the action is STOP from its first moment (what it shows is what it
// does: a tap then stops, never starts); after that "Not connected" / "No reply".
const GRACE_MS = 3000;
let stopUntil = 0, barErr = "", graceSt = "", badSince = 0; // graceSt: the last state key from a live, fresh state
const stale = () => !S.xu || Date.now() - S.xuAt > 4000;
const ACT = { stop: ["stop", ":Q#"], track0: ["trackStop", ":MT0#"], track1: ["trackStart", ":MT1#"], unpark: ["unpark", ":hU#"] };
function barNow() { // [state text key, action]
  if (!link.up || stale()) { // one bad stretch from its start, across a reconnect (which clears S.xu) until a fresh state
    if (!badSince) badSince = Date.now();
    if (graceSt && Date.now() - badSince < GRACE_MS) return [graceSt, "stop"];
    return [link.up ? "barStale" : "barOff", "stop"];
  }
  badSince = 0;
  const f = barLive(S.xu);
  graceSt = f[0];
  return f;
}
function barLive(xu) {
  if (xu.fault || xu.state === 7) return ["stFault", "stop"];
  if (L.moving() || pageMoving() || focusMoving()) return [xu.state === 4 ? "stParking" : xu.state === 5 ? "stHoming" : "barMoving", "stop"];
  if (S.autoRun || S.zenithRun || S.mountRun) return [xu.state === 1 ? "stTracking" : "stIdle", "stop"]; // a job of the Align card runs: STOP ends it (solve.js)
  if (xu.state === 1) return ["stTracking", "track0"];
  if (xu.state === 6) return ["stParked", "unpark"];
  return ["stIdle", L.goto() ? "track1" : "stop"]; // Start tracking needs the clock (L.goto); a STOP is never wrong
}
function barFace() {
  const [st, act] = barNow();
  if (act === "stop") stopUntil = Date.now() + LINGER_MS;
  if (!$("ask").hidden) return [st, "stop"]; // a tap while a confirm box is open is a STOP (and closes the box)
  return [st, Date.now() < stopUntil && act !== "track0" ? "stop" : act]; // Stop tracking keeps its confirm
}
function renderBar() {
  const [st, act] = barFace(), b = $("stop");
  const face = getLang() + st + act;
  if (b.dataset.face !== face) { // the state upper-cased by CSS (lang-aware); screen readers get "State: action"
    b.dataset.face = face;
    b.replaceChildren(el("span", { class: "st" }, t(st)), el("span", { "aria-hidden": "true" }, " · "), t(ACT[act][0]));
    b.setAttribute("aria-label", t(st) + ": " + t(ACT[act][0]));
  }
  b.dataset.act = act;
  b.classList.toggle("go", act === "track1" || act === "unpark"); // neutral: a start; red: a stop
}
function halt() {
  // No socket (a watcher with both slots taken, or reconnecting): the same :Q# over HTTP, first in the urgent lane.
  if (!link.up) postJson("/api/stop", { stop: true });
  emit("stop");
  if (!stop(":Q#")) postJson("/api/focus", { stop: true }); // an Iris before /api/stop: at least its focuser
  stopUntil = Date.now() + LINGER_MS;
  renderBar();
}
$("stop").onclick = async () => {
  const shown = $("stop").dataset.act, act = barFace()[1];
  // What it shows is what it does; a state that changed since (or the confirm box open) gives STOP.
  if (act === "stop" || act !== shown) return halt();
  if (act === "track0") {
    if (!(await ask(t("askTrackStop"), t("trackStop")))) return;
    if (barFace()[1] !== "track0") return halt(); // asked for tracking off, and something changed: :Q# ends it too
  }
  stopUntil = Date.now() + LINGER_MS; // a second tap from here on is a STOP
  renderBar();
  const m = stopMark(); // a STOP from here on (the bar, any page) sends nothing more
  if (act !== "track0") { // a start never acts on an old state: read it again, a STOP unless it still offers this start
    const xu = parseXu(await send(":XU#"));
    if (stopped(m)) return;
    if (!xu) return halt();
    S.xu = xu;
    S.xuAt = Date.now();
    if (barNow()[1] !== act) return halt();
  }
  if (stopped(m)) return;
  const r = await send(ACT[act][1]);
  if (stopped(m)) return; // a STOP dropped or overtook it: no "refused"
  barErr = r === "1" ? "" : lockText() || refusedText(); // :MT1# "0": the setup lock says why (v0.20 Motus)
  if (barErr) setTimeout(() => { barErr = ""; banner(); }, 6000);
  banner();
  poll();
};
setInterval(renderBar, 1000); // also while the polls stall: the age of the last :XU# turns it to STOP
onMove(renderBar);
on("ask", renderBar);
on("focus", renderBar);
renderBar(); // STOP until the first state arrives
onStopOwed(() => banner());
// iOS leaves fixed bars under the on-screen keyboard: --kb lifts the dock (STOP) above it and .kb hides the tab bar.
// Android resizes the page itself (interactive-widget in the viewport meta), so --kb stays 0 there. Only while a text
// field or picker has focus: a pinch zoom or a browser's own viewport quirk must not move the dock.
const vv = window.visualViewport;
if (vv) {
  const typing = () => {
    const e = document.activeElement;
    return !!e && /^(INPUT|TEXTAREA|SELECT)$/.test(e.tagName) && !/^(checkbox|radio|range|button|submit|file)$/.test(e.type);
  };
  let tall = innerHeight; // the page height with no keyboard: a page Android shrank while typing has its keyboard up
  const fit = () => {
    const on = typing(), k = on ? Math.max(0, Math.round(innerHeight - vv.height - vv.offsetTop)) : 0;
    if (!on) tall = innerHeight;
    document.documentElement.style.setProperty("--kb", k + "px");
    document.documentElement.classList.toggle("kb", k > 60 || (on && innerHeight < tall - 120));
  };
  vv.addEventListener("resize", fit);
  vv.addEventListener("scroll", fit);
  addEventListener("focusin", fit);
  addEventListener("focusout", () => setTimeout(fit, 50)); // after the focus has moved on
}

// ---- the mount state: pushed by Iris (topic mnt: its own :XU# poll, :GR#, :GD#, every second with the age of the
// :XU#), else polled here (:XU#, :GR#, :GD# about once a second while the page is visible; an Iris without the topic) ----
on("push:mnt", (b) => {
  const xu = parseXu(b.xu), at = Date.now() - (b.age || 0);
  // Never over a newer state (the tap-time read), nor one read before the page's own last move, :MT or :hU (it would
  // show the state from before it for up to ~2 s; the next frame follows within a second). ponytail: `at` is the
  // phone's clock minus Iris's age, off by the frame's network delay (biased to accept). Upgrade: a sequence
  // number in :XU#.
  if (xu && at >= S.xuAt && at >= lastAct()) {
    S.xu = xu;
    S.xuAt = at; // stale() counts Iris's age of it plus the time since the frame came
  }
  if (b.age > 4000) S.ra = S.dec = null; // a deaf Motus: no frozen position (as the poll's missed reply)
  else {
    if (b.ra) S.ra = A.parseSexa(b.ra) * 15; // empty: no reply yet since this subscription; keep the last
    if (b.dec) S.dec = A.parseSexa(b.dec);
  }
  if (S.xu) clockGuard();
  emit("xu");
  render();
});
let polling = false;
async function poll() {
  if (polling || !link.up || document.hidden || pushed("mnt")) return;
  polling = true;
  try {
    const xu = parseXu(await send(":XU#"));
    if (xu) {
      S.xu = xu;
      S.xuAt = Date.now();
    }
    const ra = await send(":GR#"), dec = await send(":GD#");
    S.ra = ra ? A.parseSexa(ra) * 15 : null;
    S.dec = dec ? A.parseSexa(dec) : null;
    if (xu) clockGuard();
  } finally {
    polling = false;
  }
  emit("xu");
  render();
}
setInterval(poll, 1000);

// Site and UTC offset: :Gt# "sDD*MM", :Gg# "sDDD*MM" (west-positive on the wire), :GG# hours to add to local for UTC.
export async function readSite() {
  const lat = A.parseSexa(await send(":Gt#") || ""), lon = A.parseSexa(await send(":Gg#") || "");
  const gg = parseInt(await send(":GG#"), 10);
  S.site = isNaN(lat) || isNaN(lon) ? null : { lat, lonEast: -lon || 0 };
  S.utcOff = isNaN(gg) ? null : -gg;
  emit("site");
  render();
}
on("siteChanged", readSite);

onLink(async (up) => {
  render();
  if (!up) return;
  S.xu = null;
  S.xuAt = 0; // a pushed state may be older than the last one of the previous socket
  await poll();
  await readSite();
  await checkClock();
  emit("linkUp");
});

// ---- automatic time (design section 7) ----
let lastPush = 0;
// Phone clock -> :SG, :SC, :SL. The board keeps whole-hour offsets only: the local time it gets is UTC plus the rounded
// offset, so its UTC (what the sky math uses) is right even in a half-hour zone.
export async function pushTime() {
  lastPush = Date.now();
  const tz = Math.max(-12, Math.min(14, Math.round(-new Date().getTimezoneOffset() / 60)));
  // :SG is the hours to add to local time to get UTC (the negative of the zone): UTC+3 -> :SG-03#.
  if ((await send(":SG" + (tz > 0 ? "-" : "+") + A.pad(Math.abs(tz)) + "#")) !== "1") return false;
  const d = new Date(Math.round((Date.now() + 100) / 1000) * 1000 + tz * 3600e3); // UTC fields = board local time
  const [a, b] = await Promise.all([
    send(":SC" + A.pad(d.getUTCMonth() + 1) + "/" + A.pad(d.getUTCDate()) + "/" + A.pad(d.getUTCFullYear() % 100) + "#"),
    send(":SL" + A.pad(d.getUTCHours()) + ":" + A.pad(d.getUTCMinutes()) + ":" + A.pad(d.getUTCSeconds()) + "#"),
  ]);
  S.clockOff = 0;
  await readSite();
  render();
  return a === "1" && b === "1";
}

on("pushTime", pushTime);

// Board clock minus phone clock, seconds; null when unreadable.
async function boardOffset() {
  const c = await send(":GC#"), t0 = Date.now(), l = await send(":GL#"), t1 = Date.now(), g = await send(":GG#");
  const dm = /^(\d\d)\/(\d\d)\/(\d\d)$/.exec(c || ""), tm = /^(\d\d):(\d\d):(\d\d)$/.exec(l || ""), gg = parseInt(g, 10);
  if (!dm || !tm || isNaN(gg)) return null;
  const board = Date.UTC(2000 + +dm[3], dm[1] - 1, +dm[2], +tm[1], +tm[2], +tm[3]) + gg * 3600e3 + 500; // mid-second
  return (board - (t0 + t1) / 2) / 1000;
}

// On connect: unset since boot -> push at once. Off by more than 2 s -> push silently when idle and not synced, else
// offer it (it clears a Sync). Read twice before acting, so a read across midnight is not taken for a wrong clock.
async function checkClock() {
  if (!S.xu || watching()) return; // a watching phone sets nothing (Iris would refuse it)
  if (!S.xu.date || !S.xu.time) return pushTime();
  let off = await boardOffset();
  if (off !== null && Math.abs(off) > 2) {
    await sleep(1500);
    off = await boardOffset();
  }
  // A right clock with another UTC offset (Iris's SNTP set keeps the board's stored one): the phone's zone, quietly.
  const zone = Math.max(-12, Math.min(14, Math.round(-new Date().getTimezoneOffset() / 60)));
  if (off === null || Math.abs(off) <= 2) {
    S.clockOff = 0;
    if (off !== null && S.utcOff !== null && S.utcOff !== zone && L.idle() && !S.xu.synced) return pushTime();
  } else if (L.idle() && !S.xu.synced) return pushTime();
  else S.clockOff = off;
  render();
}
// Motus rebooted while connected (its clock is unset again): push once more, at most every 10 s.
function clockGuard() {
  if (watching()) return;
  if ((!S.xu.date || !S.xu.time) && Date.now() - lastPush > 10000) pushTime();
}

// ---- Status ----
const STATES = ["stIdle", "stTracking", "stSlewing", "stJogging", "stParking", "stHoming", "stParked", "stFault"];
function hms(deg) {
  return deg == null || isNaN(deg) ? "-" : A.fmtRa(deg);
}
function renderStatus() {
  const xu = S.xu, now = new Date(), jd = A.jdOf(now);
  setText($("stState"), !link.up ? t("connDown") : stale() ? t("noReply") :
    xu.fault ? t("stFault") + ": " + faultText(xu) : t(STATES[xu.state] || "stIdle"));
  const rows = [];
  const utc = now.toISOString().slice(11, 19);
  if (S.utcOff !== null) rows.push([t("localTime"), new Date(now.getTime() + S.utcOff * 3600e3).toISOString().slice(11, 19), "help_localTime"]);
  rows.push([t("utc"), utc, "help_utc"]);
  let lstDeg = null;
  if (S.site) {
    lstDeg = A.lst(jd, S.site.lonEast);
    rows.push([t("lst"), hms(lstDeg), "help_lst"]);
  }
  rows.push([t("ra"), hms(S.ra), "help_ra"],
    [t("dec"), S.dec == null || isNaN(S.dec) ? "-" : A.fmtDec(S.dec, "°").replace(":", "′") + "″", "help_dec"]);
  if (lstDeg !== null && S.ra != null && S.dec != null) {
    const ha = A.norm360(lstDeg - S.ra + 180) - 180;
    rows.push([t("ha"), (ha < 0 ? "-" : "") + A.fmtRa(Math.abs(ha)).slice(0, 5), "help_ha"]);
    const h = A.altAz(S.ra, S.dec, S.site.lat, lstDeg);
    rows.push([t("alt"), fmtDeg(h.alt), "help_alt"], [t("az"), fmtDeg(h.az), "help_az"]);
  }
  if (S.site) rows.push([t("site"), fmtDeg(S.site.lat, 2) + " " + fmtDeg(S.site.lonEast, 2), "help_site"]);
  const elev = phoneAlt();
  if (S.site && elev !== null) rows.push([t("suElev"), Math.round(elev) + " m", "help_suElev"]);
  fillGrid($("stGrid"), rows);
  const flags = [];
  if (xu) {
    if (xu.synced) flags.push(t("fSynced"));
    if (xu.target) flags.push(t("fTarget", A.fmtRa(xu.tgtRa / 240), A.fmtDec(xu.tgtDec / 3600)));
  }
  setText($("stFlags"), flags.join(" · "));
}
export function faultText(xu) {
  if (xu.fault === 1) return t("fltRa");
  if (xu.fault === 2) return t("fltDec");
  const names = ["RA", "DEC", "AZ", "Focus", "ALT"];
  const bad = names.filter((n, i) => xu.axisFaults[i] === "1");
  return bad.length ? t("fltAxes", bad.join(", ")) : t("fltMount", xu.fault);
}

// ---- banners ----
// A language whose file did not load (text.js retries it first): the page stays as it was and a banner says so.
let langFail = null;
let ignoreErr = ""; // why the last Ignore on the default-password banner failed
function banner() {
  const b = [];
  if (stopPending()) b.push([t("stopPending")]);
  if (barErr) b.push([barErr]);
  b.push(...primeBanner()); // one controlling phone (prime.js): watching / waiting, or a Stellarium move with Stop
  if (!link.up) b.push([t("connDown")]);
  else if (S.xu) {
    if (S.xu.fault || S.xu.state === 7) b.push([t("stFault") + ": " + faultText(S.xu)]);
    // date/time, site, home (v0.20 Motus; the clock alone before). The site: one tap confirms the stored one (as the LCD).
    if (S.xu.lock === "s" && S.site) b.push([lockText(), t("lkSiteUse", fmtDeg(S.site.lat, 2), fmtDeg(S.site.lonEast, 2)), async () => {
      barErr = (await confirmSite()) ? "" : refusedText();
      if (barErr) setTimeout(() => { barErr = ""; banner(); }, 6000);
      render();
    }]);
    else if (lockText()) b.push([lockText()]);
    if (S.xu.low) b.push([t("bLow")]);
    if (S.xu.unsaved) b.push([t("bUnsaved")]);
    if (S.xu.lcd) b.push([t("bLcd")]);
  }
  if (S.clockOff) b.push([t("bClockOff", Math.round(S.clockOff)), t("bClockFix"), async () => {
    if (await ask(t("askClock"), t("bClockFix"))) pushTime();
  }]);
  if (langFail) b.push([t("langFail", LANGS[langFail]), t("langRetry"), () => switchLang(langFail)]);
  // Ignore is stored on Iris (every phone); it shows again when the password is set to a default later.
  if (S.info && S.info.defaultPass && !S.info.defaultPassIgnored) b.push([t("defaultPass") + ignoreErr, t("bIgnore"), async () => {
    const r = await postJson("/api/wifi", { ignoreDefault: true });
    const ok = r.status === 200 && r.j.ok;
    ignoreErr = ok ? "" : " " + t("fail", errText(r.j.error ?? r.status));
    if (ok) S.info.defaultPassIgnored = true;
    render();
  }]);
  // Iris's background release check found a newer release, or Motus is older than Iris or that release
  // (also after an Iris-only update): the banner stays until both match. Nothing is installed on its own; Update all
  // opens Settings > Update and asks there (net.js).
  const newer = S.info && S.info.newer, motusOld = S.info && S.info.motusOld;
  if ((newer || motusOld) && S.page !== "settings") b.push([[newer ? t("bUpdate", newer) : "", motusOld ? t("bMotus") : ""].filter(Boolean).join(" "), t("bUpdateAll"), () => {
    location.hash = "#settings";
    document.querySelector("#setTabs [data-sub=upd]").click();
    emit("updAll");
  }]);
  // No star catalog on the card: the page's ~150 MB Tycho-2 build (net.js) is offered, never started on its own.
  if (S.info && S.info.catMissing && S.page !== "settings") b.push([t("bCatalog"), t("bCatalogGo"), () => {
    location.hash = "#settings";
    document.querySelector("#setTabs [data-sub=sd]").click();
    emit("catBuild");
  }]);
  $("banners").replaceChildren(...b.map(([text, btn, fn]) => {
    const d = document.createElement("div");
    d.className = "banner";
    d.textContent = text;
    if (btn) {
      const k = document.createElement("button");
      k.type = "button";
      k.textContent = btn;
      k.onclick = fn;
      d.append(" ", k);
    }
    return d;
  }));
}

// ---- render ----
export function render() {
  if (!routed) return;
  document.documentElement.lang = getLang();
  document.title = "OAC · " + t(TITLE[S.page]);
  for (const e of document.querySelectorAll("[data-t]")) setText(e, t(e.dataset.t)); // keeps a ? button inside it
  const newer = !!(S.info && (S.info.newer || S.info.motusOld)); // a dot on Settings and on its Update tab
  document.querySelector('.tabbar a[href="#settings"]').classList.toggle("badge", newer);
  document.querySelector("#setTabs [data-sub=upd]").classList.toggle("badge", newer);
  $("pageTitle").textContent = t(TITLE[S.page]);
  $("lang").value = getLang();
  $("lang").setAttribute("aria-label", t("langPick"));
  $("dot").className = "dot " + (link.up ? "up" : "wait");
  $("dot").title = link.up ? t("connUp") : t("connDown");
  $("dot").setAttribute("aria-label", $("dot").title);
  if (S.page === "status") renderStatus();
  renderBar();
  banner();
  emit("render");
}
on("info", render);
let wasWatching = true; // prime.js starts as a watcher until Iris answers
on("prime", () => {
  // Control came (Iris's first answer, or a handover): the clock check the link-up skipped while watching.
  if (wasWatching && !watching() && link.up) checkClock();
  wasWatching = watching();
  render();
});
on("halt", halt); // the Stellarium notice's Stop (prime.js)
setInterval(() => { if (S.page === "status") renderStatus(); }, 1000);

// The language menu: every language in text.js by its own name.
$("lang").replaceChildren(...Object.entries(LANGS).map(([code, name]) => new Option(name, code)));
// The language menu's switch (also the banner's retry).
// The menu is disabled while a file loads (its retries take up to ~15 s), so a second pick cannot overtake the first.
async function switchLang(code) {
  $("lang").disabled = true;
  const ok = await setLang(code);
  $("lang").disabled = false;
  langFail = ok ? null : code;
  $("lang").value = getLang();
  render(); // the banner, and the new language
  if (ok) emit("lang");
}
$("lang").onchange = (e) => switchLang(e.target.value);
// Leaving the page releases everything held (adjust.js, cam.js listen); coming back polls at once.
document.addEventListener("visibilitychange", () => {
  emit(document.hidden ? "hide" : "show");
  renderBar(); // back from the background: the old state is stale now (timers may have slept)
  if (!document.hidden) poll();
});
addEventListener("pagehide", () => {
  emit("hide"); // first: a held pad's STOP goes out before the close
  hangUp();
});

// First run. The link comes up at once (a STOP owed from before goes out on open); the page waits for the language
// file at most LANG_WAIT_MS, then shows in English and redraws when a slow file arrives (none: it stays English).
const LANG_WAIT_MS = 3000;
connect();
Promise.race([ready, new Promise((r) => setTimeout(r, LANG_WAIT_MS))]).then(() => {
  routed = true;
  (async () => {
    S.info = await getJson("/api/info");
    emit("info");
  })();
  route();
  ready.then(render);
});
// The page script ran: index.html's load watchdog stands down (and hides its message if the script was just slow).
if (window.oacLoad) window.oacLoad.up();
