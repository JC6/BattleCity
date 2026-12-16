// Exercise the packaged loader against real slow, interrupted and stalled HTTP bodies.
const assert = require('node:assert/strict');
const {createHash} = require('node:crypto');
const fs = require('node:fs');
const http = require('node:http');
const path = require('node:path');
const {setTimeout: delay} = require('node:timers/promises');
const {createRequire} = require('node:module');
const {chromium} = createRequire(path.resolve(__dirname, '../../web/package.json'))('@playwright/test');
const hash = data => createHash('sha256').update(data).digest('hex');

async function verify(site) {
    const shell = fs.readFileSync(path.join(site,'index.html'),'utf8');
    const worker = fs.readFileSync(path.join(site,'offline.js'),'utf8');
    const digest = shell.match(/const digest = "([a-f0-9]+)"/)[1];
    const core = 'core/'+digest+'.js';
    const bundle = fs.readFileSync(path.join(site,core));
    const changed = Buffer.concat([bundle,Buffer.from('\n// Updated release\n')]);
    const next = hash(changed);
    const nextShell = shell.replaceAll(digest,next).replace(String(bundle.length),String(changed.length));
    const nextWorker = worker.replaceAll(digest,next).replaceAll(hash(shell),hash(nextShell));
    const nextCore = 'core/'+next+'.js';
    const routes = {
        'index.html':shell,
        'offline.js':worker,
        'battle_surround.jpg':fs.readFileSync(path.join(site,'battle_surround.jpg')),
        [core]:bundle
    };
    let interrupted = false, broken = false, hits = 0;
    const requests = [];
    const server = http.createServer(async (req,res) => {
        const name = req.url.slice('/game/'.length) || 'index.html';
        if (!req.url.startsWith('/game/') || !Object.hasOwn(routes,name)) return res.writeHead(404).end();
        const data = routes[name];
        requests.push([name, Buffer.byteLength(data)]);
        const type = name.endsWith('.html') ? 'text/html' : name.endsWith('.jpg') ? 'image/jpeg' : 'text/javascript';
        res.setHeader('Content-Type',type);
        res.setHeader('Cache-Control','no-store');
        if (name===nextCore && broken) return res.writeHead(503).end();
        if (name===core) {
            hits++;
            if (interrupted) {
                if (hits===1) return res.writeHead(503).end();
                if (hits===2) return res.end(data.subarray(0,320));
                if (hits===3) {
                    const corrupt = Buffer.from(data);
                    corrupt[100] ^= 1;
                    return res.end(corrupt);
                }
                if (hits===4) {
                    // Send a valid prefix then never complete the response.
                    res.write(data.subarray(0,50));
                    return;
                }
            }
            for (let i=0;i<data.length;i+=32768) {
                if (res.destroyed) return;
                res.write(data.subarray(i,i+32768));
                await delay(10);
            }
            return res.end();
        }
        res.end(data);
    });
    await new Promise(resolve => server.listen(0,'127.0.0.1',resolve));
    const url = 'http://127.0.0.1:'+server.address().port+'/game/';
    const browser = await chromium.launch();
    try {
        const context = await browser.newContext();
        const errors = [];
        async function play(ctx, expected=digest) {
            const page = await ctx.newPage();
            page.on('pageerror',error => errors.push(error.message));
            await page.goto(url,{waitUntil:'domcontentloaded'});
            await page.keyboard.press('Enter');
            await page.waitForFunction(() => game && !game.canvas.hidden && context.state==='running',
                null,{timeout:45000});
            assert.equal(await page.evaluate(()=>digest),expected);
            return page;
        }
        const ready = page => page.evaluate(() => navigator.serviceWorker.ready.then(() => true));
        let page = await play(context);
        await ready(page);
        const bytes = requests.reduce((n,[,size])=>n+size,0);
        assert.ok(bytes < 1_000_000, 'Uncompressed first visit including offline installation: '+bytes);
        assert.equal(hits,1);
        await context.setOffline(true);
        await page.close();
        page = await play(context);
        assert.equal(hits,1);
        await context.setOffline(false);

        // Replace a cached bundle with invalid bytes. The next document must repair it.
        await page.evaluate(async () => (await caches.open(cacheName)).put(bundle,new Response('wrong')));
        await page.close();
        page = await play(context);
        assert.equal(hits,2);
        Object.assign(routes,{'index.html':nextShell,'offline.js':nextWorker,[nextCore]:changed});
        broken = true;
        async function update() {
            return page.evaluate(async () => {
                const reg = await navigator.serviceWorker.ready;
                await reg.update();
                const sw = reg.installing || reg.waiting;
                if (!sw) throw Error('Missing update');
                return new Promise(resolve => {
                    function check() {
                        if (['installed','redundant','activated'].includes(sw.state)) resolve(sw.state);
                    }
                    sw.onstatechange = check;
                    check();
                });
            });
        }
        assert.equal(await update(),'redundant');
        await context.setOffline(true);
        const offline = await play(context);
        await offline.close();
        await context.setOffline(false);
        broken = false;
        assert.equal(await update(),'installed');
        assert.equal(await page.evaluate(()=>digest),digest);
        await page.close();
        await delay(400);
        page = await play(context,next);
        await ready(page);
        await context.setOffline(true);
        await page.close();
        await play(context,next);
        await context.close();

        Object.assign(routes,{'index.html':shell,'offline.js':worker});
        interrupted = true;
        hits=0;
        const restricted = await browser.newContext({serviceWorkers:'block'});
        await restricted.addInitScript(()=>{
            for (const key of ['caches','indexedDB','localStorage'])
                Object.defineProperty(window,key,{get(){throw new DOMException('Blocked','SecurityError')}});
            // Compress only the retry and stall timers in this fault injection test.
            const timer = window.setTimeout;
            window.setTimeout = (fn,ms,...args) => timer(fn, ms===20000 ? 1200 : ms>=1000 ? 80 : ms,...args);
        });
        await play(restricted);
        assert.equal(hits,5);
        await restricted.close();
        assert.deepEqual(errors,[]);
        console.log('Initial visit including offline cache:',bytes,'bytes. Offline, retry, integrity, storage denial and upgrade passed.');
    } finally {
        await browser.close();
        server.closeAllConnections();
        server.close();
    }
}
verify(process.argv[2]).catch(error => {console.error(error); process.exitCode=1;});
