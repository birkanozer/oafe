// Telescope & optics (GET/POST /api/optics, stored on Iris). Settings › Optics builds it step by step: the
// telescope, its eyepieces and Barlows, then the presets (a matrix of eyepiece x Barlow cells) and the camera. The
// active preset drives the pixel scale Iris uses for plate solving, guiding and the FITS headers, and its camera
// position (eyepiece or finder: the Camera page's layout and guide calibration); the Status and Camera pages switch it
// from a dropdown, always after a confirm, never while a session, solve or calibration runs.
import { t, errText } from "./text.js";
import { $, on, emit, el, ask, getJson, postJson, sleep } from "./ui.js";
const lensSeen = () => { try { return localStorage.getItem("oac-lens-ok") !== null; } catch (e) { return false; } };
const lensOk = () => { try { localStorage.setItem("oac-lens-ok", "1"); } catch (e) { /* not kept */ } };

let o = null;
let pending = 0; // changes in flight (post): steps 2 and 3 are disabled until Iris answers
export const getOptics = () => o;
const finder = (p) => !!p && p.pos === "finder";

const num = (v, n) => Math.round(v * 10 ** n) / 10 ** n; // Iris reads at most 6 decimals
const mm = (v) => num(v, 2) + " mm";
const barlowName = (b) => (b < 1 ? t("optReducer", b) : b + "× Barlow");
const barlowShort = (b) => (b < 1 ? t("optReducer", b) : b + "×");
const eyeName = (e) => e[0] + " mm" + (e[1] ? " · " + e[1] + "°" : "");
const fovText = () => t("optFov", o.fovW.toFixed(2), o.fovH.toFixed(2), o.scale.toFixed(2));
const prime = () => o.camMode === "prime";
const ofMode = (p) => (p.e < 0) === prime();
const modePresets = () => o.presets.map((p, i) => [p, i]).filter(([p]) => ofMode(p));
// Names hold at most 23 UTF-8 bytes on Iris (Turkish letters take two).
function bytes23(s) {
  const enc = new TextEncoder();
  s = s.trim();
  while (enc.encode(s).length > 23) s = s.slice(0, -1);
  return s;
}

export function presetName(p) {
  if (p.n) return p.n;
  const base = p.e < 0 ? t("optPrimeRow") : o.eyes[p.e][0] + " mm";
  return p.b < 0 ? base : base + " + " + barlowShort(o.barlows[p.b]);
}
const warnText = (p) => [p.warn.includes("pupil") && t("optVignette"), p.warn.includes("field") && t("optDarkEdges")].filter(Boolean).join(", ");
// The preset Iris falls back to when the active one goes with `gone` (indices): the mode's first other one.
const fallback = (gone) => modePresets().find(([, i]) => !gone.includes(i))?.[0] || null;
const afterText = (next) => (next ? t("optInstead", presetName(next), next.scale.toFixed(2)) : t("optNoneAfter"));

// ---- the chips (Status, Camera) ----
function fillChip(sel, msg) {
  if (!o) {
    sel.replaceChildren(el("option", { value: "" }, t("noIris")));
    sel.disabled = true;
    return;
  }
  const items = modePresets();
  const opts = items.map(([p, i]) => el("option", { value: i }, presetName(p) + (finder(p) ? " · " + t("posFinder") : "") + " · " + p.scale.toFixed(2) + "″/px"));
  if (o.active < 0) opts.unshift(el("option", { value: "-1", disabled: true }, "—"));
  sel.replaceChildren(...opts);
  sel.value = String(o.active);
  sel.disabled = !items.length;
  msg.textContent = o.tel === 0 ? t("optNoTel") : !items.length ? t("optChipNone") : o.active < 0 ? t("optNoActive") : "";
}
for (const [id, msg] of [["optChip", "optChipMsg"], ["optChipCam", "optChipCamMsg"]]) {
  $(id).onchange = (e) => {
    const i = +e.target.value;
    e.target.value = String(o ? o.active : ""); // only a confirmed switch changes it
    switchTo(i, $(msg));
  };
}

