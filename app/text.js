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
// Loads lang/<l>.js once (not for en); false when it fails to load (the page stays in its language). A failed import
// is remembered by the browser for the whole page (module map), so each retry asks for a new URL (?r=n; the Link
// ignores the query). Each try is given LOAD_MS: a request the Link never answers (all its connections busy) would
// otherwise hang the switch with no error.
const RETRY_MS = [700, 2000];
const LOAD_MS = 4000; // a language file is a few KB; worst case 3 tries + backoff is about 15 s
const tries = {};
async function load(l) {
  if (TEXT[l]) return true;
  for (let i = 0; i <= RETRY_MS.length; i++) {
    if (i) await new Promise((r) => setTimeout(r, RETRY_MS[i - 1]));
    const n = (tries[l] = (tries[l] || 0) + 1);
    const q = n > 1 ? "?r=" + (n - 1) : "";
    let timer;
    try {
      const late = new Promise((r, no) => { timer = setTimeout(() => no(new Error("timeout")), LOAD_MS); });
      TEXT[l] = (await Promise.race([import("./lang/" + l + ".js" + q), late])).default;
      return true;
    } catch (e) {
      /* the next try, with a new URL */
    } finally {
      clearTimeout(timer);
    }
  }
  return false;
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
// "1 frame" / "12 frames" (a single shot is a session of one frame).
export const framesText = (n) => t(n === 1 ? "imFrame1" : "imFrames", n);
export const errText = (code) => (TEXT[lang].errors || {})[code] || en.errors[code] || String(code ?? "?");
