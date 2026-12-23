// The explainer page (explain.html): every number and figure for the rig set in the calculator (rig.js, read only) and
// one eyepiece x Barlow of it, picked at the top. The model is reach.js; the example objects come from ngc.json.
import * as M from "./reach.js";
import * as Rig from "./rig.js";
import { judge } from "./tonight.js";
import { init, t, lang } from "./text.js";

const $ = (id) => document.getElementById(id);
const EXAMPLES = ["57", "27", "13", "42", "31", "51"]; // Messier numbers, looked up in ngc.json
const SB_EX = 21; // the example nebula (mag/arcsec2) of the noise and Moon sections
const RED = "#dd4444";
let objs = null;
let p = null; // the rig

const num = (x, d) => x.toLocaleString(lang, { minimumFractionDigits: d, maximumFractionDigits: d });
const secs = (s) => {
  const m = Math.round(s / 60);
  return s < 60 ? t("sec", Math.round(s)) : m < 60 ? t("min", m) : t("hmin", Math.floor(m / 60), String(m % 60).padStart(2, "0"));
};
const sky = (q) => num(q, 1) + " mag/arcsec²";
const svg = (el, html) => { el.innerHTML = html; }; // markup built here from numbers only

fetch("ngc.json").then((r) => (r.ok ? r.json() : null)).then((j) => { if (j) { objs = j.rows.map(M.obj); draw(); } }).catch(() => {});

function picks() {
  for (const [id, items, label] of [["eye", p.eyepieces, (e) => Rig.eyeLabel(e, p.eyepieces)], ["bar", M.barlowSet(p.barlows), Rig.barlowLabel]]) {
    const sel = $(id), prev = sel.value;
    sel.textContent = "";
    items.forEach((x, i) => sel.add(new Option(label(x), i)));
    sel.value = prev !== "" && +prev < items.length ? prev : "0";
  }
}

// Frames and total time for SNR 10 on sb with frames of exp s.
function clear(o, sb, exp) {
  const x = 10 / M.snr1(p, o, sb, exp), n = Math.ceil(x * x);
  return { n, s: n * exp };
}

