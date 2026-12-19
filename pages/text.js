// Text of the Pages (calculator, explainer, compare, location hop): one file per language in pages/lang/ (a default export {key: text}, the
// app's pattern: pages/lang/en.js is the reference, tools/check_app_text.py checks the others). The language: ?lang=
// else the last one picked here, else the browser's; English fills missing keys.
import en from "./lang/en.js";

export const LANGS = { en: "English", tr: "Türkçe", fr: "Français", de: "Deutsch", es: "Español" };
const KEY = "oafe-pages-lang";
const known = (l) => typeof l === "string" && Object.prototype.hasOwnProperty.call(LANGS, l);
let T = en;
export let lang = "en";

export function t(key, ...args) {
  const v = T[key] ?? en[key] ?? key;
  return typeof v === "string" ? v.replace(/\{(\d)\}/g, (m, i) => args[i]) : v;
}

async function use(l) {
  try {
    T = l === "en" ? en : (await import("./lang/" + l + ".js")).default;
    lang = l;
  } catch (e) { T = en; lang = "en"; } // offline and never cached: English
  document.documentElement.lang = lang;
  document.querySelectorAll("[data-t]").forEach((el) => { el.textContent = t(el.dataset.t); });
  document.querySelectorAll("[data-ph]").forEach((el) => { el.placeholder = t(el.dataset.ph); });
  document.title = t(document.body.dataset.title);
}

// Loads the language, fills the page's data-t / data-ph elements and the language menu (#lang, if the page has one);
// onChange runs after each switch (the page redraws its own text).
export async function init(onChange) {
  const q = new URLSearchParams(location.search).get("lang");
  let l = known(q) ? q : null;
  try { l = l || (known(localStorage.getItem(KEY)) ? localStorage.getItem(KEY) : null); } catch (e) { /* blocked */ }
  for (const n of navigator.languages || [navigator.language || "en"]) if (!l && known(String(n).slice(0, 2).toLowerCase())) l = String(n).slice(0, 2).toLowerCase();
  await use(l || "en");
  const sel = document.getElementById("lang");
  if (!sel) return;
  for (const [c, name] of Object.entries(LANGS)) sel.add(new Option(name, c, false, c === lang));
  sel.onchange = async () => {
    try { localStorage.setItem(KEY, sel.value); } catch (e) { /* not kept */ }
    await use(sel.value);
    if (onChange) onChange();
  };
}
