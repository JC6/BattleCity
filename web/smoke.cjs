const {chromium,webkit}=require('@playwright/test');
const assert=require('node:assert/strict');
const fs=require('node:fs');

async function run(page,url,output,seconds,offline) {
    const errors=[];
    page.on('pageerror',e=>errors.push(e.message));
    page.on('console',m=>{if (['error','warning'].includes(m.type()))console.log(m.text().slice(0,180))});
    await page.bringToFront();
    await page.goto(url,{waitUntil:'domcontentloaded'});
    const key=async (...keys)=>{for(const k of keys) {await page.keyboard.press(k);await page.waitForTimeout(65);}};
    await key('Enter');
    await page.waitForFunction(()=>window.document.getElementById('title').hidden,null,{timeout:15000});
    const cold=await page.evaluate(()=>performance.now());
    await page.waitForFunction(()=>game.machine.frame>=280);
    await page.screenshot({path:output+'/title.png'});
    console.log('Title frame',await page.evaluate(()=>game.machine.frame));
    await key('ShiftRight','Enter');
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
        await key('Enter');
        await page.waitForFunction(()=>document.getElementById('title').hidden);
        stats.warm=await page.evaluate(()=>performance.now());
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
const path=require('node:path');
// Share a single download budget between all active responses. Delaying
// headers alone would miss the cost of the game bundle on a slow line.
async function startup(browser, url, output, network) {
    const stats = {};
    for (const kbps of [1000, 512]) {
        network.kbps = kbps;
        const page = await browser.newPage({viewport: {width:1280, height:720}});
        async function enter(key) {
            await page.keyboard.press('Enter');
            await page.waitForFunction(() => document.querySelector('#title').hidden);
            stats[key] = await page.evaluate(() => performance.now());
        }
        await page.goto(url, {waitUntil:'domcontentloaded'});
        await enter(kbps);
        await page.evaluate(() => navigator.serviceWorker.ready.then(() => true));
        await page.context().setOffline(true);
        await page.reload({waitUntil:'domcontentloaded'});
        await enter('warm' + kbps);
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
        const page=await browser.newPage({viewport:{width:1280,height:720}});
        await run(page,url,output,8,async stop=>{
            if(stop){server.closeAllConnections();await new Promise(resolve=>server.close(resolve));}
        });
    } finally {server.close();await browser.close();}
}
main().catch(e=>{console.error(e);process.exit(1)});
