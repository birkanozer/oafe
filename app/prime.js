// One controlling phone (firmware/iris/src/core/Prime.hpp, plans/m12-prime-phone/design.md): the first phone to connect
// controls the mount, the others watch (read, STOP, ask to take control). GET /api/prime gives this phone's own role
// (by its id, pid.js); the prm push says when anything changed (n) and carries the take countdown and the last
// Stellarium move. An Iris before this rule answers 404: the page acts as the controlling phone.
import { t, errText } from "./text.js";
import { $, on, emit, ask, closeAsk, notify, fetchApi, postJson } from "./ui.js";
import { onLink } from "./lx.js";
import { pushed } from "./push.js";

// A watcher until Iris answers (no clock set or other command goes out as one); an Iris before this rule (404): prime.
const P = { role: "watch", has: false, live: false, take: 0, mine: false, stel: null };
let n = -1; // the push's change counter last seen
let withdrawing = false; // our own Cancel of a take: its end is not a refusal
let asking = false; // the prime's prompt is open
let seenStel = 0; // the Stellarium notice dismissed (its n)
let known = false; // Iris has told this phone its role (a push alone never opens the prompt)
let dismissed = false; // the prime closed the prompt (Cancel): not asked again until this request ends

export const watching = () => P.role === "watch";
// Why a mount command got "0": Iris answers a watching phone's itself, Motus never saw it.
export const refusedText = (key = "refused") => (watching() ? t("fail", errText("notprime")) : t(key));

function apply(j) {
  const wasMine = P.mine;
  Object.assign(P, j);
  if (wasMine && !P.mine && !withdrawing) notify("prTake", P.role === "watch" ? t("prRefused") : "");
  const want = known && P.role === "prime" && P.take > 0;
  if (!want) dismissed = false;
  if (want && !asking && !dismissed) prompt();
  else if (asking && !want) closeAsk(); // answered elsewhere, or the window ended
  else if (asking) $("askText").textContent = t("prAsk", P.take); // the countdown
  emit("prime");
}

async function refresh() {
  let j = null;
  try {
    const r = await fetchApi("/api/prime", { cache: "no-store" });
    j = r.status === 404 ? { role: "prime" } : r.ok ? await r.json() : null; // 404: an Iris before this rule
  } catch (e) {
    return; // no reply: keep the last
  }
  if (!j || !j.role) return;
  known = true;
  apply(j);
}

// The controlling phone is asked; no answer hands control over when Iris's window ends.
async function prompt() {
  asking = true;
  const v = await ask(t("prAsk", P.take), t("prKeep"), t("prGive"));
  asking = false;
  if (v === true) await postJson("/api/prime", { keep: true });
  else if (v === "alt") await postJson("/api/prime", { give: true });
  else if (P.take > 0) dismissed = true; // Cancel: the window runs on, the prompt stays closed
  refresh();
}

async function act(body) {
  withdrawing = !!body.cancel;
  notify("prTake", "");
  const r = await postJson("/api/prime", body);
  if (!(r.status >= 200 && r.status < 300)) notify("prTake", r.status === 409 && r.j.error === "busy" ? t("prBusy") : t("fail", errText(r.j.error ?? (r.status || "network"))));
  await refresh();
  withdrawing = false;
}

// The banner lines app.js shows: [text, button, action].
export function primeBanner() {
  if (!known) return [];
  if (P.role === "watch") {
    if (P.mine) return [[t("prWait", P.take), t("cancel"), () => act({ cancel: true })]];
    return [[t(P.live ? "prWatch" : "prWatchAway"), t("prTake"), () => act({ take: true })]];
  }
  const s = P.stel;
  if (!s || s.n === seenStel) return [];
  const sync = s.k === "sync"; // a Sync is done: nothing to stop
  return [[t("prStel", t("prK_" + s.k)), sync ? t("ok") : t("stop"), () => {
    seenStel = s.n;
    if (!sync) emit("halt");
    emit("prime");
  }]];
}

on("push:prm", (b) => {
  if (b.n !== n) {
    n = b.n;
    refresh(); // the role may have changed: only the GET knows this phone's
  }
  apply({ has: b.has, live: b.live, take: b.take, stel: b.stel });
});
onLink((up) => up && refresh());
// Without pushes (an Iris before them, no socket) and while this phone waits for an answer (the GET renews its request).
setInterval(() => {
  if (!document.hidden && (P.mine || !pushed("prm"))) refresh();
}, 2000);
refresh();
