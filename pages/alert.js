// Alert boxes that drop from the top (calculator and compare page): the outcome of the user's own tap. A failure stays
// until its close button or clearAlert (the action tried again); a success leaves after 5 s in view. At most 3 failures
// and 1 success: the oldest of a kind makes room, so neither pushes the other out.
import { t } from "./text.js";

const MAX = 3, OK_MS = 5000;
let host = null;
const boxes = () => [...(host?.children ?? [])];

// Is this text up already: the line under a form then does not say it again.
export const alertSays = (source, text) => boxes().some((b) => b.dataset.src === source && b.dataset.text === text);

// A modal dialog paints over the page and makes it inert: the boxes move into the open one, and back when it closes.
// Call it after showModal(), so that a box already up stays in view.
export function placeAlerts() {
  if (!host) return;
  const into = [...document.querySelectorAll("dialog[open]")].pop() ?? document.body;
  if (into !== document.body) into.addEventListener("close", placeAlerts); // the same function: added only once
  if (host.parentNode !== into) into.append(host);
}

// s seconds in view: a second that ends with the page hidden does not count
const leave = (box, s = OK_MS / 1000) => setTimeout(() => {
  const left = document.hidden ? s : s - 1;
  if (left) leave(box, left); else box.remove();
}, 1000);

export function clearAlert(source) {
  boxes().forEach((b) => { if (b.dataset.src === source) b.remove(); });
}

// A source replaces its own box. add: one more line in it instead (one "open" can fail for several files).
export function alertBox(source, text, { ok = false, add = false } = {}) {
  host ||= Object.assign(document.createElement("div"), { className: "alerts" });
  placeAlerts();
  let box = add && boxes().find((b) => b.dataset.src === source);
  if (!box) {
    clearAlert(source);
    box = Object.assign(document.createElement("div"), { className: ok ? "alert ok" : "alert" });
    box.dataset.src = source;
    const lines = document.createElement("div");
    box.append(Object.assign(document.createElement("b"), { textContent: ok ? "✓" : "!", ariaHidden: "true" }), lines);
    if (!ok) {
      box.append(Object.assign(document.createElement("button"),
        { type: "button", textContent: "×", ariaLabel: t("cmpShClose"), onclick: () => box.remove() }));
    }
    host.prepend(box); // the newest first: in view when the three do not fit
    boxes().filter((b) => b.className === box.className).slice(ok ? 1 : MAX).forEach((b) => b.remove());
    if (ok) leave(box);
  }
  box.dataset.text = text;
  const p = document.createElement("p");
  p.setAttribute("role", ok ? "status" : "alert"); // on the line, so the close button is not read out with it
  box.children[1].append(p);
  setTimeout(() => { p.textContent = text; }); // a live region speaks what arrives after it is on the page
}
