// Exercise the packaged loader against real slow, interrupted and stalled HTTP bodies.
const assert = require('node:assert/strict');
const {createHash} = require('node:crypto');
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
    const shell = fs.readFileSync(path.join(site, 'index.html'), 'utf8');
    const manifest = JSON.parse(shell.match(/id="core-manifest">([^<]+)/)[1]);
    const stalled = 'core/' + manifest.decoder.hash + '.wasm';
    const [interrupted, slow, corrupt, ignored, invalid, unsatisfiable] =
        manifest.parts.map(part => 'core/' + part.hash + '.bin');
    const ranges = [];
    let navigations = 0;
    const script = 'core/' + manifest.script.hash + '.js';
    const updated = Buffer.concat([fs.readFileSync(path.join(site, script)), Buffer.from('\n// next release')]);
    const hash = createHash('sha256').update(updated).digest('hex');
    const nextScript = 'core/' + hash + '.js';
    const nextShell = shell.replace(JSON.stringify(manifest.script), JSON.stringify({hash, size:updated.length}));
    let upgrade = false, upgradeHits = 0;
    let active = 0, peak = 0, withholdRom = false;
    const server = http.createServer(async (req, res) => {
        const name = req.url.slice('/game/'.length) || 'index.html';
        if (!req.url.startsWith('/game/')) { res.writeHead(404).end(); return; }
        if (upgrade && name === nextScript) {
            if (++upgradeHits === 1) res.writeHead(503).end();
            else res.writeHead(200).end(updated);
            return;
        }
        const isPart = parts.includes(name);
        if (!isPart && !files.includes(name)) { res.writeHead(404).end(); return; }
        const body = fs.readFileSync(path.join(site, name));
        if (!isPart) {
            if (req.headers['sec-fetch-mode'] === 'navigate') navigations++;
            if (name.endsWith('.jpg')) images.add(name);
            const types = {'.html':'text/html', '.js':'application/javascript', '.jpg':'image/jpeg', '.png':'image/png'};
            res.writeHead(200, {'Content-Type': types[path.extname(name)]})
                .end(upgrade && name === 'index.html' ? nextShell : body);
            return;
        }
        const attempt = (hits.get(name) || 0) + 1;
        hits.set(name, attempt);
        peak = Math.max(peak, ++active);
        res.on('close', () => active--);
        if (name === rom && withholdRom) { res.writeHead(503).end(); return; }
        if (name === stalled && attempt === 2) { res.writeHead(503).end(); return; }
        if (req.headers.range) {
            ranges.push([name, req.headers.range]);
            if (name === unsatisfiable) { res.writeHead(416).end(); return; }
            if (name !== ignored) {
                const offset = name === invalid ? 1 : 1024;
                res.writeHead(206, {'Content-Range': `bytes ${offset}-${body.length-1}/${body.length}`,
                    'Content-Length':body.length-offset, 'Cache-Control':'no-store'}).end(body.subarray(offset));
                return;
            }
        }
        res.writeHead(200, {'Content-Length': body.length, 'Cache-Control':'no-store'});
        if (name === stalled && attempt === 1) {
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
        assert.deepEqual(ranges, [[interrupted, 'bytes=1024-']]);
        const expected = new Map(parts.map(name => [name, 1]));
        expected.set(stalled, 3);
        expected.set(interrupted, 2);
        expected.set(corrupt, 2);
        assert.deepEqual(hits, expected);
        assert.equal(peak, 3);
        assert.deepEqual(images, new Set(['battle_surround.jpg']));
        const game = fs.readFileSync(path.join(site, rom));
        assert.deepEqual(Buffer.from(await page.evaluate(() => Array.from(FS.readFile('/game.nes')))), game);
        await page.waitForFunction(async () => !!(await navigator.serviceWorker.getRegistration())?.active);
        await page.keyboard.down('Escape');
        try { await page.locator('#display[data-menu="1"]').waitFor(); }
        finally { await page.keyboard.up('Escape'); }
        // A failed engine has consumed the compressed parts. Start the next attempt in a fresh document.
        await page.evaluate(() => Module.onAbort('injected abort'));
        await Promise.all([page.waitForEvent('load'), page.keyboard.press('Enter')]);
        assert.equal(await page.evaluate(() => startup), 'idle');
        assert.equal(await page.locator('#title').isVisible(), true);
        assert.equal(await page.evaluate(() => downloadCore()), true);
        assert.equal(navigations, 1, 'a cached navigation must not wait for the server');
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
        // A failed update must leave the old release bootable, even offline.
        await page.context().setOffline(false);
        upgrade = true;
        const failed = page.waitForResponse(r => r.url().endsWith(nextScript) && r.status() === 503);
        await page.reload();
        await page.keyboard.press('Enter');
        await failed;
        assert.equal(await page.evaluate(() => startup), 'running');
        await page.context().setOffline(true);
        await page.reload();
        await page.keyboard.press('Enter');
        await page.waitForFunction(() => startup === 'running');
        assert.equal(await page.evaluate(() => engine.url), script);
        // Stage only the changed file. The running engine must stay unchanged.
        await page.context().setOffline(false);
        await page.evaluate(() => checkUpdate());
        assert.equal(upgradeHits, 2);
        assert.equal(await page.evaluate(() => engine.url), script);
        await page.context().setOffline(true);
        await page.reload();
        await page.keyboard.press('Enter');
        await page.waitForFunction(() => startup === 'running');
        assert.equal(await page.evaluate(() => engine.url), nextScript);
        assert.deepEqual(hits, expected);
        await page.context().setOffline(false);
        await page.evaluate(() => checkUpdate());
        assert.equal(await page.evaluate(async url => !!await (await cacheReady).match(url), script), false);
        assert.equal(navigations, 1);
        upgrade = false;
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
        // Interrupted transfers survive a fresh document. Some hosts ignore or reject Range.
        const resume = [interrupted, ignored, invalid, unsatisfiable];
        await partial.evaluate(async names => {
            const cache = await cacheReady;
            for (const name of names) {
                const body = await (await cache.match(name)).arrayBuffer();
                await cache.put(name + '?partial', new Response(body.slice(0, 1024)));
                await cache.delete(name);
            }
        }, resume);
        await partial.reload();
        assert.equal(await partial.evaluate(() => downloadCore()), true);
        for (const name of resume) {
            assert.ok(ranges.slice(1).some(([file, range]) => file === name && range === 'bytes=1024-'));
            before.set(name, before.get(name) + ([invalid, unsatisfiable].includes(name) ? 2 : 1));
        }
        assert.deepEqual(hits, before);
        assert.equal(await partial.evaluate(async () =>
            (await (await cacheReady).keys()).some(r => r.url.endsWith('?partial'))), false);
        await partial.close();

        const privatePage = await browser.newPage();
        await privatePage.addInitScript(() => Object.defineProperty(window, 'caches', {
            get() { throw new Error('Storage disabled'); }
        }));
        await privatePage.goto(url);
        await privatePage.keyboard.press('Enter');
        await privatePage.waitForFunction(() => startup === 'running', null, {timeout: 60000});
        console.log('Web download passed stalls, retries, resume, integrity, single startup, abort, offline updates and storage denial');
    } finally {
        await browser.close();
        server.closeAllConnections();
        server.close();
    }
}
verify(process.argv[2]).catch(error => { console.error(error); process.exitCode = 1; });
