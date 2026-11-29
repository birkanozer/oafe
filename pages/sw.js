// Service worker for the location hop: network first, the cached copy when offline. Caches loc.html only.
const CACHE = "oae-loc-1";
self.addEventListener("install", (e) => {
  e.waitUntil(caches.open(CACHE).then((c) => c.add("loc.html")).then(() => self.skipWaiting()));
});
self.addEventListener("activate", (e) => {
  e.waitUntil(caches.keys().then((ks) => Promise.all(ks.filter((k) => k !== CACHE).map((k) => caches.delete(k)))));
});
self.addEventListener("fetch", (e) => {
  const url = new URL(e.request.url);
  if (e.request.method !== "GET" || url.origin !== location.origin || !url.pathname.endsWith("/loc.html")) return;
  e.respondWith(
    fetch(e.request)
      .then((r) => {
        if (r.ok) {
          const copy = r.clone(); // before the page reads the body
          caches.open(CACHE).then((c) => c.put("loc.html", copy));
        }
        return r;
      })
      .catch(() => caches.match("loc.html")),
  );
});
