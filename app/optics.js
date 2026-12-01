// Telescope & optics (GET/POST /api/optics, stored on the bridge). Settings › Optics builds it step by step: the
// telescope, its eyepieces and Barlows, then the presets (a matrix of eyepiece x Barlow cells) and the camera. The
// active preset drives the pixel scale the bridge uses for plate solving, guiding and the FITS headers; the Status
// and Camera pages switch it from a chip, always after a confirm, never while a session, solve or guiding runs.
import { t, errText } from "./text.js";
import { $, on, el, ask, getJson, postJson } from "./ui.js";

let o = null;
let pending = 0; // changes in flight (post): steps 2 and 3 are disabled until the Link answers
export const getOptics = () => o;

const num = (v, n) => Math.round(v * 10 ** n) / 10 ** n; // the bridge reads at most 6 decimals
const mm = (v) => num(v, 2) + " mm";
const barlowName = (b) => (b < 1 ? t("optReducer", b) : b + "× Barlow");
const barlowShort = (b) => (b < 1 ? t("optReducer", b) : b + "×");
const eyeName = (e) => e[0] + " mm" + (e[1] ? " · " + e[1] + "°" : "");
const fovText = () => t("optFov", o.fovW.toFixed(2), o.fovH.toFixed(2), o.scale.toFixed(2));
const prime = () => o.camMode === "prime";
const ofMode = (p) => (p.e < 0) === prime();
const modePresets = () => o.presets.map((p, i) => [p, i]).filter(([p]) => ofMode(p));
// Names hold at most 23 UTF-8 bytes on the bridge (Turkish letters take two).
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
// The preset the bridge falls back to when the active one goes with `gone` (indices): the mode's first other one.
const fallback = (gone) => modePresets().find(([, i]) => !gone.includes(i))?.[0] || null;
const afterText = (next) => (next ? t("optInstead", presetName(next), next.scale.toFixed(2)) : t("optNoneAfter"));

// ---- the chips (Status, Camera) ----
function fillChip(sel, msg) {
  if (document.activeElement === sel) return; // a refresh must not close the picker under the finger
  if (!o) {
    sel.replaceChildren(el("option", { value: "" }, t("noBridge")));
    sel.disabled = true;
    return;
  }
  const items = modePresets();
  const opts = items.map(([p, i]) => el("option", { value: i }, presetName(p) + " · " + p.scale.toFixed(2) + "″/px"));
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
    e.target.blur(); // a focused picker is never refilled (fillChip), so the switch would not show
    switchTo(i, $(msg));
  };
}

// Every change of the active preset goes through here: a fresh state (busy), then the confirm, then the POST.
async function switchTo(i, msg) {
  await load();
  if (!o || i === o.active || !o.presets[i]) return;
  if (o.busy) return void (msg.textContent = t("optInUse"));
  const p = o.presets[i];
  if (await ask(t("optAskSwitch", presetName(p), p.scale.toFixed(2)), t("optSwitch"))) await post({ preset: i }, msg);
}

