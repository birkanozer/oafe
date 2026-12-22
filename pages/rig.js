// The rig form both Pages share (calc.html, explain.html): telescope, eyepieces (each with its own apparent field),
// Barlows, camera profile and the site's sky, kept in localStorage "oac-calc" (one object: each page writes only its
// own keys into it, so neither drops the other's). The numbers it hands over are the model's rig (reach.js).
import * as M from "./reach.js";
import { t, lang } from "./text.js";

export const KEY = "oac-calc";
const $ = (id) => document.getElementById(id);
const EYE_MAX = 8;
// [id, label key, min, max, step]: the plain number fields.
const TEL = [["d", "aperture", 20, 500], ["fl", "focal", 100, 5000]];
const CAM = [["camFl", "camFl", 1, 100], ["pupil", "pupil", 0.2, 50], ["pixUm", "pix", 0.5, 20],
  ["w", "sensorW", 100, 20000, 1], ["h", "sensorH", 100, 20000, 1], ["noise", "noise", 0.1, 50],
  ["tp", "tp", 0.01, 1], ["exp", "camExp", 1, 600], ["bin", "bin", 1, 4, 1], ["bits", "bits", 8, 16, 1]];
const NUMS = [...TEL, ...CAM, ["sky", "sky", 16, 22.5]];

const num = (x, d) => x.toLocaleString(lang, { minimumFractionDigits: d, maximumFractionDigits: d });
export const fmt = (x) => x.toLocaleString(lang, { maximumFractionDigits: 2 });
const field = ([id, key, lo, hi, step]) => `<label><span data-t="${key}"></span><input id="${id}" type="number" min="${lo}"
  max="${hi}" step="${step || "any"}" inputmode="${step ? "numeric" : "decimal"}" required></label>`;

// The stored object (migrated to today's form), {} when there is none.
export function stored() {
  try { return M.migrate(JSON.parse(localStorage.getItem(KEY) || "null")); } catch (e) { return {}; }
}
// Merges v into the stored object.
export function store(v) {
  try { localStorage.setItem(KEY, JSON.stringify(Object.assign(stored(), v))); } catch (e) { /* not kept */ }
}

function eyeRow(e) {
  const row = document.createElement("div");
  row.className = "grid eye";
  row.innerHTML = `<label><span data-t="eyeName"></span><input class="en" maxlength="24" autocomplete="off"></label>
    <label><span data-t="eyeF"></span><input class="ef" type="number" min="2" max="60" step="any" inputmode="decimal"></label>
    <label><span data-t="afov"></span><input class="ea" type="number" min="20" max="120" step="any" inputmode="decimal"></label>
    <p><button type="button" class="del" data-t="eyeDel"></button> <span class="dim as" data-t="assumedAfov"></span></p>`;
  row.querySelector(".en").value = e.name || "";
  row.querySelector(".ef").value = e.f ?? "";
  row.querySelector(".ea").value = e.afov ?? "";
  row.querySelector(".as").hidden = !e.assumed;
  row.querySelector(".ea").addEventListener("input", () => { row.querySelector(".as").hidden = true; });
  row.querySelector(".del").onclick = () => { row.remove(); $("eyeAdd").disabled = false; $("eyes").dispatchEvent(new Event("input", { bubbles: true })); };
  row.querySelectorAll("[data-t]").forEach((el) => { el.textContent = t(el.dataset.t); });
  return row;
}

function setEyes(list) {
  $("eyes").textContent = "";
  for (const e of list.slice(0, EYE_MAX)) $("eyes").appendChild(eyeRow(e));
  $("eyeAdd").disabled = list.length >= EYE_MAX;
}

// Builds the form into el; onChange runs after every edit (the inputs as typed, valid or not).
export function build(el, onChange) {
  el.innerHTML = `<fieldset><legend data-t="fTel"></legend><div class="grid">${TEL.map(field).join("")}
    <label><span data-t="telType"></span><select id="type">${M.TYPES.map((k) => `<option value="${k}" data-t="type_${k}"></option>`).join("")}</select></label></div></fieldset>
  <fieldset><legend data-t="fEye"></legend><div id="eyes"></div>
    <p><button id="eyeAdd" type="button" data-t="eyeAdd"></button></p>
    <label><span data-t="barlows"></span><input id="barlows" autocomplete="off"></label></fieldset>
  <fieldset><legend data-t="fCam"></legend>
    <label><span data-t="camPick"></span><select id="cam"></select></label>
    <div class="grid">${CAM.map(field).join("")}</div><p class="dim" data-t="tpNote"></p></fieldset>
  <fieldset><legend data-t="fSky"></legend><div class="grid">
    <label><span data-t="skyPick"></span><select id="skyPre"></select></label>${field(NUMS[NUMS.length - 1])}</div>
    <p class="dim" data-t="skyNote"></p><p id="skyMeas" hidden></p></fieldset>`;
  $("eyeAdd").onclick = () => {
    $("eyes").appendChild(eyeRow({ afov: 52 }));
    $("eyeAdd").disabled = $("eyes").children.length >= EYE_MAX;
  };
  $("cam").onchange = () => {
    const c = M.CAMERAS[$("cam").value];
    if (c) for (const k of M.CAM_KEYS) $(k).value = c[k];
  };
  for (const k of M.CAM_KEYS) $(k).addEventListener("input", () => { $("cam").value = M.camOf(values()); });
  $("skyPre").onchange = () => { if ($("skyPre").value !== "") { $("sky").value = M.BORTLE[+$("skyPre").value]; skyPick(); } };
  $("sky").addEventListener("input", skyPick);
  relabel();
  if (onChange) el.addEventListener("input", onChange);
  if (onChange) el.addEventListener("change", onChange);
}