// Every change of the active preset goes through here: a fresh state (busy), then the confirm, then the POST.
async function switchTo(i, msg) {
  await load();
  if (!o || i === o.active || !o.presets[i]) return;
  if (o.busy) return void (msg.textContent = t("optInUse"));
  const p = o.presets[i], now = o.presets[o.active];
  const q = t("optAskSwitch", presetName(p), p.scale.toFixed(2)) +
    (finder(p) !== finder(now) ? " " + t("optAskPos", t(finder(p) ? "posFinder" : "posEyepiece")) : "");
  if (await ask(q, t("optSwitch"))) await post({ preset: i }, msg);
}

// ---- render ----
function render() {
  $("afFov").textContent = o && o.scale > 0 ? fovText() : "";
  fillChip($("optChip"), $("optChipMsg"));
  fillChip($("optChipCam"), $("optChipCamMsg"));
  const noTel = !o || o.tel === 0;
  $("optStep2").disabled = $("optStep3").disabled = noTel || pending > 0; // a change in flight: the lists wait for it
  $("optStart").hidden = !o || o.tel !== 0;
  $("optNew").hidden = noTel;
  emit("optics", o); // the Camera page: field, scale and the eyepiece or finder layout
  if (!o) return;
  // Step 1 and the camera.
  const val = (id, v) => { if (document.activeElement !== $(id)) $(id).value = v; };
  val("optName", o.name); val("optType", o.type || "mirror"); val("optTel", o.tel || ""); val("optAp", o.ap || "");
  val("optLens", o.lens); val("optFap", o.fap || ""); val("optPitch", o.pitch); val("optMode", o.camMode); val("optWbR", o.wbR); val("optWbB", o.wbB); val("optLoc", o.location || "off");
  // The camera cannot report its lens: afocal presets with the lens still at the default (core/Optics opticsDefaults
  // 3.6 mm, never unset) ask for it, since it goes into every image as CAMLENS (m18), until this page has saved the
  // camera form or applied a measured value (a flag in this browser's storage: Iris has no "unset" state).
  $("optLensAsk").hidden = prime() || o.lens !== 3.6 || !modePresets().length || lensSeen();
  // The finder's aperture goes into every finder preset's images as APTDIA: asked while a finder preset exists (m26).
  const fin = o.presets.some(finder);
  $("optFapRow").hidden = !fin;
  $("optFapAsk").hidden = !fin || o.fap > 0;
  // Step 2.
  const list = (ul, items, name, kind) => ul.replaceChildren(...items.map((v, i) => el("li", null,
    el("span", { class: "name" }, name(v)),
    el("button", { type: "button", title: t("optEditEntry"), "aria-label": t("optEditEntry"), onclick: () => edit(kind, i) }, "✎"),
    el("button", { type: "button", title: t("optRemove"), "aria-label": t("optRemove"), onclick: () => delEntry(kind, i) }, "✕"))));
  list($("optEyes"), o.eyes, eyeName, "e");
  list($("optBarlows"), o.barlows, barlowName, "b");
  $("optEyesEmpty").hidden = noTel || o.eyes.length > 0;
  $("optBarlowsEmpty").hidden = noTel || o.barlows.length > 0;
  // Step 3.
  renderMatrix();
  renderPresets();
}

function renderMatrix() {
  const rows = prime() ? [-1] : o.eyes.map((_, i) => i), cols = [-1, ...o.barlows.map((_, j) => j)];
  $("optMatrixHint").textContent = o.tel === 0 ? "" : prime() ? t("optMatrixPrime") : rows.length ? t("optMatrixHint") : t("optMatrixNoEyes");
  if (o.tel === 0 || !rows.length) return void $("optMatrix").replaceChildren();
  const head = el("tr", null, el("th", null), ...cols.map((b) => el("th", { scope: "col" }, b < 0 ? t("optNone") : o.barlows[b] + "×")));
  const body = rows.map((e) => el("tr", null,
    el("th", { scope: "row" }, e < 0 ? t("optPrimeRow") : o.eyes[e][0] + " mm"),
    ...cols.map((b) => {
      const k = o.presets.findIndex((p) => p.e === e && p.b === b && !finder(p)), p = o.presets[k]; // finder presets: the list only
      const label = presetName({ e, b, n: "" });
      return el("td", null,
        el("input", { type: "checkbox", checked: k >= 0, "aria-label": label, title: label, onchange: (ev) => toggle(e, b, k, ev.target) }),
        p ? el("small", null, p.scale.toFixed(2) + "″" + (p.warn.length ? " ⚠" : "")) : null);
    })));
  $("optMatrix").replaceChildren(el("thead", null, head), el("tbody", null, ...body));
}

