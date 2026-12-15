// Serve the last complete release immediately. The running page checks for updates.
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
    const key = page ? index.href + "?offline" : event.request;
    const saved = await caches.match(key, {cacheName}).catch(() => null);
    return saved || fetch(event.request);
  })());
});
