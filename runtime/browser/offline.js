// A new worker can activate only after every required file has been verified.
// Leave current tabs on their complete version until they close.
const root = new URL(self.registration.scope);
const prefix = "battlecity-" + root.pathname;
const version = prefix + "-@BUNDLE_HASH@";
const files = @RELEASE_FILES@;
const index = new URL("index.html", root);

self.addEventListener("install", event => event.waitUntil((async () => {
    const cache = await caches.open(version);
    for (const [name, digest] of Object.entries(files)) {
        const url = new URL(name, root);
        const response = await cache.match(url) || await fetch(url, {cache:"no-cache"});
        if (response.status !== 200) throw Error("Missing " + name);
        const hash = new Uint8Array(await crypto.subtle.digest("SHA-256", await response.clone().arrayBuffer()));
        if (Array.from(hash, b => b.toString(16).padStart(2, "0")).join("") !== digest)
            throw Error("Invalid " + name);
        await cache.put(url, response);
    }
})()));

self.addEventListener("activate", event => event.waitUntil((async () => {
    for (const name of await caches.keys()) {
        if (name === prefix || (name.startsWith(prefix + "-") && name !== version))
            await caches.delete(name);
    }
})()));

self.addEventListener("fetch", event => {
    const url = new URL(event.request.url);
    if (event.request.method !== "GET" || url.origin !== root.origin) return;
    const page = event.request.mode === "navigate" &&
        (url.pathname === root.pathname || url.pathname === index.pathname);
    if (!page && (event.request.destination !== "image" || !url.pathname.startsWith(root.pathname))) return;
    event.respondWith((async () => {
        const saved = await caches.match(page ? index : event.request, {cacheName:version}).catch(() => null);
        return saved || fetch(event.request);
    })());
});