let renaming = -1;
function renderPresets() {
  const items = o.tel === 0 ? [] : modePresets();
  $("optPresetsEmpty").hidden = o.tel === 0 || items.length > 0;
  $("optPresets").replaceChildren(...items.map(([p, i]) => {
    const on = i === o.active;
    if (renaming === i) { // the name, and whether this preset is the finder (with the finder's focal length)
      const msg = $("optMsg3");
      const inp = el("input", { value: p.n, maxlength: 23, placeholder: presetName({ ...p, n: "" }), "aria-label": t("optPname"), title: t("help_optPname") });
      const box = el("input", { type: "checkbox", checked: finder(p), "data-help": "help_optFinder" });
      const fl = el("input", { type: "number", min: 30, max: 2000, step: "any", inputmode: "decimal", value: finder(p) ? p.ffl : "" });
      const flRow = el("label", { hidden: !finder(p) }, el("span", null, t("optFfl")), fl);
      box.onchange = () => { flRow.hidden = !box.checked; };
      const ok = async () => {
        const fin = box.checked, f = num(+fl.value, 1);
        if (fin && !(f >= 30 && f <= 2000)) return void (msg.textContent = t("optFflBad"));
        if (inp.value.trim() !== p.n && !(await post({ namePreset: i, pname: bytes23(inp.value) }, msg))) return;
        if ((fin !== finder(p) || (fin && f !== p.ffl)) && !(await post(fin ? { posPreset: i, pos: "finder", ffl: f } : { posPreset: i, pos: "eyepiece" }, msg))) return;
        renaming = -1;
        render();
      };
      inp.onkeydown = (ev) => { if (ev.key === "Enter") ok(); };
      return el("li", { class: "edit" }, inp,
        el("button", { type: "button", "aria-label": t("optSave"), onclick: ok }, "✓"),
        el("button", { type: "button", "aria-label": t("cancel"), onclick: () => { renaming = -1; render(); } }, "✕"),
        el("label", { class: "inline" }, box, " ", el("span", null, t("optFinder"))), flRow);
    }
    const meta = [t("optPresetLine", p.scale.toFixed(2), p.fovW.toFixed(2), p.fovH.toFixed(2))];
    if (p.mag) meta.push(t("optMag", Math.round(p.mag)));
    if (finder(p)) meta.push(t("optFinderAt", p.ffl));
    const wt = warnText(p);
    return el("li", null,
      el("span", { class: "name" + (on ? " on" : "") }, (on ? "● " : "") + presetName(p),
        el("span", { class: "meta" }, meta.join(" · ") + (wt ? " · ⚠ " + wt : ""))),
      on ? el("span", { class: "hint" }, t("optInUseTag")) :
        el("button", { type: "button", onclick: () => switchTo(i, $("optMsg3")) }, t("optUse")),
      el("button", { type: "button", title: t("optRename"), "aria-label": t("optRename"), onclick: () => { renaming = i; render(); } }, "✎"));
  }));
}

// ---- data ----
export async function load() {
  if (pending) return; // the change in flight renders its own answer; a refresh now would untick its box
  o = (await getJson("/api/optics")) || o;
  render();
}

