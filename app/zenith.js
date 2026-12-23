// Camera page: the Measure sky card (m27, plans/m27-sky-zenith/design.md). Iris does the run (POST/GET /api/sky/zenith):
// the mount goes near the zenith, one frame, m18's sky measurement, back to the tracked target (then Centre) or home. This
// page starts it with a lease, renews the lease by reading the status once a second (?run=, as the alignment's jobs do),
// shows the progress and the result in m18's words (images.js skyText). Any STOP ends the run on Iris too; a hidden
// page stops reading, so the lease lapses and the mount stops where it is.
import { t, errText } from "./text.js";
import { $, S, L, on, notify, getJson, postJson, stopMark, stopped, lingering } from "./ui.js";
import { watching } from "./prime.js";
import { stopLoop, holdLoop, utcNow, sesBusy } from "./cam.js";
import { skyOfFields, skyText } from "./images.js";

const STEPS = { goto: "zeGoto", expose: "zeExpose", measure: "zeMeasure", return: "zeReturn" };
const WHY = { control: "zeNoControl", nolink: "noReply", session: "zeNoSession", busy: "zeNoBusy", parked: "zeNoParked", noclock: "zeNoClock",
  nosite: "zeNoSite", nohome: "zeNoHome", nocat: "zeNoCat", limit: "zeNoLimit" };
const why = (e) => (WHY[e] ? t(WHY[e]) : errText(e));
const running = (s) => !!s && s.state in STEPS;

let st = null, cat = null; // GET /api/sky/zenith, GET /api/catalog
let mine = false, run = 0, sawRun = false, startAt = 0, going = false, polling = false, ticks = 0, mark = 0, msg = ""; // msg: the last result

// The first reason the button stays off, as an error code ("" none): this phone's own view of what Iris refuses.
function refusal() {
  const xu = S.xu, lock = (xu && xu.lock) || "";
  if (watching()) return "control";
  if (!xu) return "nolink";
  if (sesBusy()) return "session";
  if ((S.af && S.af.state === "running") || L.moving() || running(st)) return "busy";
  if (xu.state === 6) return "parked";
  if (!(L.clock() && lock !== "c")) return "noclock";
  if (!(S.site && (xu.siteSet != null ? xu.siteSet : lock !== "s"))) return "nosite";
  if (!(L.home() && lock !== "h")) return "nohome";
  if (cat && !cat.present) return "nocat";
  return "";
}
function render() {
  S.zenithRun = mine; // the docked bar offers STOP while this phone's run goes (app.js)
  const on_ = running(st), r = on_ ? "" : refusal();
  $("zeStart").disabled = going || on_ || !!r;
  $("zeWhy").textContent = r ? why(r) : "";
  $("zeBar").hidden = !on_;
  if (on_) $("zeBar").value = Object.keys(STEPS).indexOf(st.state) + 1;
  $("zeMsg").setAttribute("aria-live", on_ ? "polite" : "off"); // the result stays here to read; its alert box has announced it
  $("zeMsg").textContent = on_ ? t(STEPS[st.state]) + (mine ? "" : " " + t("zeOther")) : msg;
}

// The run ended on Iris (done, failed, or idle again after a STOP): the result of this phone's own run.
function finish(s) {
  mine = false;
  holdLoop(0);
  const v = s.sky ? skyOfFields(s.sky) : null; // measured, then a failed return: the value stays beside the failure
  const res = !v ? "" : Number.isFinite(v.sqm) ? t("zeResult", skyText(v)) : skyText(v);
  msg = res;
  const failed = s.state === "failed";
  notify("zeTitle", [res, failed ? t("fail", why(s.err)) : ""].filter(Boolean).join(" · "), !failed && Number.isFinite(v && v.sqm));
}
async function tick() {
  if (document.hidden || polling || (!mine && !running(st) && S.page !== "camera")) return;
  if (!mine && ++ticks % 3) return; // a watching phone looks every 3 s
  polling = true;
  const s = await getJson("/api/sky/zenith" + (mine && run ? "?run=" + run : ""));
  polling = false;
  if (!s) return;
  st = s;
  if (mine) {
    if (running(s)) {
      sawRun = true;
      holdLoop(15000); // the Frame loop stays off while the run holds the camera
    } else if (sawRun || Date.now() - startAt > 8000) finish(s); // not yet seen running: Iris may be a moment late
  }
  render();
}

async function start() {
  if (lingering() || refusal()) return; // just after a STOP a second tap starts nothing
  mark = stopMark();
  going = true;
  msg = "";
  notify("zeTitle", "");
  render();
  try {
    await stopLoop(); // the Frame loop holds the camera
    if (stopped(mark)) return void notify("zeTitle", t("zeStopped"), true);
    const r = await postJson("/api/sky/zenith", { lease: true, time: utcNow() });
    if (!(r.status >= 200 && r.status < 300 && r.j.ok !== false)) {
      holdLoop(0);
      return void notify("zeTitle", t("fail", why(r.j.err ?? r.j.error ?? r.status)));
    }
    run = r.j.run || 0;
    mine = true;
    sawRun = false;
    startAt = Date.now();
    st = { state: "goto" };
    if (stopped(mark)) postJson("/api/stop", { stop: true }); // a STOP that landed while the POST was on its way
  } finally {
    going = false;
    render();
  }
}

$("zeStart").onclick = start;
on("stop", () => {
  if (!mine) return;
  mine = false;
  notify("zeTitle", t("zeStopped"), true);
  holdLoop(0);
  setTimeout(tick, 1500); // Iris's own end of the run
  render();
});
on("page", async (p) => {
  if (p !== "camera") return;
  cat = (await getJson("/api/catalog")) || cat;
  tick();
});
on("show", tick);
on("xu", () => { if (S.page === "camera") render(); });
on("ses", () => { if (S.page === "camera") render(); });
on("lang", render);
setInterval(tick, 1000);
