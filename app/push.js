// Status pushes from Iris over the page's one WebSocket (firmware/iris/src/core/Push.hpp, net/Ws.cpp): the page
// names the topics it shows ("{push info,cam}", sent again whenever that changes and on every new socket; nothing
// while the page is hidden) and Iris sends each one's GET body (/api/info, /api/cam, ...) at once, whenever it
// changes and at least every 10 s, so the page holds no HTTP polls. Until a topic's first push on the current socket
// (an Iris without pushes, the mock), and again when it has been silent for SILENT_MS, its module polls HTTP as before:
// pushed(topic) says which. Update progress stays on HTTP.
import { onLink, onPush, sendRaw } from "./lx.js";
import { emit, onPost, fetchApi } from "./ui.js";

const SILENT_MS = 25000; // Iris repeats every topic at least every 10 s
const MNT_SILENT_MS = 5000; // mnt comes every second: the page's own mount polls return soon after it stops
const HOLD_MS = 1500; // after the page's own POST to a topic's route
// The topics each POST route changes (a push built before the POST must not overwrite the fresher state).
const ROUTES = {
  "/api/cam": ["cam"], "/api/cam/session": ["ses"], "/api/cam/darks": ["ses"], "/api/cam/stack": ["ses"],
  "/api/cam/solve": ["solve"], "/api/mount/check": ["mchk"], "/api/guide": ["guide"], "/api/focus": ["focus", "af"], "/api/focus/auto": ["af", "focus"],
  "/api/sd/format": ["sd"], "/api/wifi": ["nets", "info"],
  "/api/jobs/cancel": ["jobs"], "/api/prime": ["prm"], "/api/update": ["jobs"], "/api/motus/update": ["jobs"],
};
// info: every page (banners, the page fingerprint); mnt: the mount state from Iris's own polls (app.js, the STOP bar);
// jobs: the activity banner above STOP (jobs.js)
// prm: the one-controlling-phone state (prime.js), every page
const want = new Set(["info", "mnt", "jobs", "prm"]);
const at = {}; // topic -> Date.now() of its last push on the current socket
const hold = {}; // topic -> pushes ignored until then (Infinity while its POST is under way)
const missed = {}; // topic -> a push was dropped by its hold: the route is read once when the hold ends
const GET = { info: "/api/info", nets: "/api/wifi", cam: "/api/cam", ses: "/api/cam/session", guide: "/api/guide",
  solve: "/api/cam/solve", focus: "/api/focus", af: "/api/focus/auto", sd: "/api/sd", cat: "/api/catalog", mnt: "/api/mount", jobs: "/api/jobs", prm: "/api/prime",
  mchk: "/api/mount/check" };
let sent = null, queued = false;

// True when the topic's body comes by push now: its module's own polls stand down.
export const pushed = (topic) => want.has(topic) && Date.now() - (at[topic] || -Infinity) < (topic === "mnt" ? MNT_SILENT_MS : SILENT_MS);

// A module shows the topic (its page or sub-page is open), or no longer does.
export function wantPush(topic, yes) {
  if (yes === want.has(topic)) return;
  if (yes) want.add(topic);
  else {
    want.delete(topic);
    delete at[topic]; // stale by the time it is wanted again
  }
  if (!queued) {
    queued = true;
    queueMicrotask(sync); // one subscription for all the modules a page change touches
  }
}

function sync() {
  queued = false;
  const list = document.hidden ? "" : [...want].sort().join(",");
  if (list !== sent && sendRaw("{push " + list + "}")) sent = list;
}

onLink((up) => {
  sent = null;
  for (const k of Object.keys(at)) delete at[k];
  if (up) sync();
});
// Iris counts a dropped frame as sent, so the state it carried (a short focus step ending, a run failing) would
// otherwise wait up to 10 s for the keep-alive: once the hold ends, a topic that lost a frame reads its GET route once
// and hands the body on as a push (the 503 "off" bodies included, as pushed).
async function catchUp(topic) {
  if (!missed[topic] || Date.now() < (hold[topic] || 0) || !want.has(topic)) return;
  missed[topic] = false;
  try {
    const r = await fetchApi(GET[topic], { cache: "no-store" });
    const body = await r.json();
    if (want.has(topic) && Date.now() >= (hold[topic] || 0)) emit("push:" + topic, body);
  } catch (e) {
    /* the next push or the module's own poll */
  }
}
onPost((url, done) => {
  for (const topic of ROUTES[url.split("?")[0]] || []) {
    hold[topic] = done ? Date.now() + HOLD_MS : Infinity;
    if (done) setTimeout(() => catchUp(topic), HOLD_MS + 50);
  }
});
// Each push: "push:<topic>" with the body, exactly what the GET route would have answered. One dropped by a hold does
// not count as fresh (pushed() stays as it was), and catchUp() reads the route when the hold ends.
onPush((topic, body) => {
  if (!want.has(topic)) return;
  if (Date.now() < (hold[topic] || 0)) {
    missed[topic] = true;
    return;
  }
  at[topic] = Date.now();
  missed[topic] = false;
  emit("push:" + topic, body);
});
document.addEventListener("visibilitychange", sync);