// ---- render ----
function render() {
  for (const id of ["camFov", "afFov"]) $(id).textContent = o && o.scale > 0 ? fovText() : "";
  fillChip($("optChip"), $("optChipMsg"));
  fillChip($("optChipCam"), $("optChipCamMsg"));
  const noTel = !o || o.tel === 0;
  $("optStep2").disabled = $("optStep3").disabled = noTel || pending > 0; // a change in flight: the lists wait for it
  $("optStart").hidden = !o || o.tel !== 0;
  $("optNew").hidden = noTel;
  if (!o) return void ($("optSum").textContent = t("noBridge"));
  // The active preset's summary (Camera page); the chip's message above says what is missing.
  if (o.active < 0) $("optSum").textContent = noTel ? "" : t("optNoActive");
  else {
    const rows = [t("optActiveIs", presetName(o.presets[o.active])), t("optEfl", Math.round(o.efl), o.fRatio.toFixed(1)), fovText()];
    if (o.mode === "afocal") rows.push(t("optVisual", Math.round(o.mag), o.exitPupil.toFixed(1)) +
      (o.trueField ? " · " + t("optTrue", o.trueField.toFixed(2)) : ""));
    $("optSum").textContent = rows.join(" · ");
  }
  const w = [];
  if (o.warn.includes("pupil")) w.push(t("optWarnPupil", o.exitPupil.toFixed(1), o.opening, Math.round(100 * (1 - (o.opening / o.exitPupil) ** 2))));
  if (o.warn.includes("field")) w.push(t("optWarnField", Math.round(o.circlePx), o.h));
  $("optWarn").textContent = w.join(" ");
  // Step 1 and the camera.
  const val = (id, v) => { if (document.activeElement !== $(id)) $(id).value = v; };
  val("optName", o.name); val("optTel", o.tel || ""); val("optAp", o.ap || "");
  val("optLens", o.lens); val("optPitch", o.pitch); val("optMode", o.camMode); val("optWbR", o.wbR); val("optWbB", o.wbB);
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
      const k = o.presets.findIndex((p) => p.e === e && p.b === b), p = o.presets[k];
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
    if (renaming === i) {
      const inp = el("input", { value: p.n, maxlength: 23, placeholder: presetName({ ...p, n: "" }), "aria-label": t("optPname"), title: t("help_optPname") });
      const ok = async () => { if (await post({ namePreset: i, pname: bytes23(inp.value) }, $("optMsg3"))) { renaming = -1; render(); } };
      inp.onkeydown = (ev) => { if (ev.key === "Enter") ok(); };
      return el("li", null, inp,
        el("button", { type: "button", "aria-label": t("optSave"), onclick: ok }, "✓"),
        el("button", { type: "button", "aria-label": t("cancel"), onclick: () => { renaming = -1; render(); } }, "✕"));
    }
    const meta = [t("optPresetLine", p.scale.toFixed(2), p.fovW.toFixed(2), p.fovH.toFixed(2))];
    if (p.mag) meta.push(t("optMag", Math.round(p.mag)));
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
const ident = (s, p) => (p.e < 0 ? "p" : s.eyes[p.e][0]) + "/" + (p.b < 0 ? 1 : s.barlows[p.b]);
// While a change is in flight steps 2 and 3 (lists, matrix, presets) are disabled, so a second tap cannot land on
// indices that are about to shift, and a box the user ticked is not unticked by a refresh meanwhile.
const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const count = (s) => s.eyes.length + s.barlows.length + s.presets.length;
const grows = (b) => "addEye" in b || "addBarlow" in b || "addPreset" in b;
const shrinks = (b) => "delEye" in b || "delBarlow" in b || "delPreset" in b;
// No answer at all (a starved socket, a dropped packet): the change may or may not have landed. One more try after a
// short wait. A repeated set is harmless; an add or a delete (by index) would double, so the Link's state says first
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
// One change; the Link answers with the new state. True when applied.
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
  post({ name: bytes23($("optName").value), tel: num(+$("optTel").value, 3), ap: num(+$("optAp").value, 3) }, $("optMsg1"));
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
$("optCamForm").onsubmit = (e) => {
  e.preventDefault();
  const v = (id) => num(+$(id).value, 3);
  post({ lens: v("optLens"), pitch: v("optPitch"), wbR: v("optWbR"), wbB: v("optWbB") });
};
$("optGo").onclick = (e) => {
  e.preventDefault();
  location.hash = "#settings";
  document.querySelector("#setTabs [data-sub=opt]").click();
};

// After a plate solve: set the camera lens so the derived scale matches the measured one (afocal only).
export async function useMeasured(scale) {
  if (!o || o.mode !== "afocal") return;
  if (!(await ask(t("optAskMeasured", scale.toFixed(3), mm(o.lens), mm((o.lens * o.scale) / scale)), t("apply")))) return;
  await post({ measured: num(scale, 4) }, $("optChipCamMsg"));
}

on("page", (p) => { if (p === "status" || p === "camera" || p === "adjust") load(); });
on("sub", (s) => { if (s === "opt") load(); });
on("lang", () => { formMode("e"); formMode("b"); render(); });
load();
