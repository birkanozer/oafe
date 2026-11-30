// Help "?" buttons. Any element with data-help="<key in text.js>" gets a small ? button; tapping it opens one bottom sheet
// with that text in the current language (a phone has no hover). Labels, headings, status fields, buttons, markup in
// index.html and elements built later by the page modules all work the same: a MutationObserver mounts the button.
// A control inside a <label> puts its button in the label; headings, <dt>, <p>, <summary>, <li>, <span> hold it inside;
// buttons and block elements get it right after them. A key with no text in this language gets no button.
import { t } from "./text.js";
import { el, on } from "./ui.js";

const INSIDE = /^(H[1-6]|DT|DD|P|SPAN|B|LI|SUMMARY|LEGEND)$/;
const CONTROL = /^(INPUT|SELECT|TEXTAREA)$/;
const INLINE_AFTER = /^(BUTTON|A|INPUT|SELECT|TEXTAREA)$/;

let sheet, sheetText, sheetX, open = null; // the sheet, its paragraph and close button, the ? button it shows

function mount(e) {
  const key = e.dataset.help;
  const host = e.tagName === "LABEL" ? e : CONTROL.test(e.tagName) && e.closest("label") || e;
  let b = host._hq;
  if (!key || t(key) === key) {
    if (b) b.remove();
    return;
  }
  if (!b) {
    b = host._hq = el("button", { type: "button", class: "hq", "aria-haspopup": "dialog", "aria-expanded": "false" }, "?");
    b.onclick = (ev) => {
      ev.preventDefault(); // not the <summary> toggle or the label's control
      ev.stopPropagation();
      if (open === b) hide(true);
      else show(b);
    };
  }
  b.dataset.k = key;
  label(b);
  if (!b.isConnected) {
    if (host.tagName === "LABEL") {
      host.classList.add("hl");
      host.append(b);
    } else if (INSIDE.test(host.tagName)) host.append(b);
    else {
      if (!INLINE_AFTER.test(host.tagName)) b.classList.add("blk");
      host.after(b);
    }
  }
  b.hidden = host.hidden;
}

function label(b) {
  b.setAttribute("aria-label", t("help"));
  b.title = t(b.dataset.k);
}

function scan(root) {
  if (root.dataset && root.dataset.help !== undefined) mount(root);
  if (root.querySelectorAll) root.querySelectorAll("[data-help]").forEach(mount);
}

function show(b) {
  if (open) open.setAttribute("aria-expanded", "false");
  open = b;
  b.setAttribute("aria-expanded", "true");
  sheetText.textContent = t(b.dataset.k);
  sheetX.setAttribute("aria-label", t("close"));
  sheet.setAttribute("aria-label", t("help"));
  sheet.hidden = false;
  sheetX.focus({ preventScroll: true });
}

function hide(refocus) {
  if (!open) return;
  const b = open;
  open = null;
  b.setAttribute("aria-expanded", "false");
  sheet.hidden = true;
  if (refocus && b.isConnected) b.focus({ preventScroll: true });
}

function init() {
  sheetText = el("p", { id: "helpText" });
  sheetX = el("button", { type: "button", id: "helpX", onclick: () => hide(true) }, "✕");
  sheet = el("div", { id: "helpSheet", role: "dialog", hidden: true }, sheetText, sheetX);
  document.body.append(sheet);
  // Tap outside closes (the tap still goes through: STOP stays one tap away); another ? switches the text; Esc closes.
  document.addEventListener("pointerdown", (ev) => {
    if (open && !sheet.contains(ev.target) && !(ev.target.closest && ev.target.closest(".hq"))) hide(false);
  }, true);
  document.addEventListener("keydown", (ev) => { if (ev.key === "Escape") hide(true); });
  on("page", () => hide(false));
  on("lang", () => {
    for (const b of document.querySelectorAll(".hq")) label(b);
    if (open) {
      sheetText.textContent = t(open.dataset.k);
      sheetX.setAttribute("aria-label", t("close"));
      sheet.setAttribute("aria-label", t("help"));
    }
  });
  new MutationObserver((recs) => {
    for (const r of recs) {
      const e = r.target;
      if (r.type === "attributes") {
        if (r.attributeName === "hidden") { if (e._hq) e._hq.hidden = e.hidden; }
        else scan(e);
      } else {
        for (const n of r.addedNodes) if (n.nodeType === 1) scan(n);
        if (e.dataset && e.dataset.help !== undefined) mount(e); // its text was rewritten and the ? went with it
      }
    }
  }).observe(document.body, { subtree: true, childList: true, attributes: true, attributeFilter: ["hidden", "data-help"] });
  scan(document.body);
}
init();
