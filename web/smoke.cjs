const {chromium,webkit}=require('@playwright/test');
const assert=require('node:assert/strict');
const fs=require('node:fs');
const path=require('node:path');
const {battle,measure}=require('./battle.cjs');
const patterns=fs.readFileSync(path.join(__dirname,'../core/patterns.chr'));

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
            const rows = [...pixels.slice(16*256,24*256)];
            const last = [...pixels.slice(-256)];
            const blank = pixels.subarray(0,-256).every(p=>(p&0xffffff)===0);
            const red = pixels.subarray(40*256,120*256).some(p=>(p&0xffffff)===0x0019bc);
            requestAnimationFrame(() => requestAnimationFrame(() => {
                window.firstFrame = {rows,last,blank,red,ms:performance.now()};
            }));
        };
    });
}

async function firstFrame(page, skipped=false) {
    await page.waitForFunction(() => window.firstFrame, null, {timeout:15000});
    const {rows,last,blank,red,ms} = await page.evaluate(() => window.firstFrame);
    // D17F writes the top score line. At the scroll boundary only its first row is visible.
    const glyphs = '\x5e\x6b    00 HI\x6b 20000';
    const data = skipped ? rows : last;
    assert.equal(blank,!skipped);
    assert.equal(red,skipped);
    for(let i=0;i<data.length;i++){
        const x=i%256, code=glyphs.charCodeAt((x>>3)-2)||32;
        const bits=patterns[4096+16*code+(i>>8)];
        const expected=bits & (128>>(x&7)) ? 0xffffff : 0;
        assert.equal(data[i]&0xffffff,expected,'Unexpected start pixel '+i);
    }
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

async function press(page,...keys) {
    for (const code of keys) {
        await page.keyboard.press(code);
        await page.waitForFunction(()=>!game.menu.busy);
    }
}

async function sharedSlots(browser,url) {
    const ctx=await browser.newContext();
    try {
        const a=await ctx.newPage(), b=await ctx.newPage();
        for (const page of [a,b]) {
            await page.goto(url);
            await page.waitForFunction(()=>!!game);
        }
        const keys=async (p,...codes)=>{await p.bringToFront(); await press(p,...codes);};
        const date=p=>p.evaluate(()=>game.slots.cards[0]?.date);
        await keys(a,'Escape','Enter','Enter','Enter');
        const first=await date(a);
        assert.ok(first);
        await keys(b,'Escape','Enter','Enter');
        assert.equal(await date(b),first);
        await keys(a,'Escape','Enter','Enter','Enter');
        const newer=await date(a);
        assert.ok(newer>first);
        await keys(b,'Enter'); // Stale confirmation must not overwrite the newer save.
        assert.equal(await date(b),newer);
        assert.equal(await b.evaluate(()=>game.menu.page),2);
        await keys(a,'Escape','ArrowDown','Enter');
        await keys(b,'Delete');
        await keys(a,'Delete'); // Stale lock action must not unlock the card.
        assert.ok(await a.evaluate(()=>game.slots.cards[0].locked));
        await keys(b,'Delete','Enter','Enter');
        await keys(a,'Enter'); // Stale load remains in the slot list.
        assert.equal(await a.evaluate(()=>game.menu.page),3);
        assert.equal(await date(a),await date(b));
        await keys(a,'Enter');
        assert.equal(await a.evaluate(()=>game.menu.page),0);
        console.log('Passed cross-tab overwrite, lock and load conflicts');
    } finally {await ctx.close();}
}

async function wallpaperUpgrade(browser,url) {
    const page=await browser.newPage();
    const gate=Promise.withResolvers();
    await page.route('**/core/*.bin',async route=>{await gate.promise;await route.continue();});
    await page.goto(url,{waitUntil:'domcontentloaded'});
    await page.evaluate(async ()=>{
        localStorage.setItem('battlecity-wallpaper','1');
        const old=await caches.open('battlecity-/-old');
        await old.add('battle_stars.jpg');
    });
    gate.resolve();
    await page.waitForFunction(()=>!!game);
    await waitForOffline(page);
    await page.waitForFunction(async()=>!(await caches.has('battlecity-/-old')));
    await page.context().setOffline(true);
    await page.reload({waitUntil:'domcontentloaded'});
    await page.waitForFunction(()=>!!game);
    assert.ok(await page.evaluate(async()=>{
        const cache=await caches.open(cacheName);
        const image=new Image();
        image.src='battle_stars.jpg';
        await image.decode();
        return game.preference('wallpaper')===1 && !!await cache.match('battle_stars.jpg') &&
            !await cache.match('battle_symbols.jpg');
    }));
    await press(page,'Escape');
    await page.waitForFunction(()=>game.menu.sheet?.naturalWidth && !game.menu.dirty);
    await page.close();
    console.log('Passed offline upgrade with selected wallpaper and immediate menu');
}

// ServiceWorkerContainer.ready can stay pending after a failed installation.
// Give a missing worker the same bounded wait as the other browser checks.
async function waitForOffline(page) {
    await page.waitForFunction(() => navigator.serviceWorker.ready.then(() => true),
        null, {timeout:30000});
}

async function run(page,url,output,seconds,offline) {
    const errors=[];
    page.on('pageerror',e=>errors.push(e.message));
    page.on('console',m=>{if (['error','warning'].includes(m.type()))console.log(m.text().slice(0,180))});
    await page.bringToFront();
    await observeStartup(page);
    await page.goto(url,{waitUntil:'domcontentloaded'});
    const key=(...codes)=>press(page,...codes);
    const cold=await firstFrame(page);
    assert.ok(await page.evaluate(()=>!game.sound.active && !document.querySelector('#display img')));
    await page.waitForFunction(()=>game.machine.frame>=280);
    await page.screenshot({path:output+'/title.png'});
    console.log('Title frame',await page.evaluate(()=>game.machine.frame));
    await page.keyboard.press('ShiftRight');
    await page.waitForFunction(()=>game.sound.active && game.sound.context?.state==='running');
    await battle(page);
    console.log('Passed title, Construction, credits, curtain, solo and co-op keyboard replays, rewind and pause');
    const attempts=[];
    for (let i=0;i<3;i++) {
        const stats=await measure(page,seconds);
        attempts.push(stats);
        fs.writeFileSync(output+'/stats.json',JSON.stringify({attempts,cold}));
        console.log('Battle performance',i+1,stats);
        if (stats.passed) break;
    }
    await page.screenshot({path:output+'/field.png'});
    await page.evaluate(()=>window.dispatchEvent(new Event('blur')));
    const stopped=await page.evaluate(()=>game.machine.frame);
    await page.keyboard.press('KeyJ');
    await page.waitForTimeout(100);
    assert.equal(await page.evaluate(()=>game.hostHold && game.machine.frame),stopped);
    await page.keyboard.press('Enter');
    await page.waitForFunction(f=>!game.hostHold && game.machine.frame>f+2,stopped);
    assert.ok(await page.evaluate(()=>!game.held.size && game.pressed.every(x=>!x)));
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
    await waitForOffline(page);
    let warm;
    await offline(true);
    try {
        await page.reload({waitUntil:'domcontentloaded'});
        warm=await firstFrame(page);
        await key('Escape','ArrowDown','Enter');
        await page.evaluate(()=>{
            const paint=game.paint;
            game.paint=function() {
                paint.call(this);
                game.paint=paint;
                const card=game.slots.cards[0].saved;
                const restored=game.machine.snapshot();
                window.exactLoad=card.video.every((v,i)=>v===restored.video[i]) &&
                    card.data.every((v,i)=>v===restored.data[i]);
            };
        });
        await key('Enter');
        assert.ok(await page.evaluate(()=>!game.menu.page && window.exactLoad && game.machine.api.game_active()===2));
    } finally { await offline(false); }
    assert.deepEqual(errors,[]);
    fs.writeFileSync(output+'/stats.json',JSON.stringify({attempts,cold,warm,complete:true}));
    console.log('Passed controls, menu, rewind, save, lock, load and offline restart',warm);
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
        await waitForOffline(page);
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
        if (engine === 'chromium') {
            await startupRecovery(browser,url);
            await sharedSlots(browser,url);
            await wallpaperUpgrade(browser,url);
        }
        const page=await browser.newPage({viewport:{width:1280,height:720}});
        await run(page,url,output,8,async stop=>{
            if (stop) await new Promise(resolve => {
                server.close(resolve);
                server.closeAllConnections();
            });
        });
    } finally {server.close();await browser.close();}
}
main().catch(e=>{console.error(e);process.exit(1)});
