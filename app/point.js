// Point: RA/Dec editors, catalog search, the confirm card (Alt, Az, Sun distance) and GO / SYNC.
import { t, getLang, errText } from "./text.js";
import { send } from "./lx.js";
import { $, S, L, lockText, on, el, fillGrid, fmtDeg, stopMark, stopped } from "./ui.js";
import * as A from "./astro.js";
import { OBJECTS } from "./catalog.js";

const SUN_LIMIT = 15; // the firmware's GoTo check (core/ui/SkyMath.cpp)
let target = null; // {name, get: (jd) => {ra, dec} of date}
let cache = null; // the list's positions, recomputed every 30 s

const minAlt = () => {
  const r = S.rows.find((x) => x.key === "minalt");
  return r ? r.value : 0;
};
const nameOf = (o) => (getLang() === "tr" ? o.nameTr : o.name);
const site = () => S.site || { lat: 0, lonEast: 0 };

// Sun, Moon and planets first, then the catalog; each with its position of date and altitude now.
function objects() {
  const jd = A.jdOf(new Date());
  if (cache && jd - cache.jd < 30 / 86400) return cache.list;
  const s = site(), lst = A.lst(jd, s.lonEast);
  const sky = ["sun", "moon", ...A.PLANETS].map((id) => ({
    id, name: t("b_" + id), nameTr: t("b_" + id), type: id === "sun" || id === "moon" ? id : "planet", mag: -30,
    get: (j) => A.body(id, j, s.lat, s.lonEast),
  }));
  const list = [...sky, ...OBJECTS.map((o) => ({ ...o, get: (j) => A.precess(o.ra, o.dec, j) }))].map((o) => {
    const p = o.get(jd);
    return { ...o, alt: A.altAz(p.ra, p.dec, s.lat, lst).alt };
  });
  cache = { jd, list };
  return list;
}

function renderList() {
  const q = $("ptSearch").value.trim().toLowerCase().replace(/\s+/g, " ");
  const qId = q.replace(/\s/g, "");
  const up = $("ptUp").checked;
  let list = objects().filter((o) => !up || o.alt > 0);
  if (q) list = list.filter((o) => o.id.toLowerCase() === qId || o.name.toLowerCase().includes(q) ||
    o.nameTr.toLowerCase().includes(q) || (qId.length > 1 && o.id.toLowerCase().startsWith(qId)));
  else list = list.slice().sort((a, b) => a.mag - b.mag);
  $("ptList").replaceChildren(...list.slice(0, 40).map((o) => el("li", { onclick: () => pick(o) },
    el("span", { class: "name" }, o.id !== o.name && o.type !== "planet" && o.type !== "star" ? o.id + " " + nameOf(o) : nameOf(o)),
    el("span", { class: "meta" }, t("ty_" + o.type) + (o.mag > -30 ? " · " + o.mag.toFixed(1) : "") + " · " + fmtDeg(o.alt, 0)))));
}

function pick(o) {
  target = { name: o.id !== o.name && o.type !== "planet" && o.type !== "star" ? o.id + " " + nameOf(o) : nameOf(o), get: o.get };
  const p = o.get(A.jdOf(new Date()));
  $("ptRa").value = A.fmtRa(p.ra);
  $("ptDec").value = A.fmtDec(p.dec, ":");
  $("ptMsg").textContent = "";
  renderConfirm();
}

$("ptCheck").onclick = () => {
  const ra = A.parseSexa($("ptRa").value), dec = A.parseSexa($("ptDec").value);
  if (!(ra >= 0 && ra < 24) || !(dec >= -90 && dec <= 90)) return void ($("ptMsg").textContent = t("ptBad"));
  target = { name: A.fmtRa(ra * 15) + " " + A.fmtDec(dec, ":"), get: () => ({ ra: ra * 15, dec }) };
  $("ptMsg").textContent = "";
  renderConfirm();
};

function renderConfirm() {
  $("ptConfirm").hidden = !target;
  if (!target) return;
  const jd = A.jdOf(new Date()), s = site(), p = target.get(jd), sun = A.sun(jd);
  const h = A.altAz(p.ra, p.dec, s.lat, A.lst(jd, s.lonEast)), sd = A.separation(p.ra, p.dec, sun.ra, sun.dec);
  $("ptName").textContent = target.name;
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
}

// :MS# refusals (docs/lx200-extensions.md), the firmware's and the bridge's own.
export const MS_REPLY = {
  "1Driver fault": "msFault", "1Set date and time first": "bClock", "1Invalid target": "msInvalid",
  "1Too close to the Sun": "wSun", "1Below minimum altitude": "msLow", "1Queue full": "msQueue", "1Stopped": "msStopped",
  "1Target expired": "msExpired", "1Set the site first": "lkSite", "1Set home first": "lkHome",
};
// m: the caller's stopMark(); a STOP since sends nothing more (false).
export async function setTarget(p, m) {
  return !stopped(m) && (await send(":Sr" + A.fmtRa(p.ra) + "#")) === "1" && !stopped(m) &&
    (await send(":Sd" + A.fmtDec(p.dec) + "#")) === "1" && !stopped(m);
}
$("ptGo").onclick = async () => {
  if (!target) return;
  const p = target.get(A.jdOf(new Date()));
  $("ptMsg").textContent = "…";
  const m = stopMark();
  if (!(await setTarget(p, m))) return void ($("ptMsg").textContent = stopped(m) ? t("fail", errText("stopped")) : t("ptRefused"));
  const r = await send(":MS#");
  $("ptMsg").textContent = r === "0" ? t("msOk", target.name) : r === null ? t("noReply") :
    MS_REPLY[r] ? t(MS_REPLY[r]) : t("msOther", r.slice(1));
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

$("ptSearch").oninput = renderList;
$("ptUp").onchange = renderList;
on("page", (p) => {
  if (p !== "point") return;
  cache = null;
  renderList();
  renderConfirm();
});
on("site", () => { cache = null; });
on("lang", () => { if (S.page === "point") { cache = null; renderList(); renderConfirm(); } });
on("render", () => {
  if (S.page !== "point") return;
  $("ptSearch").placeholder = t("ptSearchPh");
});
on("xu", () => { if (S.page === "point") renderConfirm(); });
setInterval(() => {
  if (S.page === "point" && !document.hidden) renderList();
}, 30000);
