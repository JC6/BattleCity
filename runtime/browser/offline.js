// Only the launcher and its artwork need HTTP fallback. The page verifies
// and reads the engine and cartridge by digest directly from Cache Storage.
const root = new URL(self.registration.scope);
const cacheName = "battlecity-" + root.pathname;
const index = new URL("index.html", root);

self.addEventListener("fetch", event => {
  const url = new URL(event.request.url);
  if (event.request.method !== "GET" || url.origin !== root.origin) return;
  const page = event.request.mode === "navigate" &&
    (url.pathname === root.pathname || url.pathname === index.pathname);
  if (!page && (event.request.destination !== "image" || !url.pathname.startsWith(root.pathname))) return;
  event.respondWith((async () => {
    const saved = await caches.match(page ? index : event.request, {cacheName}).catch(() => null);
    if (!saved) return fetch(event.request);
    if (!page || !navigator.onLine) return saved;
    try {
      const response = await fetch(event.request, {signal: AbortSignal.timeout(2500)});
      return response.ok ? response : saved;
    } catch { return saved; }
  })());
});