const ERR = { inuse: "optInUse", notel: "optErrNotel", dup: "optErrDup", nopreset: "optErrNoPreset" };
// Identity of a preset that survives index shifts: its eyepiece and Barlow values.
const ident = (s, p) => (p.e < 0 ? "p" : s.eyes[p.e][0]) + "/" + (p.b < 0 ? 1 : s.barlows[p.b]) + "/" + (p.pos || "");
// While a change is in flight steps 2 and 3 (lists, matrix, presets) are disabled, so a second tap cannot land on
// indices that are about to shift, and a box the user ticked is not unticked by a refresh meanwhile.
const count = (s) => s.eyes.length + s.barlows.length + s.presets.length;
const grows = (b) => "addEye" in b || "addBarlow" in b || "addPreset" in b;
const shrinks = (b) => "delEye" in b || "delBarlow" in b || "delPreset" in b;
// No answer at all (a starved socket, a dropped packet): the change may or may not have landed. One more try after a
// short wait. A repeated set is harmless; an add or a delete (by index) would double, so Iris's state says first
// whether it landed. A repeated addPreset that answers "dup" landed the first time.
async function retry(body, snap) {
  await sleep(800);
  if (snap && (grows(body) || shrinks(body))) {
    const s = await getJson("/api/optics");
    if (!s) return { status: 0, j: { error: "network" } };
    if (grows(body) ? count(s) > count(snap) : count(s) < count(snap)) return { status: 200, j: s };
  }
  const r = await postJson("/api/optics", body);
  if (r.status === 409 && r.j.error === "dup" && "addPreset" in body) {
    const s = await getJson("/api/optics");
    if (s) return { status: 200, j: s };
  }
  return r;
}
// One change; Iris answers with the new state. True when applied.
export async function post(body, msg = $("optMsg")) {
  const before = o && o.active >= 0 ? ident(o, o.presets[o.active]) : null;
  const snap = o;
  pending++;
  msg.textContent = t("optSaving");
  $("optStep2").disabled = $("optStep3").disabled = true; // no render here: the ticked box stays as it is
  let r;
  try {
    r = await postJson("/api/optics", body);
    if (r.status === 0) r = await retry(body, snap);
  } finally {
    pending--;
  }
  if (r.status !== 200) {
    const e = r.j.error ?? r.status;
    msg.textContent = r.status === 0 ? t("optNotSaved") : e === "inuse" ? t("optInUse") : t("fail", ERR[e] ? t(ERR[e]) : errText(e));
    render(); // a refused tick shows the stored state again
    return false;
  }
  o = r.j;
  msg.textContent = "";
  // A removal took the active preset with it: say what is in use now.
  if (before && ("delEye" in body || "delBarlow" in body || "delPreset" in body)) {
    const now = o.active >= 0 ? o.presets[o.active] : null;
    if (!now) msg.textContent = t("optFallbackNone");
    else if (ident(o, now) !== before) msg.textContent = t("optFallback", presetName(now));
  }
  render();
  return true;
}

// Removing an eyepiece or Barlow removes its presets: confirm when it has any, and say what replaces the active one.
async function delEntry(kind, i) {
  const msg = $("optMsg2");
  const hit = () => o.presets.map((p, k) => [p, k]).filter(([p]) => (kind === "e" ? p.e : p.b) === i);
  if (hit().some(([, k]) => k === o.active)) await load(); // fresh "busy" before the active preset can go
  const gone = hit();
  const body = kind === "e" ? { delEye: i } : { delBarlow: i };
  if (gone.length) {
    const activeGoes = gone.some(([, k]) => k === o.active);
    if (activeGoes && o.busy) return void (msg.textContent = t("optInUse"));
    let q = t("optAskDel", kind === "e" ? eyeName(o.eyes[i]) : barlowName(o.barlows[i]), gone.map(([p]) => presetName(p)).join(", "));
    if (activeGoes) {
      const next = fallback(gone.map(([, k]) => k));
      q += " " + t("optAskDelActive") + " " + afterText(next);
    }
    if (!(await ask(q, t("optRemove")))) return;
  }
  endEdit("e"); // indices shift: an edit or rename in progress would hit another entry
  endEdit("b");
  renaming = -1;
  post(body, msg);
}

// A matrix cell: tick adds the preset, untick removes it (the active one only after a confirm).
async function toggle(e, b, k, box) {
  const msg = $("optMsg3");
  renaming = -1; // preset indices shift
  if (box.checked) return void post({ addPreset: true, pe: e, pb: b }, msg);
  if (k !== o.active) return void post({ delPreset: k }, msg);
  await load();
  if (o.busy) {
    msg.textContent = t("optInUse");
    return render();
  }
  const next = fallback([k]);
  const q = t("optAskUntick", presetName(o.presets[k])) + " " + afterText(next);
  if (await ask(q, t("optRemove"))) post({ delPreset: k }, msg);
  else render();
}