// Iris's measured sky (reach.js skyOfQuery: {sky, floor}) into the field, marked as measured (or as a lower bound)
// while the field holds that value: typing, a preset or Reset to another value drops the mark.
let meas = null;
export function setMeasured(m) {
  meas = m;
  $("sky").value = m.sky;
  skyPick();
}

function skyPick() {
  const i = M.BORTLE.indexOf(+$("sky").value);
  $("skyPre").value = $("sky").value !== "" && i >= 0 ? String(i) : "";
  if (meas && +$("sky").value !== meas.sky) meas = null;
  $("skyMeas").hidden = !meas;
  if (meas) $("skyMeas").textContent = t(meas.floor ? "skyMeasFloor" : "skyMeas", meas.sky);
}

// The menus' text in the page's language (after a language switch).
export function relabel() {
  const cam = $("cam").value, sky = $("skyPre").value, names = t("camNames");
  $("cam").textContent = "";
  for (const id of Object.keys(M.CAMERAS)) $("cam").add(new Option(names[id] || id, id));
  $("cam").add(new Option(t("custom"), "custom"));
  $("cam").value = cam || "ov5640";
  $("skyPre").textContent = "";
  M.BORTLE.forEach((q, i) => $("skyPre").add(new Option(t("bortleOpt", i + 1, t("bortle")[i], num(q, 1)), String(i))));
  $("skyPre").add(new Option(t("skyCustom"), ""));
  $("skyPre").value = sky;
  if (meas) $("skyMeas").textContent = t(meas.floor ? "skyMeasFloor" : "skyMeas", meas.sky);
  $("eyes").querySelectorAll("[data-t]").forEach((el) => { el.textContent = t(el.dataset.t); });
}

// Fills the form from a rig (migrated, defaults filled in).
export function fill(v) {
  for (const [k] of NUMS) if (v[k] != null) $(k).value = v[k];
  $("type").value = M.TYPES.includes(v.type) ? v.type : "mirror";
  const eyes = (v.eyepieces || []).filter((e) => e && typeof e === "object");
  setEyes(eyes.length ? eyes : M.DEFAULTS.eyepieces);
  $("barlows").value = (v.barlows || []).join(" ");
  $("cam").value = v.cam && (M.CAMERAS[v.cam] || v.cam === "custom") ? v.cam : M.camOf(v);
  skyPick();
}

// The form as typed (for camOf and storing), without checks.
function values() {
  const v = {};
  for (const [k] of NUMS) v[k] = $(k).value;
  return v;
}

const eyesOf = () => [...$("eyes").children].map((r) => {
  const e = { f: Number(r.querySelector(".ef").value.replace(",", ".")), afov: Number(r.querySelector(".ea").value.replace(",", ".")) };
  const name = r.querySelector(".en").value.trim();
  if (name) e.name = name;
  if (!r.querySelector(".as").hidden) e.assumed = true;
  return e;
});

// The model's rig, or { bad: label of the first bad field }.
export function read() {
  const p = { cam: $("cam").value, type: $("type").value }, bad = [];
  for (const [k] of NUMS) {
    const el = $(k), v = Number(el.value);
    if (el.value === "" || !(v >= +el.min && v <= +el.max)) bad.push(el); else p[k] = el.step === "1" ? Math.round(v) : v;
  }
  p.eyepieces = eyesOf();
  $("eyes").querySelectorAll(".ef, .ea").forEach((el) => {
    const v = Number(el.value.replace(",", "."));
    if (el.value === "" || !(v >= +el.min && v <= +el.max)) bad.push(el);
  });
  if (!p.eyepieces.length) bad.push($("eyeAdd"));
  p.barlows = M.parseList($("barlows").value, 0.2, 6);
  if (!p.barlows) bad.push($("barlows"));
  if (bad.length) {
    const el = bad[0];
    return { bad: el.id === "eyeAdd" ? t("noEyes") : el.closest("label").querySelector("span").textContent };
  }
  return { p };
}

// The label of eyepiece e among eyes: its name, else its focal length (with its field when another one has the same)
// (#n among unnamed eyepieces that are alike in both).
export function eyeLabel(e, eyes) {
  const twins = eyes.filter((x) => !x.name && x.f === e.f && x.afov === e.afov);
  return e.name || fmt(e.f) + " mm" + (eyes.filter((x) => x.f === e.f).length > 1 ? " " + fmt(e.afov) + "°" : "") +
    (twins.length > 1 ? " #" + (twins.indexOf(e) + 1) : "");
}
export const barlowLabel = (b) => (b === 1 ? t("none") : fmt(b) + "×");
