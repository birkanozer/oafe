// Service worker of the Pages site: network first, the cached copy when offline. The location hop (loc.html), its
// text (text.js, lang/) and the compare page's files are cached at install (so the compare page works offline after one
// visit); the calculator and explainer files when first fetched (ngc.json is large: never on loc.html's account).
const CACHE = "oae-loc-3";
const HOP = ["loc.html", "text.js", "lang/en.js", "lang/tr.js", "lang/de.js", "lang/fr.js", "lang/es.js"];
const COMPARE = ["compare.html", "compare.js", "compare.worker.js", "fits.js", "exif.js", "imgcore.js", "labels.js",
  "store.js", "bench.js", "measure.js", "record.js", "rig.js", "reach.js", "bench/index.json", "pages.css"];
const FILES = [...HOP, "calc.html", "calc.js", "explain.html", "explain.js", "reach.js", "rig.js", "pages.css", "ngc.json",
  "compare.html", "compare.js", "compare.worker.js", "fits.js", "exif.js", "imgcore.js", "labels.js", "store.js", "bench.js", "measure.js", "record.js", "bench/index.json"];
self.addEventListener("install", (e) => {
  // the hop must be cached; a missing compare file must not break the install
  e.waitUntil(caches.open(CACHE).then((c) => c.addAll(HOP).then(() => c.addAll(COMPARE).catch(() => {}))).then(() => self.skipWaiting()));
});
self.addEventListener("activate", (e) => {
  e.waitUntil(caches.keys().then((ks) => Promise.all(ks.filter((k) => k !== CACHE).map((k) => caches.delete(k))))
    .then(() => self.clients.claim())); // the first visit's page is controlled at once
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
