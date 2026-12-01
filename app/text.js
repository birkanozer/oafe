// Page text. One file per language in app/lang/ (a default export {key: text}); this file only lists them and loads
// the chosen one. English is always loaded and fills any key a language lacks. {0}, {1} are filled by t().
// Adding a language: docs/adding-a-language.md (copy lang/en.js, translate, add one line to LANGS).
import en from "./lang/en.js";

// code -> its own name, as the language menu shows it. The code is the file name (lang/<code>.js) and the
// navigator.language prefix it answers to.
export const LANGS = { en: "English", tr: "Türkçe", fr: "Français", de: "Deutsch", es: "Español" };

export const TEXT = { en };
const known = (l) => typeof l === "string" && Object.prototype.hasOwnProperty.call(LANGS, l);

function pick() {
  try {
    const s = localStorage.getItem("oae-lang");
    if (known(s)) return s;
  } catch (e) { /* storage blocked: the browser language */ }
  for (const l of navigator.languages || [navigator.language || "en"]) {
    const c = String(l).slice(0, 2).toLowerCase();
    if (known(c)) return c;
  }
  return "en";
}

let lang = "en";
// Loads lang/<l>.js once (not for en); false when it fails to load (the page stays in its language).
async function load(l) {
  if (TEXT[l]) return true;
  try {
    TEXT[l] = (await import("./lang/" + l + ".js")).default;
    return true;
  } catch (e) {
    return false;
  }
}

export const getLang = () => lang;
// The first render waits for this: the chosen language, or English if its file does not load.
export const ready = (async () => { const l = pick(); if (await load(l)) lang = l; })();
export async function setLang(l) {
  if (!known(l) || !(await load(l))) return false;
  lang = l;
  try { localStorage.setItem("oae-lang", l); } catch (e) { /* not persisted */ }
  return true;
}
export function t(key, ...args) {
  const v = TEXT[lang][key] ?? en[key] ?? key;
  return typeof v === "string" ? v.replace(/\{(\d)\}/g, (m, i) => args[i]) : v;
}
// unknown code: the raw string or HTTP status
export const errText = (code) => (TEXT[lang].errors || {})[code] || en.errors[code] || String(code ?? "?");
