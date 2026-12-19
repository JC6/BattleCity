// A new worker can activate only after every required file has been verified.
// Leave current tabs on their complete version until they close.
const root = new URL(self.registration.scope);
const prefix = "battlecity-" + root.pathname;
const version = prefix + "-@BUNDLE_HASH@";
const files = @RELEASE_FILES@;
const wallpapers = @OPTIONAL_FILES@;
const index = new URL("index.html", root);

async function valid(response, digest) {
    if (response?.status !== 200) return false;
    const hash = new Uint8Array(await crypto.subtle.digest("SHA-256", await response.clone().arrayBuffer()));
    return Array.from(hash, b => b.toString(16).padStart(2, "0")).join("") === digest;
}

async function store(cache, url, digest, saved) {
    let response = saved;
    if (!await valid(response, digest)) {
        response = await fetch(url, {cache:"no-cache"});
        if (!await valid(response, digest)) throw Error("Invalid " + url.pathname);
    }
    await cache.put(url, response);
}

self.addEventListener("install", event => event.waitUntil((async () => {
    const cache = await caches.open(version);
    for (const [name, digest] of Object.entries(files)) {
        const url = new URL(name, root);
        const saved = await cache.match(url);
        if (saved && await valid(saved, digest)) continue;
        // Reuse an unchanged background across releases, including the HTTP cache.
        const image = name.endsWith(".jpg") && (await caches.match(url) || await fetch(url));
        await store(cache, url, digest, image);
    }
})()));

self.addEventListener("activate", event => event.waitUntil((async () => {
    // Keep only previously selected wallpapers. The last old tab has now closed.
    const cache = await caches.open(version);
    for (const [name, digest] of Object.entries(wallpapers)) {
        const url = new URL(name, root);
        try {
            const saved = await caches.match(url);
            if (saved) await store(cache, url, digest, saved);
        } catch {} // Optional wallpaper must not block the game.
    }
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
