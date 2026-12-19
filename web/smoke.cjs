const {chromium,webkit}=require('@playwright/test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {gunzipSync}=require('node:zlib');
const reference=gunzipSync(fs.readFileSync(path.join(__dirname,'../tests/fixtures/frames/demo.fnv.gz')))
    .toString().trim().split('\n').map(Number);

// Observe the first actual canvas write, even if the browser driver samples
// the page several frames late. Allow a paint before stopping the timer.
async function observeStartup(page) {
    await page.addInitScript(() => {
        const proto = CanvasRenderingContext2D.prototype;
        const put = proto.putImageData;
        proto.putImageData = function(image, ...args) {
            put.call(this, image, ...args);
            if (this.canvas.id !== 'canvas') return;
            proto.putImageData = put;
            const pixels = new Uint32Array(image.data.buffer, image.data.byteOffset, image.width*image.height);
            let hash = 2166136261;
            for (const p of pixels) hash = Math.imul(hash ^ (p & 0xffffff), 16777619);
            requestAnimationFrame(() => requestAnimationFrame(() => {
                window.firstFrame = {hash:hash >>> 0, ms:performance.now()};
            }));
        };
    });
}

async function firstFrame(page, skipped=false) {
    await page.waitForFunction(() => window.firstFrame, null, {timeout:15000});
    const {hash,ms} = await page.evaluate(() => window.firstFrame);
    // Frame 62 starts the scroll. Frame 269 is the completed title.
    assert.equal(hash,reference[skipped ? 268 : 61]);
    return ms;
}

async function startupRecovery(browser, url) {
    const page = await browser.newPage({serviceWorkers:'block'});
    await observeStartup(page);
    const gate = Promise.withResolvers();
    let requests = 0, unavailable = false;
    await page.route('**/core/*.bin', async route => {
        ++requests;
        if (requests === 1) await gate.promise;
        if (unavailable) return route.fulfill({status:503});
        await route.continue();
    });
    await page.goto(url);
    assert.ok(await page.evaluate(() => !game && !document.querySelector('#error').textContent));
    await page.keyboard.down('Enter');
    await page.keyboard.down('Enter');
    await page.evaluate(() => window.dispatchEvent(new Event('online')));
    gate.resolve();
    await firstFrame(page,true);
    await page.keyboard.down('Enter');
    await page.keyboard.up('Enter');
    await page.waitForFunction(() => game.machine.frame > 70 && game.sound.context?.state === 'running');
    assert.equal(await page.evaluate(() => game.machine.api.game_active()),0);
    assert.equal(requests,1);
    await page.keyboard.press('Enter');
    await page.waitForFunction(() => game.machine.api.game_active() === 1);

    // A damaged cache entry with the right length must still be rejected.
    await page.evaluate(async () => {
        const cache = await caches.open(cacheName);
        const bytes = new Uint8Array(await (await cache.match(bundle)).arrayBuffer());
        bytes[bytes.length-1] ^= 1;
        await cache.put(bundle,new Response(bytes));
    });
    await page.reload();
    await firstFrame(page);
    assert.equal(requests,2);

    // Exhaust the initial attempt and four automatic retries, then recover
    // once by keyboard and once through the browser's online event.
    unavailable = true;
    requests = 0;
    await page.evaluate(() => caches.delete(cacheName));
    await page.reload();
    await page.waitForFunction(() => document.getElementById('error').textContent.includes('Enter'));
    assert.equal(requests,5);
    unavailable = false;
    await page.keyboard.press('Enter');
    await firstFrame(page,true);
    assert.equal(requests,6);
    assert.equal(await page.locator('#error').textContent(),'');

    unavailable = true;
    await page.evaluate(() => caches.delete(cacheName));
    await page.reload();
    await page.waitForFunction(() => !loading && failures > 0);
    unavailable = false;
    await page.evaluate(() => window.dispatchEvent(new Event('online')));
    await firstFrame(page);
    assert.equal(await page.locator('#error').textContent(),'');
    await page.close();
    console.log('Passed early Enter, key repeat, cache corruption, retries and manual/online recovery');
}

async function run(page,url,output,seconds,offline) {
    const errors=[];
    page.on('pageerror',e=>errors.push(e.message));
    page.on('console',m=>{if (['error','warning'].includes(m.type()))console.log(m.text().slice(0,180))});
    await page.bringToFront();
    await observeStartup(page);
    await page.goto(url,{waitUntil:'domcontentloaded'});
    const key=async (...keys)=>{for(const k of keys) {await page.keyboard.press(k);await page.waitForTimeout(65);}};
    const cold=await firstFrame(page);
    assert.ok(await page.evaluate(()=>!game.sound.active && !document.querySelector('#display img')));
    await page.waitForFunction(()=>game.machine.frame>=280);
    await page.screenshot({path:output+'/title.png'});
    console.log('Title frame',await page.evaluate(()=>game.machine.frame));
    await key('ShiftRight');
    await page.waitForFunction(()=>game.sound.active && game.sound.context?.state==='running');
    await key('Enter');
    await page.waitForFunction(()=>game.machine.api.game_active()===2);
    await key('Enter');
    await page.waitForTimeout(2400);
    assert.equal(await page.evaluate(()=>game.machine.api.game_active()),2);
    await page.keyboard.down('KeyW');await page.keyboard.down('ArrowUp');
    await key('KeyJ','KeyM');
    const stats=await page.evaluate(async seconds=>{
        const begin=performance.now(),frames=game.machine.frame,delta=[];
        let prev=begin;
        await new Promise(ok=>requestAnimationFrame(function loop(){
            const now=performance.now();delta.push(now-prev);prev=now;
            if(now-begin>=seconds*1000)ok();else requestAnimationFrame(loop);
        }));
        delta.sort((a,b)=>a-b);
        return {fps:delta.length*1000/(prev-begin),p95:delta[Math.floor(.95*delta.length)],
            speed:(game.machine.frame-frames)*1000/(prev-begin)/60.0988,
            underruns:game.sound.underruns,audio:game.sound.context?.state,worklet:!!game.sound.node};
    },seconds);
    await page.keyboard.up('KeyW');await page.keyboard.up('ArrowUp');
    await page.screenshot({path:output+'/field.png'});
    console.log({cold,...stats});
    const before=await page.evaluate(()=>game.machine.frame);
    await key('r');
    assert.ok(await page.evaluate(()=>game.machine.frame)<before);
    await key('Escape');
    await page.waitForFunction(()=>game.menu.sheet?.naturalWidth>0&&!game.menu.dirty);
    await page.screenshot({path:output+'/menu.png'});
    await key('Enter','Enter','Enter');
    await page.waitForFunction(()=>game.slots.cards[0] && !game.menu.page);
    await key('Escape','ArrowDown','Enter','Delete');
    await page.waitForFunction(()=>game.slots.cards[0].locked);
    await page.screenshot({path:output+'/slot.png'});
    await key('Enter');
    await page.waitForFunction(()=>!game.menu.page);
    await key('Escape','ArrowDown','ArrowDown','Enter','Enter','ArrowRight','Enter');
    assert.equal(await page.evaluate(()=>game.preference('display')),1);
    await page.screenshot({path:output+'/screen.png'});
    await key('Escape');
    await page.evaluate(()=>navigator.serviceWorker.ready.then(()=>true));
    await offline(true);
    try {
        await page.reload({waitUntil:'domcontentloaded'});
        stats.warm=await firstFrame(page);
        await key('Escape','ArrowDown','Enter','Enter');
        await page.waitForFunction(()=>!game.menu.page && game.machine.api.game_active()===2);
    } finally { await offline(false); }
    assert.deepEqual(errors,[]);
    fs.writeFileSync(output+'/stats.json',JSON.stringify({...stats,cold}));
    console.log('Passed controls, menu, rewind, save, lock, load and offline restart',stats.warm);
}
// Shut down the test origin to test the actual offline worker. Some drivers
// short-circuit navigation before dispatching service worker fetch events.
const http=require('node:http');
// Share a single download budget between all active responses. Delaying
// headers alone would miss the cost of the game bundle on a slow line.
async function startup(browser, url, output, network) {
    const stats = {};
    for (const kbps of [1000, 512]) {
        network.kbps = kbps;
        const page = await browser.newPage({viewport: {width:1280, height:720}});
        await observeStartup(page);
        await page.goto(url, {waitUntil:'domcontentloaded'});
        stats[kbps] = await firstFrame(page);
        await page.evaluate(() => navigator.serviceWorker.ready.then(() => true));
        await page.context().setOffline(true);
        await page.reload({waitUntil:'domcontentloaded'});
        stats['warm' + kbps] = await firstFrame(page);
        await page.close();
    }
    fs.writeFileSync(path.join(output,'speed.json'),JSON.stringify(stats));
    console.log('Startup times in ms', stats);
}

async function main() {
    const [folder,output,engine='chromium']=process.argv.slice(2);
    fs.mkdirSync(output,{recursive:true});
    const root=path.resolve(folder);
    const network = {kbps:0};
    const pending = new Set();
    let last = performance.now();
    const timer = engine === 'speed' && setInterval(() => {
        const now = performance.now();
        const bytes = Math.floor(Math.min(now-last,200)*network.kbps/8/Math.max(1,pending.size));
        last = now;
        for (const part of pending) {
            part.res.write(part.bytes.subarray(part.at,part.at+bytes));
            part.at += bytes;
            if (part.at >= part.bytes.length || part.res.destroyed) {
                part.res.end();
                pending.delete(part);
            }
        }
    }, 10);
    if (timer) timer.unref();
    const server=http.createServer((req,res)=>{
        const file=path.resolve(root,req.url==='/'?'index.html':req.url.slice(1));
        if (!file.startsWith(root+path.sep)||!fs.existsSync(file)||!fs.statSync(file).isFile()) {
            res.writeHead(404).end();
            return;
        }
        const types={'.html':'text/html','.js':'application/javascript','.jpg':'image/jpeg'};
        const headers = {'Content-Type':types[path.extname(file)]||'application/octet-stream','Cache-Control':'no-store'};
        if (!network.kbps) {
            res.writeHead(200,headers);
            fs.createReadStream(file).pipe(res);
            return;
        }
        let bytes = fs.readFileSync(file);
        if (!file.endsWith('.jpg')) {
            bytes = require('node:zlib').gzipSync(bytes);
            headers['Content-Encoding'] = 'gzip';
        }
        headers['Content-Length'] = bytes.length;
        setTimeout(() => {
            res.writeHead(200,headers);
            pending.add({res,bytes,at:0});
        },80);
    });
    const browser=await (engine==='webkit'?webkit:chromium).launch();
    try {
        await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
        const url='http://127.0.0.1:'+server.address().port+'/';
        if (engine === 'speed') return await startup(browser,url,output,network);
        if (engine === 'chromium') await startupRecovery(browser,url);
        const page=await browser.newPage({viewport:{width:1280,height:720}});
        await run(page,url,output,8,async stop=>{
            if(stop){server.closeAllConnections();await new Promise(resolve=>server.close(resolve));}
        });
    } finally {server.close();await browser.close();}
}
main().catch(e=>{console.error(e);process.exit(1)});