// Step 2: the add forms double as edit forms (✎ fills them).
const editing = { e: -1, b: -1 };
function edit(kind, i) {
  editing[kind] = i;
  if (kind === "e") {
    $("optAddEye").value = o.eyes[i][0];
    $("optAfov").value = o.eyes[i][1] || "";
  } else $("optAddBarlow").value = o.barlows[i];
  formMode(kind);
  $(kind === "e" ? "optAddEye" : "optAddBarlow").focus();
}
function formMode(kind) {
  const ed = editing[kind] >= 0, p = kind === "e" ? "optEye" : "optBarlow";
  $(p + "Ok").dataset.t = ed ? "optSave" : "optAdd";
  $(p + "Ok").textContent = t($(p + "Ok").dataset.t);
  $(p + "Cancel").hidden = !ed;
}
function endEdit(kind) {
  editing[kind] = -1;
  if (kind === "e") $("optAddEye").value = $("optAfov").value = "";
  else $("optAddBarlow").value = "";
  formMode(kind);
}
$("optEyeCancel").onclick = () => endEdit("e");
$("optBarlowCancel").onclick = () => endEdit("b");
$("optEyeForm").onsubmit = async (e) => {
  e.preventDefault();
  const fl = num(+$("optAddEye").value, 2), afov = $("optAfov").value ? num(+$("optAfov").value, 1) : 0;
  const body = editing.e >= 0 ? { setEye: editing.e, fl, afov } : afov ? { addEye: fl, afov } : { addEye: fl };
  if (await post(body, $("optMsg2"))) endEdit("e");
};
$("optBarlowForm").onsubmit = async (e) => {
  e.preventDefault();
  const f = num(+$("optAddBarlow").value, 3);
  if (await post(editing.b >= 0 ? { setBarlow: editing.b, factor: f } : { addBarlow: f }, $("optMsg2"))) endEdit("b");
};

// Step 1.
$("optTelForm").onsubmit = (e) => {
  e.preventDefault();
  post({ name: bytes23($("optName").value), type: $("optType").value, tel: num(+$("optTel").value, 3), ap: num(+$("optAp").value, 3) }, $("optMsg1"));
};
$("optNew").onclick = async () => {
  if (!(await ask(t("optAskNew"), t("optNew")))) return;
  endEdit("e");
  endEdit("b");
  post({ clear: true }, $("optMsg1"));
};

// The camera: the mode picks the other kind of preset, so it is a preset change too.
$("optMode").onchange = async (e) => {
  const m = e.target.value;
  e.target.value = o ? o.camMode : "afocal";
  e.target.blur(); // render() leaves a focused field alone
  await load();
  if (!o || m === o.camMode) return;
  if (o.busy) return void ($("optMsg").textContent = t("optInUse"));
  const next = o.presets.find((p) => (p.e < 0) === (m === "prime")), label = t(m === "prime" ? "optPrime" : "optAfocal");
  const q = next ? t("optAskMode", label, presetName(next), next.scale.toFixed(2)) : t("optAskModeNone", label);
  if (await ask(q, t("optSwitch"))) post({ mode: m });
};
// The location in images (FITS SITELAT/SITELONG, the stack JPEG's GPS tags, the session text): saved at once.
$("optLoc").onchange = (e) => {
  const v = e.target.value;
  e.target.blur(); // render() leaves a focused field alone
  post({ location: v });
};
$("optCamForm").onsubmit = (e) => {
  e.preventDefault();
  lensOk();
  const v = (id) => num(+$(id).value, 3);
  post({ lens: v("optLens"), fap: Math.round(+$("optFap").value) || 0, pitch: v("optPitch"), wbR: v("optWbR"), wbB: v("optWbB") });
};
// After a plate solve: set the camera lens so the derived scale matches the measured one (afocal only); the answer goes
// to msg (the Align page's Advanced card).
export async function useMeasured(scale, msg) {
  if (!o || o.mode !== "afocal") return;
  if (!(await ask(t("optAskMeasured", scale.toFixed(3), mm(o.lens), mm((o.lens * o.scale) / scale)), t("apply")))) return;
  lensOk();
  await post({ measured: num(scale, 4) }, msg);
}

on("page", (p) => { if (["status", "point", "camera", "adjust"].includes(p)) load(); }); // point: the eyepiece gate; adjust: Align's Use measured
on("sub", (s) => { if (s === "opt") load(); });
on("lang", () => { formMode("e"); formMode("b"); render(); });
load();
