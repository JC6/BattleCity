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
    let active = 0, peak = 0, scripts = 0;
    const server = http.createServer(async (req, res) => {
        const name = req.url.slice(1) || 'index.html';
        const isPart = parts.includes(name);
        if (!isPart && !files.includes(name)) { res.writeHead(404).end(); return; }
        const body = fs.readFileSync(path.join(site, name));
        if (!isPart) {
            if (name === 'battlecity.js') scripts++;
            const types = {'.html':'text/html', '.js':'application/javascript', '.jpg':'image/jpeg', '.png':'image/png'};
            res.writeHead(200, {'Content-Type': types[path.extname(name)]}).end(body);
            return;
        }
        const attempt = (hits.get(name) || 0) + 1;
        hits.set(name, attempt);
        peak = Math.max(peak, ++active);
        res.on('close', () => active--);
        const [stalled, interrupted, slow] = hits.keys();
        if (name === stalled && attempt === 1) { res.writeHead(503).end(); return; }
        res.writeHead(200, {'Content-Length': body.length, 'Cache-Control':'no-store'});
        if (name === stalled && attempt === 2) {
            res.write(body.subarray(0, 1024)); // Leave open until the client's idle timeout.
        } else if (name === interrupted && attempt === 1) {
            res.write(body.subarray(0, 1024));
            await delay(150);
            res.destroy();
        } else if (name === slow) {
            // More than 20 seconds in total, always making progress.
            const step = Math.ceil(body.length / 16);
            for (let offset = 0; offset < body.length && !res.destroyed; offset += step) {
                if (offset) await delay(1500);
                res.write(body.subarray(offset, offset + step));
            }
            res.end();
        } else {
            res.end(body);
        }
    });
    const browser = await chromium.launch();
    try {
        await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
        const page = await browser.newPage();
        await page.goto('http://127.0.0.1:' + server.address().port);
        await page.waitForFunction(() => performance.getEntriesByType('resource').some(r => r.name.includes('/core/')));
        assert.equal(await page.evaluate(() => Boolean(Module.gameAudioContext)), false);
        assert.equal(scripts, 0);
        await page.keyboard.press('Enter');
        await page.keyboard.press('Enter');
        assert.equal(await page.locator('#start,#loading,#notice,#hold,button,output').count(), 0);
        assert.equal(await page.locator('#title').isVisible(), true);
        await page.waitForFunction(() => startup === 'idle', null, {timeout: 50000});
        assert.equal(await page.locator('#title').isVisible(), true);
        assert.equal(scripts, 0);
        const [stalled, interrupted] = hits.keys();
        const expected = new Map(parts.map(name => [name, name === stalled || name === interrupted ? 2 : 1]));
        assert.deepEqual(hits, expected);
        assert.equal(peak, 3);
        await page.keyboard.press('Enter');
        await page.keyboard.press('Enter');
        await page.locator('#title').waitFor({state:'hidden', timeout:90000});
        assert.equal(await page.evaluate(() => startup), 'running');
        assert.equal(scripts, 1);
        expected.set(stalled, 3);
        assert.deepEqual(hits, expected);
        await page.keyboard.down('Escape');
        try { await page.locator('#display[data-menu="1"]').waitFor(); }
        finally { await page.keyboard.up('Escape'); }
        // A failed engine has consumed the compressed parts. Start the next attempt in a fresh document.
        await page.evaluate(() => Module.onAbort('injected abort'));
        await Promise.all([page.waitForEvent('load'), page.keyboard.press('Enter')]);
        assert.equal(await page.evaluate(() => startup), 'idle');
        assert.equal(await page.locator('#title').isVisible(), true);
        console.log('Web download passed streaming, idle timeout, retries, single startup and abort recovery');
    } finally {
        await browser.close();
        server.closeAllConnections();
        server.close();
    }
}
verify(process.argv[2]).catch(error => { console.error(error); process.exitCode = 1; });