function draw() {
  p = Rig.current();
  $("rigSum").textContent = Rig.summary(p);
  picks();
  const eye = p.eyepieces[+$("eye").value], b = M.barlowSet(p.barlows)[+$("bar").value];
  const o = M.optics(p, eye.f, b, eye.afov), exp = M.expOf(p), ep = p.d / o.mag;
  const sw = p.w * o.scale / 60, sh = p.h * o.scale / 60, circle = eye.afov / o.mag * 60;
  const name = Rig.comboLabel(eye, b, p.eyepieces);
  $("you").textContent = t("exYou", name, Rig.fmt(p.d), Rig.fmt(p.fl), num(o.mag, 0), num(o.fw, 0), num(o.fh, 0),
    num(o.scale, 2), num(ep, 1), Math.round(100 * o.light));

  // Examples
  $("exTime").textContent = t("exTime", Rig.fmt(exp), sky(p.sky));
  const ul = $("examples");
  ul.textContent = "";
  $("exTry").hidden = true;
  for (const m of EXAMPLES) {
    const ob = objs && objs.find((x) => x.m === m);
    if (!ob) continue;
    const label = "M " + m + (ob.common ? " (" + ob.common + ")" : ""), sb = M.presetSb(p, o, ob), { n, tryIt } = judge(p, o, ob, null);
    if (tryIt) $("exTry").hidden = false;
    const li = document.createElement("li");
    li.textContent = tryIt ? t("exExTry", label) : n == null ? t("exExOver", label, M.K.maxFrames) : n > M.K.maxFrames ? t("exExOver", label, M.K.maxFrames)
      : t(sb !== ob.sb ? "exExCore" : "exEx", label, n, secs(n * exp));
    ul.appendChild(li);
  }
  $("exExNote").hidden = !ul.children.length;
  if (!ul.children.length) { const li = document.createElement("li"); li.textContent = t("exNoData"); ul.appendChild(li); }

  // Pixel scale
  const efl = o.mag * p.camFl;
  $("exScale").textContent = t("exScale", num(o.mag, 0), Rig.fmt(p.camFl), num(efl, 0), Rig.fmt(p.pixUm), num(o.scale, 2),
    t(o.scale < 1.5 ? "exScaleFine" : o.scale <= 3.5 ? "exScaleOk" : "exScaleCoarse"));

  // Field, and figure 4 to scale
  $("exField").textContent = t("exField", num(sw, 0), num(sh, 0), Rig.fmt(eye.afov), num(o.mag, 0), num(circle, 0),
    circle < Math.hypot(sw, sh) ? t("exFieldCircle", num(o.fw, 0), num(o.fh, 0)) : t("exFieldSensor"),
    t(o.fw >= 31 && o.fh >= 31 ? "exMoonFits" : "exMoonPart"));
  const k4 = 180 / Math.max(sw, sh, circle, 31), cx = 160, cy = 100;
  svg($("fig4"), `<clipPath id="c4"><circle cx="${cx}" cy="${cy}" r="${circle * k4 / 2}"/></clipPath>
    <rect x="${cx - sw * k4 / 2}" y="${cy - sh * k4 / 2}" width="${sw * k4}" height="${sh * k4}" fill="none" stroke="${RED}" opacity=".5"/>
    <rect x="${cx - sw * k4 / 2}" y="${cy - sh * k4 / 2}" width="${sw * k4}" height="${sh * k4}" fill="${RED}" opacity=".25" clip-path="url(#c4)"/>
    <circle cx="${cx}" cy="${cy}" r="${circle * k4 / 2}" fill="none" stroke="${RED}"/>
    <circle cx="${cx}" cy="${cy}" r="${31 * k4 / 2}" fill="none" stroke="${RED}" stroke-dasharray="4 3"/>`);

  // Exit pupil, and figure 2 to scale
  $("exPupil").textContent = t("exPupil", Rig.fmt(p.d), num(o.mag, 0), num(ep, 1), Rig.fmt(p.pupil),
    o.light < 1 ? t("exPupilLoss", Math.round(100 * o.light)) : t("exPupilOk"));
  const k2 = 55 / Math.max(ep, p.pupil);
  svg($("fig2"), `<circle cx="160" cy="65" r="${p.pupil * k2}" fill="${RED}" opacity=".6"/>
    <circle cx="160" cy="65" r="${ep * k2}" fill="${RED}" fill-opacity=".15" stroke="${RED}"/>`);

  // Read noise, and figure 3: total time for a clear result with three frame lengths
  const exps = [...new Set([Math.min(5, exp), Math.max(1, Math.round(exp / 2)), exp])].sort((a, b) => a - b); // last = longest
  const tot = exps.map((e) => clear(o, SB_EX, e));
  $("exNoise").textContent = t("exNoise", Rig.fmt(p.noise), SB_EX, secs(tot[0].s), Rig.fmt(exps[0]), secs(tot[tot.length - 1].s), Rig.fmt(exp));
  const most = Math.max(...tot.map((x) => x.s));
  svg($("fig3"), tot.map((x, i) => {
    const w = Math.max(2, 160 * x.s / most), y = 14 + 40 * i;
    return `<rect x="60" y="${y}" width="${w}" height="22" opacity=".8"/><text x="8" y="${y + 16}">${t("sec", Rig.fmt(exps[i]))}</text>
      <text x="${66 + w}" y="${y + 16}">${secs(x.s)}</text>`;
  }).join(""));
  $("f3").textContent = t("exFig3", SB_EX);

  // Throughput, gain and bits
  $("exTp").textContent = t("exTp", Math.round(100 * p.tp));
  $("exGain").textContent = t("exGain", 2 ** p.bits - 1, p.bits);

  // Sky and Moon
  $("exSky").textContent = t("exSky", sky(p.sky));
  const full = M.moonFactor(p.sky, 45, 0, 60, 45), half = M.moonFactor(p.sky, 45, 90, 60, 45);
  const worth = (M.snr1(p, o, SB_EX, exp, full) / M.snr1(p, o, SB_EX, exp)) ** 2;
  $("exMoon").textContent = t("exMoon", sky(p.sky), sky(p.sky - 2.5 * Math.log10(full)), Math.round(100 * worth),
    num(1 / worth, 1), sky(p.sky - 2.5 * Math.log10(half)));
}

$("eye").onchange = $("bar").onchange = draw;
addEventListener("pageshow", (e) => { if (e.persisted) draw(); }); // back from the calculator: the setup may have changed
init(draw).then(draw);
if ("serviceWorker" in navigator) navigator.serviceWorker.register("sw.js").catch(() => {});
