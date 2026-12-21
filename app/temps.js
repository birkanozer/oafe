// Settings › Camera: the Temperatures card (GET /api/temps: the chip and the camera sensor, the last 6 h by time, one-minute means, a power-off is a gap) and the
// link to today's CSV on the card (OAFE/LOGS, UTC days). Read while the tab is open, every 60 s, never while hidden.
import { t, getLang } from "./text.js";
import { $, S, on, el, getJson } from "./ui.js";
import { tempChart, f1 } from "./tempchart.js";

let sub = "", timer = 0, d = null;
const shown = () => S.page === "settings" && sub === "cam" && !document.hidden;
const swatch = (key) => `<svg width="24" height="8" aria-hidden="true"><line class="${key === "chip" ? "tc1" : "tc2"}" x1="1" x2="23" y1="4" y2="4"/></svg> `;

function render() {
  const c = d && tempChart(d, getLang(), t("tmpNow"));
  $("tmpChart").innerHTML = c ? c.svg : "";
  $("tmpChart").setAttribute("aria-label", t("tmpTitle"));
  $("tmpStats").replaceChildren(...(c ? c.stats : []).map((s) => {
    const p = el("p", { class: "tmpStat" }, s.now == null ? t("tmpStatOld", t(s.key === "chip" ? "tmpChip" : "tmpCam"), f1(s.min), f1(s.max)) : t("tmpStat", t(s.key === "chip" ? "tmpChip" : "tmpCam"), f1(s.now), f1(s.min), f1(s.max)));
    p.insertAdjacentHTML("afterbegin", swatch(s.key));
    return p;
  }));
  $("tmpMsg").textContent = !d ? t("noBridge") : !(d.now > 0) ? t("tmpNoClock") : c ? "" : t("tmpNone");
  // The Link's file of this UTC day (the date of its newest sample); TEMP_NODATE with no clock.
  const name = "TEMP_" + (d && d.now > 0 ? new Date((d.now - 1) * 1000).toISOString().slice(0, 10).replaceAll("-", "") : "NODATE") + ".csv";
  $("tmpLog").hidden = !d;
  $("tmpLog").href = "/api/cam/file?path=" + encodeURIComponent("OAFE/LOGS/" + name);
  $("tmpLog").setAttribute("download", name);
}
async function load() {
  d = (await getJson("/api/temps")) || d;
  render();
}
function follow() {
  clearInterval(timer);
  if (!shown()) return;
  load();
  timer = setInterval(() => { if (shown()) load(); }, 60000);
}
on("sub", (s) => { sub = s; follow(); });
on("page", (p) => { if (p !== "settings") clearInterval(timer); });
on("show", follow);
on("lang", () => { if (d) render(); });
