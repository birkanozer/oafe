// Service worker of the Pages site: network first, the cached copy when offline. The location hop (loc.html) and its
// text (text.js, lang/) are cached at install; the calculator and explainer files when first fetched (ngc.json is
// large: never on loc.html's account).
const CACHE = "oae-loc-2";
const HOP = ["loc.html", "text.js", "lang/en.js", "lang/tr.js", "lang/de.js", "lang/fr.js", "lang/es.js"];
const FILES = [...HOP, "calc.html", "calc.js", "explain.html", "explain.js", "reach.js", "rig.js", "pages.css", "ngc.json"];
self.addEventListener("install", (e) => {
  e.waitUntil(caches.open(CACHE).then((c) => c.addAll(HOP)).then(() => self.skipWaiting()));
});
self.addEventListener("activate", (e) => {
  e.waitUntil(caches.keys().then((ks) => Promise.all(ks.filter((k) => k !== CACHE).map((k) => caches.delete(k)))));
});
self.addEventListener("fetch", (e) => {
  const url = new URL(e.request.url);
  const base = new URL(self.registration.scope).pathname;
  const name = url.pathname.startsWith(base) ? url.pathname.slice(base.length) : "";
  if (e.request.method !== "GET" || url.origin !== location.origin || !FILES.includes(name)) return;
  e.respondWith(
    fetch(e.request)
      .then((r) => {
        if (r.ok) {
          const copy = r.clone(); // before the page reads the body
          caches.open(CACHE).then((c) => c.put(name, copy));
        }
        return r;
      })
      .catch(() => caches.match(name)),
  );
});
