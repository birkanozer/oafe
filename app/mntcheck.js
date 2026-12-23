// Adjust > Check (m20, GET/POST /api/mount/check): Motus moves RA and DEC about 2.5 degrees and back and measures the
// motor load. Run, the verdicts and graph per axis, Save as baseline, the check after Align, the last nights. The tab
// stays hidden until Iris says the board can do it (motus). While a run goes the page reads the GET every second (also
// with another page in front) and the docked bar offers STOP (S.mountRun, app.js).
import { t, getLang, errText } from "./text.js";
import { link } from "./lx.js";
import { $, S, L, on, el, ask, notify, fetchApi, postJson, stopMark, runStart, runSeen, runOpen, runEnd } from "./ui.js";
import { wantPush } from "./push.js";
import { watching } from "./prime.js";
import { adjustSub, adjustGo } from "./adjust.js";
import { loadChart, loadText, isBaseRun, refFor } from "./loadchart.js";
import { utcNow } from "./cam.js";

const AXES = ["RA", "DEC"];
let d = null, timer = 0; // the last GET body; null until read
let idleAt = 0; // since when a run this page follows (ui.js runStart) is over with no result of its own yet
let saving = 0; // until when a queued Save is waited for (ms; 0: none)
const COLD_C = 10; // below this the camera temperature goes with a high load
const shown = () => S.page === "adjust" && adjustSub() === "check";
const running = () => !!d && d.state === "run";

// A run's identity: a stopped or lost one is over before Iris has read its result, "last" is the run before it until then.
const keyOf = (run) => (run ? JSON.stringify([run.utc, run.kind, run.why, run.sg]) : "");
const NO_RESULT_MS = 30000;

async function load() {
  const asked = performance.now();
  let got = false;
  try {
    const r = await fetchApi("/api/mount/check", { cache: "no-store" });
    if (r.status === 404) d = { motus: false }; // an Iris before the check
    else if (r.ok) {
      d = await r.json();
      got = true;
    }
  } catch (e) { /* no reply: keep the last */ }
  if (got && !running()) ended(asked);
  update();
}
function ended(asked) {
  let run = d.last || { why: "nomount" }, end = runEnd("check", asked, keyOf(d.last)); // none any more: Iris restarted
  if (!end && runOpen("check")) {
    idleAt = S.xu && S.xu.state > 1 && S.xu.state < 6 ? asked : idleAt || asked; // Iris reads the result once the mount rests
    if (asked - idleAt < NO_RESULT_MS) return;
    run = { why: "nomount" }; // no result came
    end = runEnd("check", asked);
  }
  if (end && !watching() && (run.ok || !end.own)) notify("jobCheck", sumText(run), !!run.ok && !run.v.some((v) => v >= 2 && v <= 4)); // a high, low or near-stall load stays to be read
}
function update() {
  if (running()) {
    runSeen("check", keyOf(d.last));
    idleAt = 0;
  }
  S.mountRun = running();
  wantPush("mchk", shown() && !!d && d.motus === true);
  S.mountMotus = d ? d.motus : null; // guide.js: no hint when the board cannot check
  render();
  saved();
  clearTimeout(timer);
  // motus null (or nothing read): Iris does not know yet, asked again while on Adjust.
  const soon = running() || saving || runOpen("check") ? 1000 : S.page === "adjust" && (!d || d.motus == null) ? 3000 : 0;
  if (soon) timer = setTimeout(() => { if (!document.hidden) load(); }, soon);
}
// Save only queues :XKB#: it is saved once the GET's baseline is the last run's.
function saved() {
  if (!saving || !d) return;
  const run = d.last, done = !!run && [0, 1].every((i) => !run.v[i] || isBaseRun(run, d.base, i));
  if (!d.baseErr && !done && Date.now() < saving) return;
  saving = 0;
  notify("jobCheck", d.baseErr ? (d.baseErr === "refused" ? t("mcSaveRefused") : t("fail", errText(d.baseErr))) : done ? t("mcSaved") : errText("pending"), !d.baseErr && done);
}

const when = (utc) => (utc ? new Date(utc * 1000).toLocaleString(getLang(), { day: "numeric", month: "short", hour: "2-digit", minute: "2-digit" }) : "-");
const verdict = (v) => t("mcV_" + (v >= 1 && v <= 7 ? v : 0));
const whyText = (why) => (why && t("mcWhy_" + why) !== "mcWhy_" + why ? t("mcWhy_" + why) : "");
const failText = (run) => [t("mcFailed"), whyText(run.why)].filter(Boolean).join(" ");
const sumText = (run) => (run.ok ? AXES.map((n, i) => run.v[i] ? n + " " + verdict(run.v[i]) : "").filter(Boolean).join(" · ") : failText(run));

