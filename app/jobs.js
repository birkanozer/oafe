// The activity banner: one strip above STOP lists what Iris runs (GET /api/jobs, push topic "jobs": firmware/iris/src/
// core/Jobs.hpp). One chip per job; a tap opens its line with Stop (a confirm box first: Stop / Keep going) or the note that
// it cannot be stopped now. The server decides what is safe: "cancel":false on the job, 409 "notnow" when it passed that point.
import { t } from "./text.js";
import { $, on, emit, el, ask, notify, getJson, postJson, keepAwake, runSeen, runOpen, runOwn, stopCam } from "./ui.js";
import { pushed } from "./push.js";

const POLL_MS = 3000; // while Iris does not push
let jobs = [], open = null;
const NAME = { light: "jobLight", dark: "jobDark", all: "jobAll", restack: "jobRestack", iris: "jobIris", motus: "jobMotus", catalog: "jobCatalog", check: "jobCheck" };

function chipText(j) {
  const p = j.percent != null ? j.percent + "%" : "";
  switch (j.kind) {
    case "light": return j.state === "stacking" ? t("jobLightStack") : t("jobLight") + " " + j.done + "/" + j.count;
    case "dark": return t("jobDark") + (j.pairs ? " " + j.pair + "/" + j.pairs : "");
    case "all": return [t("jobAll"), j.steps ? j.step + "/" + j.steps : "", p].filter(Boolean).join(" ");
    default: return [t(NAME[j.kind]), p].filter(Boolean).join(" ");
  }
}

// The two parts are built once and only their insides change; a rebuild keeps the focus on the same chip or Stop button.
const chipsBox = el("div", { class: "chips" }), panelBox = el("div", { class: "jobPanel" });
$("jobs").append(chipsBox, panelBox);
let shape = ""; // the chips' kinds, the open one and its cancel flag: an unchanged shape only updates the numbers
// Where the focus goes when its chip or Stop button is gone (a stopped job): another chip, else the page title (a
// focused element removed from the page leaves the focus on <body>).
function refocus(kind) {
  const to = ($("jobs").hidden ? null : chipsBox.querySelector('[data-kind="' + kind + '"]') || chipsBox.querySelector(".chip")) || $("pageTitle");
  if (to === $("pageTitle")) to.tabIndex = -1;
  to.focus({ preventScroll: true });
}
function render() {
  keepAwake("jobs", jobs.length > 0); // a session, darks, a catalog upload, an update: the screen stays on
  const box = $("jobs"), f = document.activeElement;
  const had = box.contains(f) && f !== box ? (f.classList.contains("jobStop") ? "stop" : f.dataset.kind) : null;
  const wasOpen = open;
  box.hidden = !jobs.length;
  if (!jobs.some((j) => j.kind === open)) open = null;
  if (box.hidden) {
    shape = "";
    if (had) refocus("");
    return;
  }
  const j = jobs.find((x) => x.kind === open);
  const key = jobs.map((x) => x.kind).join() + "|" + open + "|" + (j && j.cancel) + "|" + t("jobsH");
  if (key === shape) { // in place: a tap on a chip being replaced under the finger would be lost
    chipsBox.querySelectorAll(".chip").forEach((c, i) => {
      c.textContent = chipText(jobs[i]);
      c.style.setProperty("--p", jobs[i].percent != null ? jobs[i].percent + "%" : "0%");
    });
    const pt = panelBox.querySelector("span");
    if (pt && j.cancel) pt.textContent = chipText(j);
    return;
  }
  shape = key;
  box.setAttribute("aria-label", t("jobsH"));
  chipsBox.replaceChildren(...jobs.map((x) => el("button", {
    type: "button", class: "chip" + (x.kind === open ? " on" : ""), "data-kind": x.kind, "aria-expanded": x.kind === open ? "true" : "false",
    style: x.percent != null ? "--p:" + x.percent + "%" : null, onclick: () => { open = open === x.kind ? null : x.kind; render(); },
  }, chipText(x))));
  panelBox.style.display = j ? "" : "none";
  panelBox.replaceChildren(...(j ? [el("span", null, j.cancel ? chipText(j) : t("jobNoStop")),
    j.cancel ? el("button", { type: "button", class: "jobStop", onclick: () => stop(j) }, t("jobStop")) : null].filter(Boolean) : []));
  const stopBtn = had === "stop" && panelBox.querySelector(".jobStop");
  if (stopBtn) stopBtn.focus({ preventScroll: true });
  else if (had) refocus(had === "stop" ? wasOpen : had);
}

async function stop(j) {
  // A session's stack stops as a re-stack does: the RAW frames stay, no stack is written.
  const key = j.state === "stacking" && (j.kind === "light" || j.kind === "dark") ? "jobAsk_restack" : "jobAsk_" + j.kind;
  if (!(await ask(t(key), t("jobStop"), null, t("jobKeep")))) return;
  const say = (s) => notify(NAME[j.kind], s);
  say("");
  // A session has its own stop (frames stay and are stacked); the other jobs go through Iris's cancel rules.
  const cam = j.kind === "light" || j.kind === "dark";
  if (!cam) runOwn(j.kind);
  const r = cam ? await stopCam() : await postJson("/api/jobs/cancel", { kind: j.kind });
  if (!cam && r.status !== 200) runOwn(j.kind, false);
  if (r.status === 409 && r.j.error === "notnow") say(t("jobLate"));
  else if (r.status !== 200 && r.j.error !== "nojob") say(r.status === 0 ? t("noIris") : String(r.j.error || r.status));
  else if (!cam) { // cancelled (or already gone): its chip goes now, not at the next push
    seq++; // a GET already on its way must not bring it back
    jobs = jobs.filter((x) => x.kind !== j.kind);
    render();
  }
  poll();
}

// "jobend" (kind): one of the camera's jobs this page started or saw running left the list; ses.js reads how it went.
function set(body) {
  jobs = (body && Array.isArray(body.jobs) ? body.jobs : []);
  render();
  for (const kind of ["light", "dark", "restack"])
    if (jobs.some((j) => j.kind === kind)) kind === "dark" ? seeDark() : runSeen(kind);
    else {
      if (kind === "dark") darkAsked = false;
      if (runOpen(kind)) emit("jobend", kind);
    }
}
// A Sky test is listed as "dark" too: only the dark run's own status opens one, asked once while the job is listed.
let darkAsked = false;
async function seeDark() {
  if (darkAsked || runOpen("dark")) return;
  darkAsked = true;
  const s = await getJson("/api/cam/darks");
  if (!s) darkAsked = false; // no answer: asked again with the next list
  else if (s.state === "running") runSeen("dark");
}
let seq = 0; // the newest request or push wins: an older GET answering late must not undo a fresher body
async function poll() {
  const n = ++seq;
  const b = await getJson("/api/jobs");
  if (b && n === seq) set(b); // an Iris without the route (older): no banner
}
on("push:jobs", (b) => { seq++; set(b); });
on("lang", render);
on("ask", () => { $("jobs").inert = !$("ask").hidden; }); // the box answers first, as the tab bar
setInterval(() => { if (!document.hidden && !pushed("jobs")) poll(); }, POLL_MS);
poll();

// The banner is part of the dock: pages leave room for it through --jobsH (style.css adds it to --dock).
new ResizeObserver(() => document.documentElement.style.setProperty("--jobsH", $("jobs").hidden ? "0px" : $("jobs").offsetHeight + 4 + "px")).observe($("jobs"));
