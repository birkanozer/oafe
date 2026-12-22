// The activity banner: one strip above STOP lists what Iris runs (GET /api/jobs, push topic "jobs": firmware/iris/src/
// core/Jobs.hpp). One chip per job; a tap opens its line with Stop (a confirm box first: Stop / Keep going) or the note that
// it cannot be stopped now. The server decides what is safe: "cancel":false on the job, 409 "notnow" when it passed that point.
import { t } from "./text.js";
import { $, on, el, ask, getJson, postJson, keepAwake } from "./ui.js";
import { pushed } from "./push.js";

const POLL_MS = 3000; // while Iris does not push
let jobs = [], open = null, msgTimer = 0;

function chipText(j) {
  const p = j.percent != null ? j.percent + "%" : "";
  switch (j.kind) {
    case "light": return j.state === "stacking" ? t("jobLightStack") : t("jobLight") + " " + j.done + "/" + j.count;
    case "dark": return t("jobDark") + (j.pairs ? " " + j.pair + "/" + j.pairs : "");
    case "all": return [t("jobAll"), j.steps ? j.step + "/" + j.steps : "", p].filter(Boolean).join(" ");
    default: return [t({ restack: "jobRestack", iris: "jobIris", motus: "jobMotus", catalog: "jobCatalog", check: "jobCheck" }[j.kind]), p].filter(Boolean).join(" ");
  }
}

// The three parts are built once and only their insides change: the note stays one aria-live region (a rebuilt one is not
// announced), and a rebuild keeps the focus on the same chip or Stop button.
const chipsBox = el("div", { class: "chips" }), panelBox = el("div", { class: "jobPanel" }), note = el("p", { class: "msg", role: "status", "aria-live": "polite" });
$("jobs").append(chipsBox, panelBox, note);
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
  // A session has its own stop (frames stay and are stacked); the other jobs go through Iris's cancel rules.
  const r = j.kind === "light" || j.kind === "dark" ? await postJson("/api/cam/session", { stop: true }) : await postJson("/api/jobs/cancel", { kind: j.kind });
  if (r.status === 409 && r.j.error === "notnow") say(t("jobLate"));
  else if (r.status !== 200 && r.j.error !== "nojob") say(r.status === 0 ? t("noIris") : String(r.j.error || r.status));
  else if (j.kind !== "light" && j.kind !== "dark") { // cancelled (or already gone): its chip goes now, not at the next push
    seq++; // a GET already on its way must not bring it back
    jobs = jobs.filter((x) => x.kind !== j.kind);
    render();
  }
  poll();
}

function say(text) {
  note.textContent = text;
  clearTimeout(msgTimer);
  msgTimer = setTimeout(() => { note.textContent = ""; }, 6000);
}

function set(body) {
  jobs = (body && Array.isArray(body.jobs) ? body.jobs : []);
  render();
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