function axisCard(run, i) {
  const name = AXES[i], v = run.v[i];
  if (!v) return null; // not measured
  const isBase = isBaseRun(run, d.base, i), ref = refFor(run, d.base, i);
  const sg = [run.sg[2 * i], run.sg[2 * i + 1]];
  const spots = (run.spots && run.spots[i]) || [];
  const card = el("div", { class: "card" },
    el("h2", null, name + ": " + (isBase ? t("mcIsBase") : verdict(v))),
    el("p", null, t(ref ? "mcLoad" : "mcCounts", loadText(sg[0], ref && ref.sg[0]), loadText(sg[1], ref && ref.sg[1]))));
  const ten = !isBase && run.tension && run.tension[i];
  if (ten && ten !== "none" && t("mcT_" + ten) !== "mcT_" + ten) card.append(el("p", null, t("mcT_" + ten)));
  if (!isBase && v === 2 && run.tempC != null && run.tempC < COLD_C) card.append(el("p", { class: "hint" }, t("mcCold", run.tempC)));
  if (run.ok) {
    const b = run.bal && run.bal[i];
    card.append(el("p", { class: b ? null : "hint" }, b ? t("mcB_" + b, name) : t(i ? "mcPoseDec" : "mcPoseRa")));
  }
  const svg = run.fpd && run.prof && loadChart([run.prof[2 * i], run.prof[2 * i + 1]], ref && ref.prof, run.fpd[i], spots);
  if (svg) {
    const fig = el("div", { class: "mcPlot", role: "img", "aria-label": t("mcGraph", name) });
    fig.innerHTML = svg;
    card.append(fig, el("p", { class: "hint" }, t("mcLegend")));
    if (spots.length) card.append(el("p", null, t("mcSpots", spots.map((x) => (+x).toFixed(1) + "°").join(", "))));
  }
  return card;
}

// The buttons only: also on every :XU# (the results below are rebuilt on a new body or language alone).
function controls() {
  const ok = !!d && d.motus === true, can = ok && link.up && !watching() && !running();
  $("mcRun").disabled = !can || !L.noFault() || L.moving();
  $("mcSave").disabled = !can || !!saving || !d.last || !d.last.ok || d.last.v.some((v) => v === 4 || v === 6); // as Motus: no near stall, only at home
  $("mcAuto").disabled = !ok || !link.up || watching();
}
function render() {
  const motus = d ? d.motus : null; // null: not known yet, the tab and what it shows stay as they are
  if (motus != null) $("adCheckTab").hidden = !motus;
  if (motus === false && adjustSub() === "check") return adjustGo("step");
  controls();
  if (motus !== true) return;
  const run = d.last;
  $("mcAuto").checked = !!d.auto;
  $("mcBar").hidden = !running();
  $("mcBar").value = d.axis === "dec" ? 1 : 0;
  $("mcState").textContent = running() ? t(d.axis === "dec" ? "mcRunDec" : "mcRunRa") : "";
  $("mcBase").textContent = !d.base ? t("mcNoBase") : d.base.utc ? t("mcBaseAt", when(d.base.utc)) : t("mcBaseSet");
  $("mcLast").textContent = !run ? t("mcNever") : when(run.utc) + " · " + t("mcKind_" + run.kind) + (run.ok ? "" : " · " + failText(run));
  $("mcAxes").replaceChildren(...(run ? [0, 1].map((i) => axisCard(run, i)).filter(Boolean) : []));
  const runs = d.runs || [];
  $("mcHistT").hidden = $("mcHist").hidden = !runs.length;
  $("mcHist").replaceChildren(...runs.map((r) => el("li", null, el("span", { class: "name" }, when(r.utc) + " · " + t("mcKind_" + r.kind),
    el("span", { class: "meta" }, sumText(r))))));
}

async function post(body) {
  notify("jobCheck", "");
  const m = stopMark(), before = keyOf(d && d.last), r = await postJson("/api/mount/check", body);
  if (!r.j.ok) notify("jobCheck", t("fail", errText(r.j.error ?? r.status)));
  else if (body.start) {
    idleAt = 0;
    runStart("check", m, before);
  }
  await load();
  return !!r.j.ok;
}
$("mcRun").onclick = () => {
  $("mcRun").disabled = true; // a second tap before the reply
  post({ start: 3, time: utcNow() });
};
$("mcSave").onclick = async () => {
  if (!(await ask(t("mcAskBase"), t("mcSave")))) return;
  if (!(await post({ base: true }))) return;
  saving = Date.now() + 10000;
  load();
};
$("mcAuto").onchange = (e) => post({ auto: e.target.checked });

function front() {
  update();
  // Adjust: also decides whether the tab shows. Camera: whether the guiding hint may.
  if (S.page === "adjust" || (S.page === "camera" && (!d || d.motus == null))) load();
}
on("page", front);
on("adsub", front);
on("linkUp", front);
on("show", () => { if (S.page === "adjust" || running() || runOpen("check")) load(); });
on("xu", () => { if (shown()) controls(); });
on("prime", () => { if (shown()) controls(); });
on("lang", () => { if (d) render(); });
// Iris's push while the Check tab is open: the GET body without the history, read when a run starts or ends.
on("push:mchk", (b) => {
  const was = running();
  d = { ...d, baseErr: undefined, ...b }; // a body without baseErr has none
  if (was !== running()) load();
  else update();
});
