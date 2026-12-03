// Entry: router, header, pinned STOP, the mount polls, Status, Main menu, banners and the automatic clock.
import { t, getLang, setLang, LANGS, ready } from "./text.js";
import { link, onLink, send, stop, connect, stopPending, onStopOwed } from "./lx.js";
import { $, S, L, parseXu, on, emit, ask, fillGrid, fmtDeg, getJson, postJson, setText } from "./ui.js";
import "./help.js";
import * as A from "./astro.js";
import "./point.js";
import "./planes.js";
import "./adjust.js";
import "./cam.js";
import "./files.js";
import "./optics.js";
import "./guide.js";
import "./solve.js";
import "./setup.js";
import "./net.js";
import "./start.js";
import "./fresh.js";

const PAGES = ["status", "menu", "start", "point", "adjust", "camera", "files", "settings"];
const TITLE = { status: "pStatus", menu: "pMenu", start: "pStart", point: "pPoint", adjust: "pAdjust", camera: "pCamera", files: "pFiles", settings: "pSettings" };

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

// ---- pinned STOP: :Q# with priority (the bridge writes it at once; it also stops its focuser) ----
// With the link down lx.js latches it and sends it first on the reconnect; the banner shows it pending till then.
$("stop").onclick = async () => {
  emit("stop");
  if (!stop(":Q#")) postJson("/api/focus", { stop: true }); // the mount is out of reach; the bridge's focuser may not be
};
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

// ---- polls: :XU#, :GR#, :GD# about once a second while the page is visible ----
let polling = false;
async function poll() {
  if (polling || !link.up || document.hidden) return;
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
  if (!S.xu) return;
  if (!S.xu.date || !S.xu.time) return pushTime();
  let off = await boardOffset();
  if (off !== null && Math.abs(off) > 2) {
    await new Promise((r) => setTimeout(r, 1500));
    off = await boardOffset();
  }
  // A right clock with another UTC offset (the bridge's SNTP set keeps the board's stored one): the phone's zone, quietly.
  const zone = Math.max(-12, Math.min(14, Math.round(-new Date().getTimezoneOffset() / 60)));
  if (off === null || Math.abs(off) <= 2) {
    S.clockOff = 0;
    if (off !== null && S.utcOff !== null && S.utcOff !== zone && L.idle() && !S.xu.synced) return pushTime();
  } else if (L.idle() && !S.xu.synced) return pushTime();
  else S.clockOff = off;
  render();
}
// The Robin rebooted while connected (its clock is unset again): push once more, at most every 10 s.
function clockGuard() {
  if ((!S.xu.date || !S.xu.time) && Date.now() - lastPush > 10000) pushTime();
}

// ---- Status ----
const STATES = ["stIdle", "stTracking", "stSlewing", "stJogging", "stParking", "stHoming", "stParked", "stFault"];
function hms(deg) {
  return deg == null || isNaN(deg) ? "-" : A.fmtRa(deg);
}
function renderStatus() {
  const xu = S.xu, now = new Date(), jd = A.jdOf(now);
  const stale = link.up && Date.now() - S.xuAt > 4000;
  setText($("stState"), !link.up ? t("connDown") : stale || !xu ? t("noReply") :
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

// ---- Main menu ----
function renderMenu() {
  const tracking = S.xu && S.xu.state === 1;
  $("mTrack").textContent = tracking ? t("trackStop") : t("trackHere");
  $("mTrack").disabled = !link.up || (!tracking && !L.goto());
}
$("mTrack").onclick = async () => {
  const tracking = S.xu && S.xu.state === 1;
  const r = await send(tracking ? ":MT0#" : ":MT1#");
  $("mMsg").textContent = r === "1" ? "" : t("refused");
  poll();
};
$("mStop").onclick = () => $("stop").onclick();

// ---- banners ----
// A language whose file did not load (text.js retries it first): the page stays as it was and a banner says so.
let langFail = null;
function banner() {
  const b = [];
  if (stopPending()) b.push([t("stopPending")]);
  if (!link.up) b.push([t("connDown")]);
  else if (S.xu) {
    if (S.xu.fault || S.xu.state === 7) b.push([t("stFault") + ": " + faultText(S.xu)]);
    if (!L.clock()) b.push([t("bClock")]);
    if (S.xu.low) b.push([t("bLow")]);
    if (S.xu.unsaved) b.push([t("bUnsaved")]);
  }
  if (S.clockOff) b.push([t("bClockOff", Math.round(S.clockOff)), t("bClockFix"), async () => {
    if (await ask(t("askClock"), t("bClockFix"))) pushTime();
  }]);
  if (langFail) b.push([t("langFail", LANGS[langFail]), t("langRetry"), () => switchLang(langFail)]);
  if (S.info && S.info.defaultPass) b.push([t("defaultPass")]);
  // The bridge's background release check found a newer release: it is never installed on its own.
  if (S.info && S.info.newer && S.page !== "settings") b.push([t("bUpdate", S.info.newer), t("bUpdateGo"), () => {
    location.hash = "#settings";
    document.querySelector("#setTabs [data-sub=upd]").click();
  }]);
  // No star catalog on the card and internet: the ~160 MB Tycho-2 build is offered, never started on its own.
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
  document.title = "OAFE · " + t(TITLE[S.page]);
  for (const e of document.querySelectorAll("[data-t]")) setText(e, t(e.dataset.t)); // keeps a ? button inside it
  const newer = !!(S.info && S.info.newer); // a dot on Settings and on its Update tab
  document.querySelector('.tabbar a[href="#settings"]').classList.toggle("badge", newer);
  document.querySelector("#setTabs [data-sub=upd]").classList.toggle("badge", newer);
  $("pageTitle").textContent = t(TITLE[S.page]);
  $("lang").value = getLang();
  $("lang").setAttribute("aria-label", t("langPick"));
  $("menuBtn").hidden = S.page === "menu";
  $("dot").className = "dot " + (link.up ? "up" : "wait");
  $("dot").title = link.up ? t("connUp") : t("connDown");
  $("dot").setAttribute("aria-label", $("dot").title);
  if (S.page === "status") renderStatus();
  if (S.page === "menu") renderMenu();
  banner();
  emit("render");
}
on("info", render);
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
  if (!document.hidden) poll();
});
addEventListener("pagehide", () => emit("hide"));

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
if (window.oafeLoad) window.oafeLoad.up();
