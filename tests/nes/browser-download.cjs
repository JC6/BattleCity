// Exercise the packaged loader against real slow, interrupted and stalled HTTP bodies.
const assert = require('node:assert/strict');
const fs = require('node:fs');
const http = require('node:http');
const path = require('node:path');
const {setTimeout: delay} = require('node:timers/promises');
const {createRequire} = require('node:module');
const {chromium} = createRequire(path.resolve(__dirname, '../../web/package.json'))('@playwright/test');

async function verify(site) {
    const files = fs.readdirSync(site, {withFileTypes: true}).filter(entry => entry.isFile()).map(entry => entry.name);
    const parts = fs.readdirSync(path.join(site, 'core')).map(name => 'core/' + name);
    const hits = new Map();
    const images = new Set();
    const rom = parts.find(name => name.endsWith('.nes'));
    let active = 0, peak = 0, withholdRom = false;
    const server = http.createServer(async (req, res) => {
        const name = req.url.slice('/game/'.length) || 'index.html';
        if (!req.url.startsWith('/game/')) { res.writeHead(404).end(); return; }
        const isPart = parts.includes(name);
        if (!isPart && !files.includes(name)) { res.writeHead(404).end(); return; }
        const body = fs.readFileSync(path.join(site, name));
        if (!isPart) {
            if (name.endsWith('.jpg')) images.add(name);
            const types = {'.html':'text/html', '.js':'application/javascript', '.jpg':'image/jpeg', '.png':'image/png'};
            res.writeHead(200, {'Content-Type': types[path.extname(name)]}).end(body);
            return;
        }
        const attempt = (hits.get(name) || 0) + 1;
        hits.set(name, attempt);
        peak = Math.max(peak, ++active);
        res.on('close', () => active--);
        const [stalled, interrupted, slow, corrupt] = hits.keys();
        if (name === rom && withholdRom) { res.writeHead(503).end(); return; }
        if (name === stalled && attempt === 1) { res.writeHead(503).end(); return; }
        res.writeHead(200, {'Content-Length': body.length, 'Cache-Control':'no-store'});
        if (name === stalled && attempt === 2) {
            res.write(body.subarray(0, 1024)); // Leave open until the client's idle timeout.
        } else if (name === interrupted && attempt === 1) {
            res.write(body.subarray(0, 1024));
            await delay(150);
            res.destroy();
        } else if (name === slow && attempt === 1) {
            // More than 20 seconds in total, always making progress.
            const step = Math.ceil(body.length / 16);
            for (let offset = 0; offset < body.length && !res.destroyed; offset += step) {
                if (offset) await delay(1500);
                res.write(body.subarray(offset, offset + step));
            }
            res.end();
        } else {
            if (name === corrupt && attempt === 1) body[0] ^= 1;
            res.end(body);
        }
    });
    const browser = await chromium.launch();
    try {
        await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
        const url = 'http://127.0.0.1:' + server.address().port + '/game/';
        const page = await browser.newPage();
        await page.goto(url);
        const scripts = page.locator('script[src]');
        await page.waitForFunction(() => performance.getEntriesByType('resource').some(r => r.name.includes('/core/')));
        assert.equal(await page.evaluate(() => Boolean(Module.gameAudioContext)), false);
        assert.equal(await scripts.count(), 0);
        await page.keyboard.press('Enter');
        await page.keyboard.press('Enter');
        assert.equal(await page.locator('#start,#loading,#notice,#hold,button,output').count(), 0);
        assert.equal(await page.locator('#title').isVisible(), true);
        // No further input: the stalled download must resume on its own.
        await page.locator('#title').waitFor({state:'hidden', timeout:90000});
        assert.equal(await page.evaluate(() => startup), 'running');
        assert.equal(await scripts.count(), 1);
        const [stalled, interrupted, , corrupt] = hits.keys();
        const expected = new Map(parts.map(name => [name, 1]));
        expected.set(stalled, 3);
        expected.set(interrupted, 2);
        expected.set(corrupt, 2);
        assert.deepEqual(hits, expected);
        assert.equal(peak, 3);
        assert.deepEqual(images, new Set(['battle_surround.jpg']));
        const game = fs.readFileSync(path.join(site, rom));
        assert.deepEqual(Buffer.from(await page.evaluate(() => Array.from(FS.readFile('/game.nes')))), game);
        await page.evaluate(() => navigator.serviceWorker.ready.then(() => true));
        await page.keyboard.down('Escape');
        try { await page.locator('#display[data-menu="1"]').waitFor(); }
        finally { await page.keyboard.up('Escape'); }
        // A failed engine has consumed the compressed parts. Start the next attempt in a fresh document.
        await page.evaluate(() => Module.onAbort('injected abort'));
        await Promise.all([page.waitForEvent('load'), page.keyboard.press('Enter')]);
        assert.equal(await page.evaluate(() => startup), 'idle');
        assert.equal(await page.locator('#title').isVisible(), true);
        assert.equal(await page.evaluate(() => downloadCore()), true);
        assert.deepEqual(hits, expected);
        // A same-length damaged cache entry must be detected, even with no HTTP cache.
        const bad = await page.evaluate(async () => {
            const part = parts[0];
            await (await cacheReady).put(part.url, new Response(new Uint8Array(part.size)));
            return part.url;
        });
        await page.reload();
        assert.equal(await page.evaluate(() => downloadCore()), true);
        expected.set(bad, expected.get(bad) + 1);
        assert.deepEqual(hits, expected);
        await page.context().setOffline(true);
        await page.reload();
        await page.keyboard.press('Enter');
        await page.waitForFunction(() => startup === 'running', null, {timeout: 60000});
        assert.deepEqual(hits, expected);
        await page.close();

        // Even an incomplete first visit should survive a reload.
        const partial = await browser.newPage();
        withholdRom = true;
        await partial.goto(url);
        assert.equal(await partial.evaluate(() => downloadCore()), false);
        withholdRom = false;
        const before = new Map(hits);
        before.set(rom, before.get(rom) + 1);
        await partial.reload();
        assert.equal(await partial.evaluate(() => downloadCore()), true);
        assert.deepEqual(hits, before);
        await partial.close();

        const privatePage = await browser.newPage();
        await privatePage.addInitScript(() => Object.defineProperty(window, 'caches', {
            get() { throw new Error('Storage disabled'); }
        }));
        await privatePage.goto(url);
        await privatePage.keyboard.press('Enter');
        await privatePage.waitForFunction(() => startup === 'running', null, {timeout: 60000});
        console.log('Web download passed stalls, retries, integrity, single startup, abort, partial cache, offline and storage denial');
    } finally {
        await browser.close();
        server.closeAllConnections();
        server.close();
    }
}
verify(process.argv[2]).catch(error => { console.error(error); process.exitCode = 1; });
