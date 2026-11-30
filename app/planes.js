// Planes (experimental), a section of the Point page: the bridge fetches free ADS-B data through its own internet (a
// joined hotspot), works out where each plane is in the sky and tracks one with its own GoTos (net/Planes on the
// bridge). The page only lists, asks and shows; the track keeps going on the bridge if this phone sleeps and ends on
// its own (stale data, low, too fast, a mount limit, 3 minutes, any STOP).
import { t } from "./text.js";
import { $, S, L, on, el, fillGrid, fmtDeg, ask, fetchApi, postJson, stopMark, stopped } from "./ui.js";

const POLL_MS = 2000;
let open = false, data = null, err = "", pick = null, timer = 0, busy = false;

const minAlt = () => {
  const r = S.rows.find((x) => x.key === "minalt");
  return r ? r.value : 0;
};
// The site at full precision when Setup stored it (the mount keeps whole arc-minutes: ~1 km, degrees off for a plane),
// as long as it still matches the mount's; the GPS altitude, else 0.
function site() {
  if (!S.site) return null;
  let p = null, h = 0;
  try {
    p = JSON.parse(localStorage.getItem("oae-site") || "null");
    h = parseFloat(localStorage.getItem("oae-alt")) || 0;
  } catch (e) { /* not kept */ }
  const near = p && Math.abs(p.lat - S.site.lat) < 0.02 && Math.abs(p.lon - S.site.lonEast) < 0.02;
  return { lat: near ? p.lat : S.site.lat, lon: near ? p.lon : S.site.lonEast, h: Math.round(Math.max(-500, Math.min(9000, h))) };
}
const tracking = () => !!(data && data.track && data.track.state === "running");
const label = (p) => p.flight || p.hex.toUpperCase();

async function poll() {
  if (!open || busy || S.page !== "point" || document.hidden) return;
  const s = site();
  if (!s) return void ((err = "plNoSite"), render());
  busy = true;
  try {
    const r = await fetchApi("/api/planes?lat=" + s.lat.toFixed(5) + "&lon=" + s.lon.toFixed(5) + "&r=" + $("plRadius").value +
      "&h=" + s.h, { cache: "no-store" });
    const j = await r.json().catch(() => null);
    data = j && j.track ? j : data;
    err = !j ? "noBridge" : j.ok ? (j.error ? "plE_" + j.error : "") : "plE_" + j.error;
  } catch (e) {
    err = "noBridge";
  } finally {
    busy = false;
  }
  render();
}

function render() {
  $("plShow").textContent = t(open ? "plHide" : "plShow");
  $("plList").hidden = !open;
  const tr = data && data.track;
  const msg = [];
  if (open && err) msg.push(t(err));
  if (tr && tr.state === "running") msg.push(t("plTracking", tr.hex.toUpperCase(), fmtDeg(tr.el), fmtDeg(tr.az)));
  else if (tr && tr.state === "ended") msg.push(t("plEnded", t("plW_" + tr.end) + (tr.msg ? " (" + tr.msg + ")" : "")));
  $("plMsg").textContent = msg.join(" ");
  const list = open && data && data.planes ? data.planes : [];
  if (open) $("plList").replaceChildren(...(list.length ? list.map((p) => el("li", { onclick: () => select(p.hex) },
    el("span", { class: "name" }, label(p)),
    el("span", { class: "meta" }, t("alt") + " " + fmtDeg(p.el) + " · " + t("az") + " " + fmtDeg(p.az, 0) + " · " +
      p.dist.toFixed(0) + " km · " + p.alt + " m"))) : data && data.planes ? [el("li", null, t("plNone"))] : []));
  renderCard(list);
}

function renderCard(list) {
  const p = pick && list.find((x) => x.hex === pick);
  const on = tracking() && data.track.hex === pick;
  $("plCard").hidden = !pick || (!p && !on);
  if ($("plCard").hidden) return;
  $("plName").textContent = p ? label(p) + (p.flight ? " · " + p.hex.toUpperCase() : "") : pick.toUpperCase();
  if (p) fillGrid($("plInfo"), [[t("alt"), fmtDeg(p.el)], [t("az"), fmtDeg(p.az)], [t("plDist"), p.dist.toFixed(1) + " km"],
    [t("plAlt"), p.alt + " m"], [t("plSpeed"), p.gs == null ? "-" : p.gs + " km/h"],
    [t("plHeading"), p.track == null ? "-" : p.track + "°"], [t("plSeen"), p.seen.toFixed(1) + " s"]]);
  const w = [t("plExp")];
  if (p && p.el < minAlt()) w.push(t("wLow", minAlt()));
  if (!L.clock()) w.push(t("bClock"));
  else if (!L.noFault()) w.push(t("stFault"));
  $("plWarn").textContent = w.join(" ");
  $("plTrack").textContent = t(on ? "plStopTrack" : "plTrack");
  $("plTrack").disabled = !on && (!p || p.gs == null || !L.goto() || L.moving() || p.el < minAlt());
}

function select(hex) {
  pick = hex;
  render();
}

const stopTrack = () => postJson("/api/planes/track", { stop: true });

$("plTrack").onclick = async () => {
  if (tracking() && data.track.hex === pick) {
    await stopTrack();
    return poll();
  }
  const s = site();
  if (!s || !pick) return;
  const m = stopMark(); // a STOP while asking (it closes the box) starts no track
  if (!(await ask(t("plAsk", pick.toUpperCase()), t("plTrack"))) || stopped(m)) return;
  const r = await postJson("/api/planes/track", { hex: pick, lat: +s.lat.toFixed(6), lon: +s.lon.toFixed(6), h: s.h,
    utc: String(Date.now()), minAlt: minAlt() });
  if (r.status !== 202) $("plMsg").textContent = t("plE_" + (r.j.error || "network"));
  poll();
};
$("plClose").onclick = () => select(null);
$("plShow").onclick = () => {
  open = !open;
  clearInterval(timer);
  if (open) {
    timer = setInterval(poll, POLL_MS);
    poll();
  } else pick = null;
  render();
};
$("plRadius").onchange = poll;

// Leaving the view ends a track (another page of the app, or the tab closed); a locked screen does not (the bridge
// goes on, and ends it on its own).
on("page", (p) => {
  if (p !== "point" && tracking()) {
    stopTrack();
    data.track.state = "ended";
    data.track.end = "user";
  }
  if (p === "point") poll();
});
addEventListener("pagehide", () => {
  if (tracking()) fetch("/api/planes/track", { method: "POST", keepalive: true, headers: { "Content-Type": "application/json" },
    body: '{"stop":true}' }).catch(() => {});
});
// The pinned STOP reaches the bridge's arbiter and ends the track there; this also covers a WebSocket that is down.
on("stop", () => { if (tracking()) stopTrack(); });
on("lang", () => { if (S.page === "point") render(); });
on("xu", () => { if (S.page === "point" && pick) renderCard(open && data && data.planes ? data.planes : []); });
render();
