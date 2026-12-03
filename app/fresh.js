// Page freshness after a Link update. index.html is revalidated on every open (no-cache + ETag: a 304 of a few bytes)
// and holds the script and the style inline (the language files have content-hashed names), so a normal open already
// gets the Link's page.
// This is the second guard, for a shell the browser kept anyway (the back/forward cache, or an earlier build of the
// v0.17.0 beta work, which cached index.html 7 days): the build writes its page fingerprint over PAGE below (firmware/link/tools/app_bundle.py) and
// GET /api/info reports the Link's as "page"; when they differ the shell files are fetched again (cache: "reload"
// overwrites the browser's copies, one at a time, each retried) and the page reloads once. If the shell cannot be
// fetched, index.html's load message (window.oafeLoad) offers a Reload instead of reloading blindly. If the old shell's
// script is gone from the cache too, the Link answers its name with a stub doing the same (net/Http.cpp). A
// sessionStorage mark (shared with the stub), set only once the shell was fetched, stops a reload loop; served from
// app/ as plain modules (local tests) PAGE stays the token and nothing happens.
import { S, on } from "./ui.js";

export const PAGE = "@PAGE_FINGERPRINT@";
const MARK = "oae-page-reload";
// The URL this tab will reload: "/" and "/index.html" are the same file on the Link (the whole page, ~94 KB), so only
// that one is fetched again. manifest.json and the icon are refreshed if they come.
const shell = () => (location.pathname === "/index.html" ? "/index.html" : "/");
const EXTRA = ["/manifest.json", "/icon-180.png"];
const RETRY_MS = [700, 2000];
const FETCH_MS = 6000; // a request the Link never answers (all connections busy) counts as failed

// "none": nothing to do (no fingerprint on either side, or already tried for this one); "fresh": they match;
// "reload": refresh the shell. tried: the fingerprint a reload was already attempted for in this tab, or null.
export function staleAction(page, link, tried) {
  if (typeof page !== "string" || page.startsWith("@") || typeof link !== "string" || !link) return "none";
  if (page === link) return "fresh";
  return tried === link ? "none" : "reload";
}

// One fetch past the browser cache; true on a 2xx answer within FETCH_MS.
async function refetch(url, tries) {
  for (let i = 0; i < tries; i++) {
    if (i) await new Promise((r) => setTimeout(r, RETRY_MS[i - 1]));
    const ac = new AbortController();
    const timer = setTimeout(() => ac.abort(), FETCH_MS);
    try {
      if ((await fetch(url, { cache: "reload", signal: ac.signal })).ok) return true;
    } catch (e) {
      /* the next try */
    } finally {
      clearTimeout(timer);
    }
  }
  return false;
}

let busy = false; // "info" comes again while the fetches run
async function check() {
  if (busy) return;
  const link = S.info && S.info.page;
  let tried = null;
  try {
    tried = sessionStorage.getItem(MARK);
  } catch (e) {
    return; // no sessionStorage: no loop guard, so never reload (this page runs, only older)
  }
  const act = staleAction(PAGE, link, tried);
  if (act === "fresh" && tried) sessionStorage.removeItem(MARK);
  if (act !== "reload") return;
  busy = true;
  const ok = await refetch(shell(), RETRY_MS.length + 1);
  for (const u of EXTRA) await refetch(u, 1);
  busy = false;
  if (!ok) {
    if (window.oafeLoad) window.oafeLoad.fail();
    return;
  }
  try {
    sessionStorage.setItem(MARK, link);
  } catch (e) {
    return;
  }
  location.reload();
}

on("info", check);
